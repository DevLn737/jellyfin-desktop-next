#include "support/DoctestQt.h"
#include "support/ExtrasStand.h"
#include "support/FakeServer.h"

#include <jfd/api/DeviceProfile.h>
#include <jfd/api/JellyfinClient.h>
#include <jfd/api/SessionSocket.h>
#include <jfd/api/SyncPlayApi.h>
#include <jfd/session/SessionRuntime.h>
#include <jfd/ui/PlayerModel.h>

#include <MpvMediaBackend.h>
#include <MpvPlayer.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <QImage>
#include <QJsonObject>
#include <QMap>
#include <QSignalSpy>
#include <QTest>
#include <QUrlQuery>

#include <cmath>
#include <memory>
#include <optional>

// The player screen's model on a live server (scripts/test-server) with
// headless mpv: track menus, a track change that keeps the position, a seek
// in a transcoded HLS stream, the reports the server shows, the next
// episode and the seek bar thumbnails. On the extras stand
// (extras-server.sh, JFD_EXTRAS_*; skipped without it): an external audio
// file, two external subtitles, and skipping intros and credits.

using namespace jfd;
using namespace jfd::api;
using jfd::test::hasExtrasStand;
using jfd::test::waitFor;

namespace {

  template <class T> Result<T> run(std::function<void(Callback<T>)> call, int timeoutMs = 20000) {
    std::optional<Result<T>> out;
    call([&out](Result<T> r) { out.emplace(std::move(r)); });
    if (!waitFor([&] { return out.has_value(); }, timeoutMs)) {
      ApiError error;
      error.kind = ApiError::Kind::Timeout;
      return error;
    }
    return std::move(*out);
  }

  Item findItem(JellyfinClient& client, const QString& type) {
    ItemQuery query;
    query.includeItemTypes = {type};
    auto page = run<ItemPage>([&](auto done) { client.items(query, nullptr, done); });
    REQUIRE(page.ok());
    REQUIRE_FALSE(page->items.isEmpty());
    return page->items.front();
  }

  // A signed-in client, its session socket, headless mpv and the player model.
  struct Player {
    QString deviceId;
    std::unique_ptr<JellyfinClient> client;
    std::unique_ptr<SessionSocket> socket;
    media::MpvPlayer mpv{[] {
      media::MpvPlayer::Options options;
      options.audioOutput = QStringLiteral("null");
      options.extra = {{"vo", "null"}, {"hr-seek", "yes"}};
      return options;
    }()};
    std::unique_ptr<session::SessionRuntime> runtime;
    std::unique_ptr<ui::PlayerModel> model;

    // `stand`: the environment prefix, JFD_TEST (stock-server.sh) or
    // JFD_EXTRAS (extras-server.sh).
    // `withVideo`: the model drives mpv as the app's does, and so waits for
    // a video item (none is ever attached here) before mpv opens a video.
    Player(const QString& device, const DeviceProfileOptions& profile, const QString& stand = QStringLiteral("JFD_TEST"),
           bool withVideo = false)
        : deviceId(device) {
      client = std::make_unique<JellyfinClient>(ClientIdentity{
          QStringLiteral("Jellyfin Desktop Next Tests"), QStringLiteral("0.0.1"), QStringLiteral("CI ") + device, device});
      const auto var = [&](const char* name) { return qEnvironmentVariable(qPrintable(stand + QLatin1String(name))); };
      const auto url = JellyfinClient::normalizeServerUrl(var("_SERVER_URL"));
      REQUIRE_MESSAGE(url.has_value(), "Set " << stand.toStdString() << "_SERVER_URL (scripts/test-server)");
      client->setServerUrl(*url);
      REQUIRE(run<AuthenticationResult>([&](auto done) {
                client->signIn(var("_USER"), var("_PASSWORD"), nullptr, done);
              }).ok());
      SessionCapabilities capabilities;
      capabilities.deviceProfile = buildDeviceProfile(profile);
      REQUIRE(run<Empty>([&](auto done) { client->reportCapabilities(capabilities, nullptr, done); }).ok());
      socket = std::make_unique<SessionSocket>(*client);
      QSignalSpy ready(socket.get(), &SessionSocket::ready);
      socket->start();
      REQUIRE(waitFor([&] { return ready.count() == 1; }, 20000));

      session::SessionRuntime::Settings settings;
      settings.deviceProfile = capabilities.deviceProfile;
      runtime = std::make_unique<session::SessionRuntime>(
          *client, *socket,
          [this](const core::Clock& clock, session::SessionRuntime::Post post) {
            return std::make_unique<media::MpvMediaBackend>(mpv, clock, std::move(post));
          },
          std::move(settings));
      // No video item: mpv renders nothing, so the model need not wait for one.
      model = std::make_unique<ui::PlayerModel>(*runtime, *client, withVideo ? &mpv : nullptr);
    }

    ~Player() {
      model->stop();
      waitFor([&] { return !model->active(); }, 5000);
      model.reset();
      runtime.reset();
    }

    // Playing marks short items played and leaves resume points; the other
    // server tests expect the library as the stand creates it. Stops first,
    // so the stop report does not mark it again.
    void restore(const QString& itemId) {
      model->stop();
      waitFor([&] { return !model->active(); }, 5000);
      waitFor([&] { return !findSession().contains(QStringLiteral("NowPlayingItem")); }, 10000);
      // The server saves the stop report's user data after it clears the
      // session, and marks items under five minutes played then, so a mark
      // sent too early is undone. Mark again until it stays.
      const auto clean = [&] {
        auto item = run<Item>([&](auto done) { client->item(itemId, nullptr, done); });
        return item.ok() && !item->userData.played && item->userData.playbackPositionTicks == 0;
      };
      for (int attempt = 0; attempt < 5; ++attempt) {
        run<Empty>([&](auto done) { client->markUnplayed(itemId, nullptr, done); });
        if (!waitFor([&] { return !clean(); }, 2000)) break;
      }
    }

    bool playing() const { return model->active() && !model->loading() && !model->paused(); }

    // The server's view of this device's session (GET /Sessions); empty
    // when it has none. Never throws, so destructors can use it.
    QJsonObject findSession() {
      QUrlQuery query;
      query.addQueryItem(QStringLiteral("deviceId"), deviceId);
      auto reply = run<JellyfinClient::RawResponse>([&](auto done) {
        client->send(JellyfinClient::Method::Get, QStringLiteral("/Sessions"), query, std::nullopt, nullptr, done);
      });
      if (!reply.ok()) return {};
      const QJsonArray sessions = QJsonDocument::fromJson(reply->body).array();
      return sessions.size() == 1 ? sessions.first().toObject() : QJsonObject{};
    }

    QJsonObject serverSession() {
      const QJsonObject session = findSession();
      REQUIRE_FALSE(session.isEmpty());
      return session;
    }
  };

  double serverPosition(const QJsonObject& session) {
    return session.value(QStringLiteral("PlayState")).toObject().value(QStringLiteral("PositionTicks")).toDouble() / 1e7;
  }

  int indexOfExternal(const QVariantList& tracks) {
    for (const QVariant& track : tracks) {
      const QVariantMap map = track.toMap();
      if (map.value(QStringLiteral("isExternal")).toBool()) return map.value(QStringLiteral("index")).toInt();
    }
    return -1;
  }
} // namespace

TEST_CASE("Track menus list the movie's tracks, and a change keeps the position") {
  Player p(QStringLiteral("jfd-player-tracks"), {});
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};

  p.model->play(movie.id, 0);
  REQUIRE(waitFor([&] { return p.playing() && p.model->position() > 3; }, 60000));

  // Two audio tracks; an embedded and an external subtitle.
  const QVariantList audio = p.model->audioTracks();
  const QVariantList subtitles = p.model->subtitleTracks();
  REQUIRE(audio.size() == 2);
  REQUIRE(subtitles.size() == 2);
  const int external = indexOfExternal(subtitles);
  REQUIRE(external >= 0);

  // Paused, so positions can be compared exactly.
  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.model->paused(); }, 10000));
  const double before = p.model->position();

  // mpv plays the track the menu marks.
  const auto language = [&](int index) {
    for (const QVariant& track : audio)
      if (track.toMap().value(QStringLiteral("index")).toInt() == index)
        return track.toMap().value(QStringLiteral("language")).toString();
    return QString();
  };
  const auto mpvLanguage = [&] { return p.mpv.property("current-tracks/audio/lang").toString(); };
  const int first = p.model->audioIndex();
  REQUIRE(first >= 0);
  CHECK(waitFor([&] { return mpvLanguage() == language(first); }, 10000));

  // The other audio track, at the same position.
  int second = -1;
  for (const QVariant& track : audio) {
    const int index = track.toMap().value(QStringLiteral("index")).toInt();
    if (index != first) second = index;
  }
  REQUIRE(second >= 0);
  // Timed from the menu's choice to mpv playing the track (threshold
  // "Дорожки": under a second).
  QElapsedTimer switching;
  switching.start();
  p.model->selectAudio(second);
  REQUIRE(waitFor([&] { return p.model->audioIndex() == second && !p.model->loading(); }, 30000));
  // mpv switches on its own thread.
  REQUIRE(waitFor([&] { return mpvLanguage() == language(second); }, 10000));
  const qint64 audioSwitchMs = switching.elapsed();
  MESSAGE("audio track switch: " << audioSwitchMs << " ms");
  CHECK(audioSwitchMs < 1000);
  CHECK(p.model->paused());
  CHECK(std::abs(p.model->position() - before) < 1.0);

  // The external subtitle, from none: mpv downloads it first.
  p.model->selectSubtitle(-1);
  REQUIRE(waitFor([&] { return p.mpv.property("current-tracks/sub").toMap().isEmpty(); }, 10000));
  switching.restart();
  p.model->selectSubtitle(external);
  REQUIRE(waitFor([&] { return p.model->subtitleIndex() == external && !p.model->loading(); }, 30000));
  REQUIRE(waitFor([&] { return p.mpv.property("current-tracks/sub/external").toBool(); }, 10000));
  const qint64 subtitleSwitchMs = switching.elapsed();
  MESSAGE("external subtitle switch: " << subtitleSwitchMs << " ms");
  CHECK(subtitleSwitchMs < 1000);
  CHECK(std::abs(p.model->position() - before) < 1.0);

  // Subtitles off.
  p.model->selectSubtitle(-1);
  REQUIRE(waitFor([&] { return p.model->subtitleIndex() < 0; }, 30000));

  // The server shows the item and the chosen tracks.
  std::string lastState;
  INFO("the server's last play state: " << lastState);
  REQUIRE(waitFor(
      [&] {
        const QJsonObject session = p.serverSession();
        const QJsonObject state = session.value(QStringLiteral("PlayState")).toObject();
        lastState = QJsonDocument(state).toJson(QJsonDocument::Compact).toStdString();
        return session.value(QStringLiteral("NowPlayingItem")).toObject().value(QStringLiteral("Id")).toString() ==
                   movie.id &&
               state.value(QStringLiteral("AudioStreamIndex")).toInt(-1) == second;
      },
      20000));
}

TEST_CASE("A lower quality reopens the file as a transcode at the same position, and back") {
  Player p(QStringLiteral("jfd-player-quality"), {});
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};

  p.model->play(movie.id, 0);
  REQUIRE(waitFor([&] { return p.playing() && p.model->position() > 3; }, 60000));
  CHECK(p.model->playMethod() != QStringLiteral("Transcode"));
  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.model->paused(); }, 10000));
  const double before = p.model->position();

  // Below any real file's bitrate.
  p.model->setMaxBitrate(100'000);
  REQUIRE(waitFor([&] { return p.model->playMethod() == QStringLiteral("Transcode") && !p.model->loading(); }, 60000));
  CHECK(p.model->paused());
  CHECK(std::abs(p.model->position() - before) < 1.0);
  // The statistics say why: the server's reasons from its transcoding URL.
  const QVariantMap stats = p.model->stats();
  CHECK(stats.value(QStringLiteral("method")).toString() == QStringLiteral("Transcode"));
  CHECK_MESSAGE(stats.value(QStringLiteral("transcodeReasons")).toString().contains(QStringLiteral("Bitrate")),
                stats.value(QStringLiteral("transcodeReasons")).toString().toStdString());
  CHECK(waitFor(
      [&] {
        return p.serverSession().value(QStringLiteral("PlayState")).toObject().value(QStringLiteral("PlayMethod")).toString() ==
               QStringLiteral("Transcode");
      },
      20000));

  p.model->setMaxBitrate(0);
  REQUIRE(waitFor([&] { return p.model->playMethod() != QStringLiteral("Transcode") && !p.model->loading(); }, 60000));
  CHECK(std::abs(p.model->position() - before) < 1.0);
}

TEST_CASE("A seek in a transcoded HLS stream lands within a second, and the server shows it") {
  DeviceProfileOptions profile;
  profile.alwaysForceTranscode = true;
  Player p(QStringLiteral("jfd-player-hls"), profile);
  const Item episode = findItem(*p.client, QStringLiteral("Episode"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, episode.id};

  p.model->play(episode.id, 0);
  REQUIRE(waitFor([&] { return p.playing() && p.model->position() > 2; }, 90000));
  CHECK(waitFor(
      [&] {
        return p.serverSession().value(QStringLiteral("PlayState")).toObject().value(QStringLiteral("PlayMethod")).toString() ==
               QStringLiteral("Transcode");
      },
      20000));

  // Paused, so the position stays put while it is compared.
  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.model->paused(); }, 10000));
  constexpr double Target = 200.0;
  p.model->seek(Target);
  REQUIRE(waitFor([&] { return std::abs(p.model->position() - Target) < 1.0 && !p.model->loading(); }, 60000));
  // mpv's own clock agrees: the HLS segments map to the item's timeline.
  REQUIRE(waitFor([&] { return std::abs(p.mpv.property("time-pos").toDouble() - Target) < 1.0; }, 10000));
  CHECK(std::abs(p.model->position() - Target) < 1.0);
  REQUIRE(waitFor([&] { return std::abs(serverPosition(p.serverSession()) - Target) < 1.0; }, 20000));
  MESSAGE("model " << p.model->position() << " s, mpv " << p.mpv.property("time-pos").toDouble() << " s, server "
                   << serverPosition(p.serverSession()) << " s");

  // Playing on from there.
  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.playing() && p.model->position() > Target + 2; }, 30000));

  // A seek while playing, timed until mpv plays half a second past the
  // target: the server starts a new transcode there (threshold "Первый
  // кадр / seek": under a second, measured here without that half second).
  constexpr double Later = Target + 100;
  QElapsedTimer seeking;
  seeking.start();
  p.model->seek(Later);
  REQUIRE(waitFor([&] { return p.mpv.property("time-pos").toDouble() > Later + 0.5 && p.playing(); }, 60000));
  MESSAGE("transcoded seek while playing: " << seeking.elapsed() - 500 << " ms to play on");
  CHECK(std::abs(p.model->position() - (Later + 0.5)) < 1.0);
  p.model->seek(Target + 2);
  REQUIRE(waitFor([&] { return std::abs(p.model->position() - (Target + 2)) < 1.0 && p.playing(); }, 60000));

  // Stopping is reported: the server keeps the resume point near the seek.
  p.model->stop();
  REQUIRE(waitFor([&] { return !p.model->active(); }, 10000));
  REQUIRE(waitFor([&] { return !p.serverSession().contains(QStringLiteral("NowPlayingItem")); }, 20000));
  auto item = run<Item>([&](auto done) { p.client->item(episode.id, nullptr, done); });
  REQUIRE(item.ok());
  CHECK(std::abs(static_cast<double>(item->userData.playbackPositionTicks) / 1e7 - (Target + 2)) < 5.0);
}

TEST_CASE("At the end of an episode the next one plays, and Previous goes back") {
  Player p(QStringLiteral("jfd-player-queue"), {});
  ItemQuery query;
  query.includeItemTypes = {QStringLiteral("Episode")};
  query.sortBy = QStringLiteral("SortName");
  auto page = run<ItemPage>([&](auto done) { p.client->items(query, nullptr, done); });
  REQUIRE(page.ok());
  REQUIRE(page->items.size() == 2);
  const QString first = page->items[0].id;
  const QString second = page->items[1].id;
  struct Restore {
    Player& p;
    QStringList ids;
    ~Restore() {
      for (const QString& id : ids) p.restore(id);
    }
  } restore{p, {first, second}};

  // A few seconds before the end of the first episode.
  const auto duration = page->items[0].runTimeTicks.value_or(0);
  REQUIRE(duration > 10 * 10'000'000LL);
  p.model->play(first, duration - 3 * 10'000'000LL);
  REQUIRE(waitFor([&] { return p.playing(); }, 60000));
  REQUIRE(waitFor([&] { return p.model->hasNext(); }, 10000));
  CHECK_FALSE(p.model->hasPrevious());

  const bool moved = waitFor([&] { return p.runtime->snapshot().item.value() == second.toStdString() && p.playing(); }, 60000);
  REQUIRE(moved);
  CHECK(p.model->position() < 10);
  // Played to the end: the server marks the first episode watched.
  CHECK(waitFor(
      [&] {
        auto item = run<Item>([&](auto done) { p.client->item(first, nullptr, done); });
        return item.ok() && item->userData.played;
      },
      20000));
  REQUIRE(waitFor([&] { return p.model->hasPrevious(); }, 10000));
  CHECK_FALSE(p.model->hasNext());

  p.model->previous();
  REQUIRE(waitFor([&] { return p.runtime->snapshot().item.value() == first.toStdString() && p.playing(); }, 60000));
}

TEST_CASE("The episodes list names the series' episodes, and choosing one plays it") {
  Player p(QStringLiteral("jfd-player-episodes"), {});
  ItemQuery query;
  query.includeItemTypes = {QStringLiteral("Episode")};
  query.sortBy = QStringLiteral("SortName");
  auto page = run<ItemPage>([&](auto done) { p.client->items(query, nullptr, done); });
  REQUIRE(page.ok());
  REQUIRE(page->items.size() == 2);
  const QString first = page->items[0].id;
  const QString second = page->items[1].id;
  struct Restore {
    Player& p;
    QStringList ids;
    ~Restore() {
      for (const QString& id : ids) p.restore(id);
    }
  } restore{p, {first, second}};

  p.model->play(first, 0);
  REQUIRE(waitFor([&] { return p.playing(); }, 60000));
  REQUIRE(waitFor([&] { return p.model->episodes().size() == 2; }, 10000));
  QVariantList list = p.model->episodes();
  CHECK(list[0].toMap().value(QStringLiteral("id")).toString() == first);
  CHECK(list[0].toMap().value(QStringLiteral("current")).toBool());
  CHECK_FALSE(list[1].toMap().value(QStringLiteral("current")).toBool());
  CHECK(list[1].toMap().value(QStringLiteral("number")).toInt() > 0);

  p.model->playEpisode(second);
  REQUIRE(waitFor([&] { return p.runtime->snapshot().item.value() == second.toStdString() && p.playing(); }, 60000));
  REQUIRE(waitFor([&] { return p.model->episodes().size() == 2 &&
                               p.model->episodes()[1].toMap().value(QStringLiteral("current")).toBool(); },
                  10000));
  CHECK(p.model->position() < 10);
}

TEST_CASE("The seek bar has the server's trickplay thumbnails") {
  Player p(QStringLiteral("jfd-player-trickplay"), {});
  const Item episode = findItem(*p.client, QStringLiteral("Episode"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, episode.id};

  p.model->play(episode.id, 0);
  REQUIRE(waitFor([&] { return p.playing(); }, 60000));
  REQUIRE(waitFor([&] { return p.model->hasTrickplay(); }, 20000));

  // The thumbnail ten seconds in, inside its tile.
  const QVariantMap frame = p.model->trickplayFrame(10);
  const QString prefix = QStringLiteral("image://jfd/");
  const QString source = frame.value(QStringLiteral("source")).toString();
  REQUIRE(source.startsWith(prefix));
  const int width = frame.value(QStringLiteral("width")).toInt();
  const int height = frame.value(QStringLiteral("height")).toInt();
  const int tileWidth = frame.value(QStringLiteral("tileWidth")).toInt();
  const int tileHeight = frame.value(QStringLiteral("tileHeight")).toInt();
  CHECK(width > 0);
  CHECK(height > 0);
  CHECK(frame.value(QStringLiteral("x")).toInt() + width <= tileWidth);
  CHECK(frame.value(QStringLiteral("y")).toInt() + height <= tileHeight);

  // The tile behind it loads with the session's authorization, and holds
  // the thumbnail's rectangle.
  const QUrl tile(QUrl::fromPercentEncoding(source.mid(prefix.size()).toLatin1()));
  auto response = run<JellyfinClient::RawResponse>(
      [&](auto done) { p.client->authorizedGet(tile, nullptr, done); });
  REQUIRE(response.ok());
  CHECK(response->httpStatus == 200);
  const QImage image = QImage::fromData(response->body);
  REQUIRE_FALSE(image.isNull());
  CHECK(image.width() >= frame.value(QStringLiteral("x")).toInt() + width);
  CHECK(image.height() >= frame.value(QStringLiteral("y")).toInt() + height);

  // A later position in the same tile moves to another thumbnail.
  const QVariantMap later = p.model->trickplayFrame(20);
  CHECK(later.value(QStringLiteral("source")) == source);
  CHECK(later.value(QStringLiteral("x")) != frame.value(QStringLiteral("x")));
}

TEST_CASE("While a file plays from the server, mpv says how much is buffered ahead") {
  Player p(QStringLiteral("jfd-player-buffered"), {});
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};

  // What the seek bar's buffered band reads (through the app's model, which
  // this test's has no player for: it would wait for a video item).
  int changes = 0;
  QObject::connect(&p.mpv, &media::MpvPlayer::cachedSecondsChanged, &p.mpv, [&] { ++changes; });
  p.model->play(movie.id, 0);
  REQUIRE(waitFor([&] { return p.playing() && p.model->position() > 1; }, 60000));
  // Read ahead over HTTP: more than a second past the position, and never
  // past the end.
  CHECK(waitFor([&] { return p.mpv.cachedSeconds() > 1; }, 20000));
  CHECK(p.model->position() + p.mpv.cachedSeconds() <= p.model->duration() + 1);
  CHECK(changes > 0);
}

TEST_CASE("An external audio file plays, through a transcode, at the same position") {
  if (!hasExtrasStand()) return;
  Player p(QStringLiteral("jfd-player-external-audio"), {}, QStringLiteral("JFD_EXTRAS"));
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};

  p.model->play(movie.id, 0);
  REQUIRE(waitFor([&] { return p.playing(); }, 60000));
  // The clock starts at zero although the transcode's timestamps do not.
  CHECK(p.model->position() < 5);
  const QVariantList audio = p.model->audioTracks();
  REQUIRE(audio.size() == 2);
  const int external = indexOfExternal(audio);
  REQUIRE(external >= 0);
  int embedded = -1;
  for (const QVariant& track : audio) {
    const int index = track.toMap().value(QStringLiteral("index")).toInt();
    if (index != external) embedded = index;
  }
  REQUIRE(embedded >= 0);
  REQUIRE(waitFor([&] { return p.model->position() > 3; }, 30000));

  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.model->paused(); }, 10000));
  const double before = p.model->position();
  const auto playState = [&] { return p.serverSession().value(QStringLiteral("PlayState")).toObject(); };

  // Each audio track in turn; the server shows the choice.
  std::string lastState;
  INFO("the server's last play state: " << lastState);
  for (const int index : {embedded, external}) {
    INFO("audio stream " << index);
    if (p.model->audioIndex() != index) p.model->selectAudio(index);
    REQUIRE(waitFor([&] { return p.model->audioIndex() == index && !p.model->loading(); }, 30000));
    CHECK(p.model->paused());
    CHECK(std::abs(p.model->position() - before) < 1.0);
    REQUIRE(waitFor(
        [&] {
          const QJsonObject state = playState();
          lastState = QJsonDocument(state).toJson(QJsonDocument::Compact).toStdString();
          return state.value(QStringLiteral("AudioStreamIndex")).toInt(-1) == index;
        },
        20000));
  }
  // The external file plays either mixed into a server transcode, or, when
  // the file itself plays directly, loaded by mpv beside it.
  const QString method = playState().value(QStringLiteral("PlayMethod")).toString();
  INFO("play method " << method.toStdString());
  if (method != QStringLiteral("Transcode")) {
    CHECK(waitFor([&] { return p.mpv.property("current-tracks/audio/external").toBool(); }, 10000));
    CHECK(p.mpv.property("current-tracks/audio/lang").toString() == QStringLiteral("rus"));
  }
}

TEST_CASE("Two external subtitles, in different languages and formats, each load with their language") {
  if (!hasExtrasStand()) return;
  Player p(QStringLiteral("jfd-player-external-subtitles"), {}, QStringLiteral("JFD_EXTRAS"));
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};

  p.model->play(movie.id, 0);
  REQUIRE(waitFor([&] { return p.playing() && p.model->position() > 3; }, 60000));
  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.model->paused(); }, 10000));
  const double before = p.model->position();

  // The stand's subtitles: rus .srt and eng .ass, both external.
  QMap<QString, int> byLanguage;
  for (const QVariant& track : p.model->subtitleTracks()) {
    const QVariantMap map = track.toMap();
    if (map.value(QStringLiteral("isExternal")).toBool())
      byLanguage.insert(map.value(QStringLiteral("language")).toString(), map.value(QStringLiteral("index")).toInt());
  }
  REQUIRE(byLanguage.contains(QStringLiteral("rus")));
  REQUIRE(byLanguage.contains(QStringLiteral("eng")));

  const auto playState = [&] { return p.serverSession().value(QStringLiteral("PlayState")).toObject(); };
  for (const QString& language : {QStringLiteral("rus"), QStringLiteral("eng")}) {
    INFO("subtitle " << language.toStdString());
    const int index = byLanguage.value(language);
    p.model->selectSubtitle(index);
    REQUIRE(waitFor([&] { return p.model->subtitleIndex() == index && !p.model->loading(); }, 30000));
    REQUIRE(waitFor(
        [&] {
          return p.mpv.property("current-tracks/sub/external").toBool() &&
                 p.mpv.property("current-tracks/sub/lang").toString() == language;
        },
        10000));
    CHECK(std::abs(p.model->position() - before) < 1.0);
    CHECK(waitFor([&] { return playState().value(QStringLiteral("SubtitleStreamIndex")).toInt(-2) == index; }, 20000));
  }
}

TEST_CASE("The intro shows a Skip button that jumps past it; credits skip on their own") {
  if (!hasExtrasStand()) return;
  Player p(QStringLiteral("jfd-player-segments"), {}, QStringLiteral("JFD_EXTRAS"));
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};

  // The stand's segments: intro 2-12 s, credits 50-58 s.
  p.model->play(movie.id, 0);
  REQUIRE(waitFor([&] { return p.playing(); }, 60000));
  REQUIRE(waitFor([&] { return p.model->segment() == QStringLiteral("Intro"); }, 20000));
  CHECK(p.model->position() >= 1.5);
  CHECK(p.model->position() < 12);
  // The list of segments, in order, for the seek bar and the segments menu.
  REQUIRE(waitFor([&] { return p.model->segments().size() == 2; }, 10000));
  const QVariantMap intro = p.model->segments().at(0).toMap();
  const QVariantMap credits = p.model->segments().at(1).toMap();
  CHECK(intro.value(QStringLiteral("type")).toString() == QStringLiteral("Intro"));
  CHECK(intro.value(QStringLiteral("start")).toDouble() == doctest::Approx(2.0));
  CHECK(intro.value(QStringLiteral("end")).toDouble() == doctest::Approx(12.0));
  CHECK(credits.value(QStringLiteral("type")).toString() == QStringLiteral("Outro"));
  // Jump to the next segment's start, and back to the one before.
  const double before = p.model->position();
  p.model->jumpToSegment(1);
  const bool jumped = waitFor([&] { return p.model->position() >= 49.5 && p.model->position() < 58 && !p.model->loading(); }, 20000);
  INFO("from " << before << " to " << p.model->position() << " duration " << p.model->duration());
  REQUIRE(jumped);
  p.model->jumpToSegment(-1);
  REQUIRE(waitFor([&] { return std::abs(p.model->position() - 2) < 2.0 && !p.model->loading(); }, 20000));
  p.model->skipSegment();
  REQUIRE(waitFor([&] { return p.model->position() >= 11.9 && !p.model->loading(); }, 20000));
  CHECK(p.model->position() < 15);
  CHECK(waitFor([&] { return p.model->segment().isEmpty(); }, 5000));

  // With auto-skip on, playback jumps over the credits: no position well
  // inside them is ever shown.
  p.model->setAutoSkip(true);
  p.model->seek(48);
  REQUIRE(waitFor([&] { return std::abs(p.model->position() - 48) < 1.0 && !p.model->loading(); }, 20000));
  bool insideCredits = false;
  QObject::connect(p.model.get(), &ui::PlayerModel::positionChanged, p.model.get(), [&] {
    const double position = p.model->position();
    if (position > 51 && position < 57) insideCredits = true;
  });
  REQUIRE(waitFor([&] { return p.model->position() >= 57.9 || p.model->ended(); }, 30000));
  CHECK_FALSE(insideCredits);
}

namespace {
  // The extras stand's music: Alpha Artist's first album, in track order.
  QList<Item> albumTracks(Player& p) {
    ItemQuery query;
    query.includeItemTypes = {QStringLiteral("Audio")};
    query.sortBy = QStringLiteral("SortName");
    auto page = run<ItemPage>([&](auto done) { p.client->items(query, nullptr, done); });
    REQUIRE(page.ok());
    REQUIRE(page->items.size() >= 8);
    return page->items;
  }

  bool playingItem(Player& p, const QString& id) {
    const core::SessionSnapshot snapshot = p.runtime->snapshot();
    return snapshot.media.isValid() && snapshot.item.value() == id.toStdString() && snapshot.phase == core::PlaybackPhase::Playing;
  }

  void seekNearEnd(Player& p, const Item& track, double secondsLeft) {
    const auto position = core::MediaTicks::fromSeconds(static_cast<double>(track.runTimeTicks.value_or(0)) / 1e7 - secondsLeft);
    REQUIRE(position.has_value());
    p.runtime->post(core::intent::Seek{*position});
  }
} // namespace

TEST_CASE("Music after an episode does not start the next episode, and the model lets go of it") {
  if (!hasExtrasStand()) return;
  Player p(QStringLiteral("jfd-player-music-after-episode"), {}, QStringLiteral("JFD_EXTRAS"));
  ItemQuery query;
  query.includeItemTypes = {QStringLiteral("Episode")};
  query.sortBy = QStringLiteral("SortName");
  auto page = run<ItemPage>([&](auto done) { p.client->items(query, nullptr, done); });
  REQUIRE(page.ok());
  REQUIRE(page->items.size() == 2);
  const QList<Item> tracks = albumTracks(p);
  const Item track = tracks.front();
  struct Restore {
    Player& p;
    QStringList ids;
    ~Restore() {
      for (const QString& id : ids) p.restore(id);
    }
  } restore{p, {page->items[0].id, page->items[1].id}};

  p.model->setAutoNext(true);
  p.model->play(page->items[0].id, 0);
  REQUIRE(waitFor([&] { return p.playing(); }, 60000));
  REQUIRE(waitFor([&] { return p.model->hasNext(); }, 10000));
  REQUIRE(waitFor([&] { return p.model->position() > 2; }, 30000));

  // Music replaces the episode: the model has nothing to show or step.
  p.runtime->launcher().open({track.id, 0, {}, false, {}, std::nullopt, std::nullopt});
  REQUIRE(waitFor([&] { return playingItem(p, track.id); }, 60000));
  CHECK(waitFor([&] { return !p.model->active(); }, 5000));
  CHECK_FALSE(p.model->hasNext());
  CHECK_FALSE(p.model->hasPrevious());

  // The episode's report ended with a resume point (it was left, not finished).
  std::string lastData;
  INFO("the episode's last user data: " << lastData);
  CHECK(waitFor(
      [&] {
        auto item = run<Item>([&](auto done) { p.client->item(page->items[0].id, nullptr, done); });
        if (item.ok())
          lastData = "played=" + std::to_string(item->userData.played) +
                     " ticks=" + std::to_string(item->userData.playbackPositionTicks);
        return item.ok() && (item->userData.playbackPositionTicks > 0 || item->userData.played);
      },
      8000));

  // The model's controls do nothing to music, and the end of the track does not
  // start the second episode.
  p.model->togglePause();
  p.model->next();
  p.model->stop();
  waitFor([] { return false; }, 500);
  CHECK(playingItem(p, track.id));
  seekNearEnd(p, track, 2);
  waitFor([] { return false; }, 5000);
  CHECK_FALSE(p.runtime->snapshot().item.value() == page->items[1].id.toStdString());
  CHECK_FALSE(p.model->active());
}

TEST_CASE("A video started during music replaces it") {
  if (!hasExtrasStand()) return;
  Player p(QStringLiteral("jfd-player-video-over-music"), {}, QStringLiteral("JFD_EXTRAS"));
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  const Item track = albumTracks(p).front();
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};

  p.runtime->launcher().open({track.id, 0, {}, false, {}, std::nullopt, std::nullopt});
  REQUIRE(waitFor([&] { return playingItem(p, track.id); }, 60000));
  CHECK_FALSE(p.model->active());

  p.model->play(movie.id, 0);
  REQUIRE(waitFor([&] { return p.playing(); }, 60000));
  CHECK(p.runtime->snapshot().item.value() == movie.id.toStdString());
  CHECK(p.model->active());
}

TEST_CASE("Alone in a group, the player's pause pauses the video and Play goes on") {
  Player p(QStringLiteral("jfd-player-group-alone"), {});
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};
  SyncPlayApi syncPlay(*p.client);

  p.runtime->createGroup(QStringLiteral("jfd-player-group-alone"));
  REQUIRE(waitFor([&] { return p.model->inGroup(); }, 20000));
  REQUIRE(run<Empty>([&](auto done) { syncPlay.setNewQueue({movie.id}, 0, 0, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return p.model->active() && !p.model->loading(); }, 60000));

  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.playing() && p.model->position() > 2; }, 30000));

  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.model->paused(); }, 10000));
  const double pausedAt = p.model->position();
  QTest::qWait(2000);
  CHECK(std::abs(p.model->position() - pausedAt) < 0.2);
  CHECK(p.model->paused());

  p.model->togglePause();
  REQUIRE(waitFor([&] { return p.playing() && p.model->position() > pausedAt + 1; }, 20000));
}

TEST_CASE("In a room, a second step of the seek counts from the first before the room answers") {
  Player p(QStringLiteral("jfd-player-group-steps"), {});
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};
  SyncPlayApi syncPlay(*p.client);

  p.runtime->createGroup(QStringLiteral("jfd-player-group-steps"));
  REQUIRE(waitFor([&] { return p.model->inGroup(); }, 20000));
  REQUIRE(run<Empty>([&](auto done) { syncPlay.setNewQueue({movie.id}, 0, 0, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return p.model->active() && !p.model->loading(); }, 60000));

  // Two presses in a row, as on the chapter or seek buttons: the second goes
  // on from the first, which shows at once.
  const double start = p.model->position();
  p.model->seekBy(5);
  CHECK(p.model->position() == doctest::Approx(start + 5).epsilon(0.001));
  p.model->seekBy(5);
  CHECK(p.model->position() == doctest::Approx(start + 10).epsilon(0.001));
  // The room's seek lands there.
  REQUIRE(waitFor([&] { return !p.model->loading() && std::abs(p.model->position() - (start + 10)) < 0.5; }, 20000));
  QTest::qWait(1000);
  if (std::abs(p.model->position() - (start + 10)) >= 0.5)
    for (const auto& line : p.runtime->journal().lines()) MESSAGE(line);
  CHECK(std::abs(p.model->position() - (start + 10)) < 0.5);
}

TEST_CASE("A room's item that opens before the player's video exists waits for it") {
  // mpv opened before the render context existed showed a black picture
  // without subtitles: the first film of a fresh start in a room.
  Player p(QStringLiteral("jfd-player-group-no-video"), {}, QStringLiteral("JFD_TEST"), true);
  const Item movie = findItem(*p.client, QStringLiteral("Movie"));
  struct Restore {
    Player& p;
    QString id;
    ~Restore() { p.restore(id); }
  } restore{p, movie.id};
  SyncPlayApi syncPlay(*p.client);

  p.runtime->createGroup(QStringLiteral("jfd-player-group-no-video"));
  REQUIRE(waitFor([&] { return p.model->inGroup(); }, 20000));
  QSignalSpy resolved(&p.runtime->launcher(), &session::PlaybackLauncher::resolved);
  REQUIRE(run<Empty>([&](auto done) { syncPlay.setNewQueue({movie.id}, 0, 0, nullptr, done); }).ok());
  // Resolved by the server, then held: mpv has not opened it, the page
  // shows loading.
  REQUIRE(waitFor([&] { return p.model->loading(); }, 20000));
  QTest::qWait(3000);
  CHECK(resolved.count() == 0);
  CHECK(p.runtime->snapshot().phase == core::PlaybackPhase::Idle);
  CHECK(p.model->loading());

  // Stopping drops the held file.
  p.model->stop();
  CHECK_FALSE(p.model->loading());
}
