#include "../support/DoctestQt.h"
#include "../support/FakeServer.h"

#include <jfd/integrations/DiscordActivity.h>
#include <jfd/integrations/DiscordIpc.h>
#include <jfd/integrations/DiscordPresence.h>

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QUuid>
#include <QtEndian>

#include <cmath>
#include <memory>

using namespace jfd::integrations;
using jfd::test::waitFor;

namespace {
  const QString AppId = QStringLiteral("1557831977250463766");
  const QUrl Server(QStringLiteral("https://user:password@media.example.org/jellyfin?api_key=secret#private"));

  QByteArray frame(quint32 opcode, const QByteArray& payload) {
    QByteArray bytes(8, '\0');
    qToLittleEndian<quint32>(opcode, bytes.data());
    qToLittleEndian<quint32>(static_cast<quint32>(payload.size()), bytes.data() + 4);
    return bytes + payload;
  }

  QByteArray jsonFrame(const QJsonObject& payload) {
    return frame(1, QJsonDocument(payload).toJson(QJsonDocument::Compact));
  }

  // The fake Discord and the client share an event loop; never block in waitForReadyRead.
  QJsonObject readJson(QLocalSocket* socket) {
    if (!waitFor([&] { return socket->bytesAvailable() >= 8; }, 10000)) return {};
    const QByteArray header = socket->peek(8);
    const auto size = qFromLittleEndian<quint32>(header.constData() + 4);
    if (size > 65536) return {};
    if (!waitFor([&] { return socket->bytesAvailable() >= 8 + size; }, 10000)) return {};
    socket->read(8);
    return QJsonDocument::fromJson(socket->read(size)).object();
  }

  void acknowledge(QLocalSocket* socket, const QJsonObject& request) {
    socket->write(jsonFrame({{QStringLiteral("cmd"), QStringLiteral("SET_ACTIVITY")},
                             {QStringLiteral("nonce"), request.value(QStringLiteral("nonce"))},
                             {QStringLiteral("data"), QJsonObject()}}));
    socket->flush();
  }

  void ready(QLocalSocket* socket) {
    socket->write(jsonFrame({{QStringLiteral("cmd"), QStringLiteral("DISPATCH")}, {QStringLiteral("evt"), QStringLiteral("READY")}}));
    socket->flush();
  }

  void pause(int ms) {
    waitFor([] { return false; }, ms);
  }

  QString uniquePrefix() {
    return QStringLiteral("jfd-test-") + QUuid::createUuid().toString(QUuid::WithoutBraces) + QLatin1Char('-');
  }

  PresenceInfo movie() {
    PresenceInfo info;
    info.kind = PresenceInfo::Kind::Movie;
    info.title = QStringLiteral("Arrival");
    info.year = 2016;
    info.playing = true;
    info.positionMs = 125000;
    info.poster = publicPosterUrl(Server, QStringLiteral("abc123"), QStringLiteral("etag123"));
    return info;
  }

  QString state(const QJsonObject& activity) { return activity.value(QStringLiteral("state")).toString(); }
  double start(const QJsonObject& activity) {
    return activity.value(QStringLiteral("timestamps")).toObject().value(QStringLiteral("start")).toDouble();
  }
} // namespace

TEST_CASE("A movie shows its title, year, poster and an elapsed timer") {
  const PresenceInfo info = movie();
  const QJsonObject activity = buildActivity(info, presenceStart(0, info.positionMs, true, 1800000000'000));
  CHECK(activity.value(QStringLiteral("type")).toInt() == 3);
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("Arrival"));
  CHECK(state(activity) == QStringLiteral("Movie · 2016"));
  // The member list says "Watching Arrival", not the app's name.
  CHECK(activity.value(QStringLiteral("status_display_type")).toInt() == 2);
  CHECK(start(activity) == 1799999875.0);
  CHECK_FALSE(activity.value(QStringLiteral("timestamps")).toObject().contains(QStringLiteral("end")));
  const QJsonObject assets = activity.value(QStringLiteral("assets")).toObject();
  CHECK(assets.value(QStringLiteral("large_image")).toString() ==
        QStringLiteral("https://media.example.org/jellyfin/Items/abc123/Images/Primary?tag=etag123&maxHeight=512&quality=90"));
  const QByteArray json = QJsonDocument(activity).toJson();
  CHECK_FALSE(json.contains("secret"));
  CHECK_FALSE(json.contains("password"));
  CHECK_FALSE(json.contains("private"));
}

TEST_CASE("A full runtime gives Discord's time bar an end") {
  PresenceInfo info = movie();
  info.durationMs = 10'140'000;
  const QJsonObject activity = buildActivity(info, 1800000000 - 125);
  CHECK(activity.value(QStringLiteral("timestamps")).toObject().value(QStringLiteral("end")).toDouble() ==
        1800000000.0 - 125 + 10140);
}

TEST_CASE("Paused and loading states show the position; the timer anchor stays") {
  PresenceInfo info = movie();
  info.playing = false;
  const qint64 anchor = presenceStart(0, info.positionMs, true, 1800000000'000);
  CHECK(presenceStart(anchor, info.positionMs, false, 1800000300'000) == anchor);
  QJsonObject activity = buildActivity(info, anchor);
  CHECK(state(activity) == QStringLiteral("Movie · 2016 · Paused · 2:05"));
  // Discord's timer cannot stop: a paused card has none.
  CHECK_FALSE(activity.contains(QStringLiteral("timestamps")));
  info.positionMs = 3'600'000;
  info.buffering = true;
  activity = buildActivity(info, anchor);
  CHECK(state(activity) == QStringLiteral("Movie · 2016 · Loading · 1:00:00"));
  CHECK(start(activity) == double(anchor));
  // Playing again rebases.
  CHECK(presenceStart(anchor, 3'600'000, true, 1800000400'000) == 1800000400 - 3600);
}

TEST_CASE("Episodes show the series, season, episode and its name, and the group") {
  PresenceInfo info;
  info.kind = PresenceInfo::Kind::Episode;
  info.title = QStringLiteral("Pilot");
  info.seriesName = QStringLiteral("A Series");
  info.season = 0;
  info.episode = 1;
  info.episodeEnd = 2;
  info.playing = true;
  QJsonObject activity = buildActivity(info, 1800000000);
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("A Series"));
  CHECK(state(activity) == QStringLiteral("S0 E1–2 · Pilot"));
  info.groupSize = 3;
  activity = buildActivity(info, 1800000000);
  CHECK(state(activity) == QStringLiteral("S0 E1–2 · Pilot · Watching together"));
  // Alone in a group is not "together".
  info.groupSize = 1;
  info.season.reset();
  info.episode.reset();
  CHECK(state(buildActivity(info, 1800000000)) == QStringLiteral("Series · Pilot"));
}

TEST_CASE("Music is listening: artist and album, no group line") {
  PresenceInfo info;
  info.kind = PresenceInfo::Kind::Music;
  info.title = QStringLiteral("Song");
  info.artist = QStringLiteral("Artist");
  info.album = QStringLiteral("Record");
  info.playing = true;
  info.groupSize = 3;
  QJsonObject activity = buildActivity(info, 1800000000);
  CHECK(activity.value(QStringLiteral("type")).toInt() == 2);
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("Song"));
  CHECK(state(activity) == QStringLiteral("Artist · Record"));
  info.playing = false;
  info.positionMs = 65'000;
  CHECK(state(buildActivity(info, 1800000000)) == QStringLiteral("Artist · Record · Paused · 1:05"));
}

TEST_CASE("Nothing is shown without a title; private posters and long titles are handled") {
  PresenceInfo info = movie();
  info.title.clear();
  CHECK(buildActivity(info, 1).isEmpty());
  for (const char* url : {"http://media.example.org", "https://192.168.0.1", "https://localhost", "https://server.local",
                          "https://[::1]", "https://nas.lan", "https://box.home.arpa/jellyfin"})
    CHECK_MESSAGE(publicPosterUrl(QUrl(QString::fromLatin1(url)), QStringLiteral("a"), QStringLiteral("b")).isEmpty(), url);
  CHECK(publicPosterUrl(Server, QStringLiteral("a/../b"), QStringLiteral("t")).isEmpty());
  info = movie();
  info.poster = QUrl();
  CHECK(buildActivity(info, 1)
            .value(QStringLiteral("assets"))
            .toObject()
            .value(QStringLiteral("large_image"))
            .toString()
            .endsWith(QStringLiteral("/packaging/icons/jellyfin-desktop-next.png")));
  info.title = QString::fromUtf8("🎬").repeated(100);
  const QString title = buildActivity(info, 1).value(QStringLiteral("details")).toString();
  CHECK(title.size() <= 128);
  CHECK(title.size() % 2 == 0);
  CHECK_FALSE(title.back().isHighSurrogate());
  CHECK_FALSE(title.contains(QChar::ReplacementCharacter));
}

TEST_CASE("IPC: handshake, split frames, ping, coalesced updates and clearing") {
  const QString prefix = uniquePrefix();
  QLocalServer server;
  REQUIRE(server.listen(prefix + QLatin1Char('0')));
  DiscordIpc ipc({prefix + QLatin1Char('0')});
  const QJsonObject watching = buildActivity(movie(), 1799999990);
  ipc.setActivity(watching);
  ipc.configure(true, AppId);
  REQUIRE(waitFor([&] { return server.hasPendingConnections(); }));
  std::unique_ptr<QLocalSocket> peer(server.nextPendingConnection());
  CHECK(readJson(peer.get()).value(QStringLiteral("client_id")).toString() == AppId);

  const QByteArray readyFrame =
      jsonFrame({{QStringLiteral("cmd"), QStringLiteral("DISPATCH")}, {QStringLiteral("evt"), QStringLiteral("READY")}});
  peer->write(readyFrame.left(5));
  peer->flush();
  pause(30);
  CHECK(peer->bytesAvailable() == 0);
  peer->write(readyFrame.mid(5));
  peer->flush();
  const QJsonObject first = readJson(peer.get());
  CHECK(first.value(QStringLiteral("cmd")).toString() == QStringLiteral("SET_ACTIVITY"));
  CHECK(first.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity")).toObject() == watching);
  CHECK(first.value(QStringLiteral("args")).toObject().value(QStringLiteral("pid")).toDouble() > 0);
  acknowledge(peer.get(), first);
  pause(30);
  // The same activity again is not sent.
  ipc.setActivity(watching);
  pause(30);
  CHECK(peer->bytesAvailable() == 0);

  peer->write(frame(3, "ping"));
  peer->flush();
  REQUIRE(waitFor([&] { return peer->bytesAvailable() == 12; }));
  CHECK(peer->readAll() == frame(4, "ping"));

  PresenceInfo paused = movie();
  paused.playing = false;
  const QJsonObject pausedActivity = buildActivity(paused, 1799999990);
  ipc.setActivity(pausedActivity);
  const QJsonObject pauseRequest = readJson(peer.get());
  CHECK(pauseRequest.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity")).toObject() == pausedActivity);
  // A stop while an update is in flight wins as soon as the reply arrives.
  ipc.setActivity({});
  acknowledge(peer.get(), pauseRequest);
  const QJsonObject clear = readJson(peer.get());
  CHECK(clear.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity")).isNull());
  acknowledge(peer.get(), clear);
  ipc.configure(false, AppId);
  CHECK(waitFor([&] { return peer->state() == QLocalSocket::UnconnectedState; }));
}

TEST_CASE("IPC: after a reconnect the latest activity is sent") {
  const QString prefix = uniquePrefix();
  QLocalServer firstServer;
  QLocalServer nextServer;
  REQUIRE(firstServer.listen(prefix + QLatin1Char('0')));
  REQUIRE(nextServer.listen(prefix + QLatin1Char('1')));
  DiscordIpc ipc({prefix + QLatin1Char('0'), prefix + QLatin1Char('1')});
  ipc.configure(true, AppId);
  REQUIRE(waitFor([&] { return firstServer.hasPendingConnections(); }));
  std::unique_ptr<QLocalSocket> first(firstServer.nextPendingConnection());
  CHECK_FALSE(readJson(first.get()).isEmpty());
  ready(first.get());
  acknowledge(first.get(), readJson(first.get()));
  first->abort();
  const QJsonObject latest = buildActivity(movie(), 1800000000);
  ipc.setActivity(latest);
  REQUIRE(waitFor([&] { return nextServer.hasPendingConnections(); }, 20000));
  std::unique_ptr<QLocalSocket> second(nextServer.nextPendingConnection());
  CHECK(readJson(second.get()).value(QStringLiteral("client_id")).toString() == AppId);
  ready(second.get());
  CHECK(readJson(second.get()).value(QStringLiteral("args")).toObject().value(QStringLiteral("activity")).toObject() == latest);
  ipc.shutdown();
}

TEST_CASE("IPC: an invalid id never connects; a malformed frame disconnects") {
  const QString prefix = uniquePrefix();
  QLocalServer server;
  REQUIRE(server.listen(prefix + QLatin1Char('0')));
  DiscordIpc ipc({prefix + QLatin1Char('0')});
  ipc.configure(true, QStringLiteral("not-an-id"));
  pause(50);
  CHECK_FALSE(server.hasPendingConnections());
  ipc.configure(true, AppId);
  REQUIRE(waitFor([&] { return server.hasPendingConnections(); }));
  std::unique_ptr<QLocalSocket> peer(server.nextPendingConnection());
  CHECK_FALSE(readJson(peer.get()).isEmpty());
  QByteArray invalid(8, '\0');
  qToLittleEndian<quint32>(1, invalid.data());
  qToLittleEndian<quint32>(65537, invalid.data() + 4);
  peer->write(invalid);
  peer->flush();
  CHECK(waitFor([&] { return peer->state() == QLocalSocket::UnconnectedState; }));
  ipc.shutdown();
}

TEST_CASE("Presence keeps the timer through pauses and rebases on seeks and new items") {
  const QString prefix = uniquePrefix();
  QLocalServer server;
  REQUIRE(server.listen(prefix + QLatin1Char('0')));
  DiscordPresence presence({prefix + QLatin1Char('0')});
  qint64 now = 1800000000;
  presence.setClock([&] { return now * 1000; });
  presence.configure(true, AppId);
  REQUIRE(waitFor([&] { return server.hasPendingConnections(); }));
  std::unique_ptr<QLocalSocket> peer(server.nextPendingConnection());
  CHECK_FALSE(readJson(peer.get()).isEmpty());
  ready(peer.get());
  auto next = [&] {
    const QJsonObject request = readJson(peer.get());
    acknowledge(peer.get(), request);
    return request.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity"));
  };
  // Nothing plays yet: the card is cleared.
  CHECK(next().isNull());

  PresenceInfo info = movie();
  info.positionMs = 10'000;
  presence.update(info);
  QElapsedTimer played;
  played.start();
  const QJsonObject playing = next().toObject();
  CHECK(start(playing) == double(now - 10));

  // Paused a while later: the anchor stays.
  now += 300;
  info.playing = false;
  // Updates are sent at most every five seconds, so real time has passed.
  info.positionMs += played.elapsed();
  presence.update(info);
  const QJsonObject paused = next().toObject();
  CHECK(state(paused).contains(QStringLiteral("Paused · 0:1")));
  CHECK_FALSE(paused.contains(QStringLiteral("timestamps")));

  // A seek while paused rebases; playing shows the timer again.
  now += 10;
  info.positionMs = 600'000;
  info.playing = true;
  presence.update(info);
  // The test clock stands still while real time plays on, so allow for the
  // seconds the coalesced update waited.
  CHECK(std::abs(start(next().toObject()) - double(now - 600)) <= 20);

  presence.update(std::nullopt);
  CHECK(next().isNull());
}

TEST_CASE("The poster, which shows the server's address, is on the card only when opted in") {
  const QString prefix = uniquePrefix();
  QLocalServer server;
  REQUIRE(server.listen(prefix + QLatin1Char('0')));
  DiscordPresence presence({prefix + QLatin1Char('0')});
  presence.configure(true, AppId);
  REQUIRE(waitFor([&] { return server.hasPendingConnections(); }));
  std::unique_ptr<QLocalSocket> peer(server.nextPendingConnection());
  CHECK_FALSE(readJson(peer.get()).isEmpty());
  ready(peer.get());
  auto next = [&] {
    const QJsonObject request = readJson(peer.get());
    acknowledge(peer.get(), request);
    return request.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity")).toObject();
  };
  auto image = [](const QJsonObject& activity) {
    return activity.value(QStringLiteral("assets")).toObject().value(QStringLiteral("large_image")).toString();
  };
  CHECK(next().isEmpty());

  const PresenceInfo info = movie();
  REQUIRE(info.poster.isValid());
  presence.update(info);
  const QString hidden = image(next());
  CHECK_FALSE(hidden.contains(Server.host()));
  CHECK_FALSE(hidden.isEmpty());

  presence.setShowPoster(true);
  CHECK(image(next()) == info.poster.toString(QUrl::FullyEncoded));
  presence.setShowPoster(false);
  CHECK(image(next()) == hidden);
}

TEST_CASE("Links for friends come from the provider ids; two of them are buttons") {
  using Kind = PresenceInfo::Kind;
  QHash<QString, QString> ids{{QStringLiteral("Imdb"), QStringLiteral("tt2543164")},
                              {QStringLiteral("Tmdb"), QStringLiteral("329865")}};
  auto links = presenceLinks(Kind::Movie, ids);
  QStringList providers;
  for (const PresenceLink& link : links) providers << link.provider;
  CHECK(providers == QStringList{QStringLiteral("imdb"), QStringLiteral("tmdb"), QStringLiteral("letterboxd"),
                                 QStringLiteral("trakt")});
  CHECK(links[0] == PresenceLink{QStringLiteral("IMDb"), QUrl(QStringLiteral("https://www.imdb.com/title/tt2543164/")),
                                 QStringLiteral("imdb")});
  CHECK(links[1].url == QUrl(QStringLiteral("https://www.themoviedb.org/movie/329865")));
  CHECK(links[2].url == QUrl(QStringLiteral("https://letterboxd.com/imdb/tt2543164/")));
  CHECK(links[3].url == QUrl(QStringLiteral("https://trakt.tv/search/imdb/tt2543164?id_type=movie")));
  // Anime: Shikimori first; a series' TMDB page is under /tv; no Letterboxd.
  ids.insert(QStringLiteral("Shikimori"), QStringLiteral("5114"));
  ids.insert(QStringLiteral("AniList"), QStringLiteral("5114"));
  ids.insert(QStringLiteral("MyAnimeList"), QStringLiteral("5114"));
  links = presenceLinks(Kind::Episode, ids);
  providers.clear();
  for (const PresenceLink& link : links) providers << link.provider;
  CHECK(providers == QStringList{QStringLiteral("shikimori"), QStringLiteral("imdb"), QStringLiteral("tmdb"),
                                 QStringLiteral("anilist"), QStringLiteral("myanimelist"), QStringLiteral("trakt")});
  CHECK(links[0].url == QUrl(QStringLiteral("https://shikimori.one/animes/5114")));
  CHECK(links[3].url == QUrl(QStringLiteral("https://anilist.co/anime/5114")));
  CHECK(links[4].url == QUrl(QStringLiteral("https://myanimelist.net/anime/5114")));
  CHECK(links[5].url == QUrl(QStringLiteral("https://trakt.tv/search/imdb/tt2543164?id_type=show")));
  CHECK(presenceLinks(Kind::Episode, {{QStringLiteral("Tmdb"), QStringLiteral("1399")}})[0].url ==
        QUrl(QStringLiteral("https://www.themoviedb.org/tv/1399")));
  // Only a TMDB id: Letterboxd and Trakt find the film by it.
  links = presenceLinks(Kind::Movie, {{QStringLiteral("Tmdb"), QStringLiteral("329865")}});
  REQUIRE(links.size() == 3);
  CHECK(links[1].url == QUrl(QStringLiteral("https://letterboxd.com/tmdb/329865/")));
  CHECK(links[2].url == QUrl(QStringLiteral("https://trakt.tv/search/tmdb/329865?id_type=movie")));
  // Malformed ids give no link.
  CHECK(presenceLinks(Kind::Movie, {{QStringLiteral("Imdb"), QStringLiteral("x/../y")}}).isEmpty());
  CHECK(presenceLinks(Kind::Movie, {{QStringLiteral("AniList"), QStringLiteral("12a")}}).isEmpty());
  // Music: the release on MusicBrainz and the track on Last.fm.
  links = presenceLinks(Kind::Music, {{QStringLiteral("MusicBrainzAlbum"), QStringLiteral("a1b2c3d4-0000-0000-0000-000000000000")}},
                        QStringLiteral("Daft Punk"), QStringLiteral("One More Time"));
  REQUIRE(links.size() == 2);
  CHECK(links[0].url.toString() == QStringLiteral("https://musicbrainz.org/release/a1b2c3d4-0000-0000-0000-000000000000"));
  CHECK(links[1].url.toString(QUrl::FullyEncoded) == QStringLiteral("https://www.last.fm/music/Daft+Punk/_/One+More+Time"));
  CHECK(presenceLinks(Kind::LiveTv, ids).isEmpty());

  PresenceInfo info = movie();
  info.links = presenceLinks(Kind::Movie, {{QStringLiteral("Imdb"), QStringLiteral("tt2543164")}});
  QJsonObject activity = buildActivity(info, 1);
  QJsonArray buttons = activity.value(QStringLiteral("buttons")).toArray();
  REQUIRE(buttons.size() == 2);
  CHECK(buttons[0].toObject().value(QStringLiteral("label")).toString() == QStringLiteral("IMDb"));
  CHECK(buttons[1].toObject().value(QStringLiteral("label")).toString() == QStringLiteral("Letterboxd"));
  CHECK(activity.value(QStringLiteral("details_url")).toString() == QStringLiteral("https://www.imdb.com/title/tt2543164/"));
}

TEST_CASE("The user chooses the two link buttons; a site without an id gives none") {
  using Kind = PresenceInfo::Kind;
  auto labels = [](const QJsonObject& activity) {
    QStringList out;
    for (const QJsonValue& button : activity.value(QStringLiteral("buttons")).toArray())
      out << button.toObject().value(QStringLiteral("label")).toString();
    return out;
  };
  PresenceInfo info = movie();
  info.links = presenceLinks(Kind::Movie, {{QStringLiteral("Imdb"), QStringLiteral("tt2543164")},
                                          {QStringLiteral("Tmdb"), QStringLiteral("329865")}});
  PresenceStyle style;
  style.links = {QStringLiteral("trakt"), QStringLiteral("letterboxd")};
  CHECK(labels(buildActivity(info, 1, style)) == QStringList{QStringLiteral("Trakt"), QStringLiteral("Letterboxd")});
  // AniList has no id for this film: that button is left out.
  style.links = {QStringLiteral("anilist"), QStringLiteral("tmdb")};
  CHECK(labels(buildActivity(info, 1, style)) == QStringList{QStringLiteral("TMDB")});
  // "auto" takes the next link the other choice does not want.
  style.links = {QStringLiteral("auto"), QStringLiteral("imdb")};
  CHECK(labels(buildActivity(info, 1, style)) == QStringList{QStringLiteral("TMDB"), QStringLiteral("IMDb")});
  style.links = {QStringLiteral("none"), QStringLiteral("none")};
  CHECK_FALSE(buildActivity(info, 1, style).contains(QStringLiteral("buttons")));
  // A video site for music counts as automatic.
  PresenceInfo track;
  track.kind = Kind::Music;
  track.title = QStringLiteral("One More Time");
  track.playing = true;
  track.links = presenceLinks(Kind::Music, {}, QStringLiteral("Daft Punk"), QStringLiteral("One More Time"));
  style.links = {QStringLiteral("imdb"), QStringLiteral("lastfm")};
  CHECK(labels(buildActivity(track, 1, style)) == QStringList{QStringLiteral("Last.fm")});
  style.links = {QStringLiteral("imdb"), QStringLiteral("trakt")};
  CHECK(labels(buildActivity(track, 1, style)) == QStringList{QStringLiteral("Last.fm")});
}

TEST_CASE("The card names the opening, the credits and a movie's chapter while they play") {
  PresenceInfo info = movie();
  info.title = QStringLiteral("Arrival");
  info.segments = {{0, 90'000, QStringLiteral("Intro"), {}}, {6'000'000, 6'300'000, QStringLiteral("Outro"), {}},
                   {200'000, 260'000, QStringLiteral("Commercial"), {}}};
  info.chapters = {{0, 0, {}, QStringLiteral("Chapter 1")}, {100'000, 0, {}, QStringLiteral("The Shell")},
                   {300'000, 0, {}, QStringLiteral("00:05:00.000")}, {400'000, 0, {}, QStringLiteral("Heptapods")}};
  info.positionMs = 30'000;
  CHECK(presencePart(info) == QStringLiteral("Opening"));
  CHECK(state(buildActivity(info, 1)) == QStringLiteral("Movie · 2016 · Opening"));
  info.positionMs = 6'100'000;
  CHECK(presencePart(info) == QStringLiteral("Credits"));
  info.positionMs = 120'000;
  CHECK(presencePart(info) == QStringLiteral("The Shell"));
  // Commercials are not named; the chapter is.
  info.positionMs = 210'000;
  CHECK(presencePart(info) == QStringLiteral("The Shell"));
  // Generic chapter names say nothing.
  info.positionMs = 350'000;
  CHECK(presencePart(info).isEmpty());
  info.positionMs = 95'000;
  CHECK(presencePart(info).isEmpty());
  info.positionMs = 450'000;
  CHECK(presencePart(info) == QStringLiteral("Heptapods"));
  // Paused: the position is said instead; without the title, nothing.
  info.playing = false;
  CHECK(presencePart(info).isEmpty());
  info.playing = true;
  CHECK(state(buildActivity(info, 1, PresenceStyle{false})).isEmpty());
  // Episodes: segments, not chapters.
  info.kind = PresenceInfo::Kind::Episode;
  CHECK(presencePart(info).isEmpty());
  info.positionMs = 10'000;
  CHECK(presencePart(info) == QStringLiteral("Opening"));
  info.segments = {{0, 60'000, QStringLiteral("Recap"), {}}};
  CHECK(presencePart(info) == QStringLiteral("Recap"));
}

TEST_CASE("An episode's second line has its own name, not the playing \"Series – Episode\" title") {
  PresenceInfo info;
  info.detailsKnown = true;
  info.kind = PresenceInfo::Kind::Episode;
  info.title = QStringLiteral("A Series – Pilot");
  info.seriesName = QStringLiteral("A Series");
  info.season = 1;
  info.episode = 4;
  info.playing = true;
  // Only the playing title is known: the series part is taken off.
  QJsonObject activity = buildActivity(info, 1800000000);
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("A Series"));
  CHECK(state(activity) == QStringLiteral("S1 E4 · Pilot"));
  // The item's own name wins.
  info.episodeName = QStringLiteral("The Pilot");
  CHECK(state(buildActivity(info, 1800000000)) == QStringLiteral("S1 E4 · The Pilot"));
  // No name of its own: only the number.
  info.episodeName.clear();
  info.title = QStringLiteral("A Series");
  CHECK(state(buildActivity(info, 1800000000)) == QStringLiteral("S1 E4"));
}

TEST_CASE("The poster's tooltip counts the season's episodes") {
  PresenceInfo info;
  info.kind = PresenceInfo::Kind::Episode;
  info.title = QStringLiteral("Pilot");
  info.seriesName = QStringLiteral("Show");
  info.season = 1;
  info.episode = 5;
  info.playing = true;
  info.genres = {QStringLiteral("Drama")};
  auto largeText = [](const QJsonObject& activity) {
    return activity.value(QStringLiteral("assets")).toObject().value(QStringLiteral("large_text")).toString();
  };
  CHECK(largeText(buildActivity(info, 1)) == QStringLiteral("Show"));
  info.seasonEpisodeCount = 12;
  CHECK(largeText(buildActivity(info, 1)) == QStringLiteral("Episode 5 of 12"));
  // A number past the count (specials, a wrong count): not said.
  info.episode = 13;
  CHECK(largeText(buildActivity(info, 1)) == QStringLiteral("Show"));
}

TEST_CASE("A room is a Discord party; the Join button is opt-in and carries only ids") {
  const QString server = QStringLiteral("1b0b7b55a7f04e05a7b6a07e5c3a2b11");
  const QString room = QStringLiteral("0f8fad5b-d9cb-469f-a165-70867728950e");
  PresenceInfo info = movie();
  info.links = presenceLinks(PresenceInfo::Kind::Movie, {{QStringLiteral("Imdb"), QStringLiteral("tt2543164")}});
  info.groupSize = 3;
  info.groupId = room;
  QJsonObject activity = buildActivity(info, 1);
  CHECK(state(activity) == QStringLiteral("Movie · 2016 · Watching together"));
  const QJsonObject party = activity.value(QStringLiteral("party")).toObject();
  CHECK(party.value(QStringLiteral("size")).toArray() == QJsonArray{3, PartyMax});
  CHECK_FALSE(party.value(QStringLiteral("id")).toString().isEmpty());
  CHECK_FALSE(QJsonDocument(activity).toJson().contains(room.toUtf8()));
  info.groupSize = 14;
  CHECK(buildActivity(info, 1).value(QStringLiteral("party")).toObject().value(QStringLiteral("size")).toArray() ==
        QJsonArray{14, 14});
  info.groupSize = 1;
  CHECK_FALSE(buildActivity(info, 1).contains(QStringLiteral("party")));
  info.groupSize = 3;

  // Join: off unless chosen; then the first button, the second a link.
  PresenceStyle style;
  style.serverId = server;
  CHECK(buildActivity(info, 1, style).value(QStringLiteral("buttons")).toArray().size() == 2);
  style.joinButton = true;
  activity = buildActivity(info, 1, style);
  const QJsonArray buttons = activity.value(QStringLiteral("buttons")).toArray();
  REQUIRE(buttons.size() == 2);
  const QString url = buttons[0].toObject().value(QStringLiteral("url")).toString();
  CHECK(buttons[0].toObject().value(QStringLiteral("label")).toString() == QStringLiteral("Join the room"));
  CHECK(url == QStringLiteral("https://devln737.github.io/jellyfin-plugins/join.html#server=") + server +
                   QStringLiteral("&room=") + room);
  CHECK(buttons[1].toObject().value(QStringLiteral("label")).toString() == QStringLiteral("IMDb"));
  CHECK(activity.value(QStringLiteral("details_url")).toString() == QStringLiteral("https://www.imdb.com/title/tt2543164/"));
  // The server's address never goes into it.
  CHECK_FALSE(url.contains(QStringLiteral("media.example.org")));
  // Also when only the kind is shown; never outside a room or without ids.
  CHECK(buildActivity(info, 1, PresenceStyle{false, {}, true, server}).value(QStringLiteral("buttons")).toArray().size() == 1);
  info.groupSize = 0;
  info.groupId.clear();
  CHECK(buildActivity(info, 1, style).value(QStringLiteral("buttons")).toArray().size() == 2);
  style.serverId = QStringLiteral("not an id");
  info.groupSize = 3;
  info.groupId = room;
  CHECK(buildActivity(info, 1, style).value(QStringLiteral("buttons")).toArray()[0].toObject().value(QStringLiteral("label")).toString() ==
        QStringLiteral("IMDb"));

  // The page hands this to the app.
  const auto link = parseJoinLink(QStringLiteral("jellyfin-desktop-next://join?server=%1&room=%2").arg(server, room));
  REQUIRE(link);
  CHECK(link->serverId == server);
  CHECK(link->groupId == room);
  CHECK_FALSE(parseJoinLink(QStringLiteral("jellyfin-desktop-next://join?server=x&room=%1").arg(room)));
  CHECK_FALSE(parseJoinLink(QStringLiteral("https://join?server=%1&room=%2").arg(server, room)));
  CHECK_FALSE(parseJoinLink(QStringLiteral("jellyfin-desktop-next://open?server=%1&room=%2").arg(server, room)));
  CHECK_FALSE(parseJoinLink(QStringLiteral("--tv")));
  CHECK(joinPageUrl(server, QStringLiteral("../../evil")).isEmpty());
}

TEST_CASE("The provider's poster comes before the server's; the tooltip has genres and rating") {
  PresenceInfo info = movie();
  info.externalPoster = QUrl(QStringLiteral("https://image.tmdb.org/t/p/w500/poster.jpg"));
  info.genres = {QStringLiteral("Drama"), QStringLiteral("Sci-Fi"), QStringLiteral("Mystery")};
  info.rating = 7.9;
  const QJsonObject assets = buildActivity(info, 1).value(QStringLiteral("assets")).toObject();
  CHECK(assets.value(QStringLiteral("large_image")).toString() == QStringLiteral("https://image.tmdb.org/t/p/w500/poster.jpg"));
  CHECK(assets.value(QStringLiteral("large_text")).toString() == QStringLiteral("Arrival (2016) · Drama, Sci-Fi · ★ 7.9"));
  // Not https: not used.
  info.externalPoster = QUrl(QStringLiteral("http://image.tmdb.org/t/p/w500/poster.jpg"));
  CHECK(buildActivity(info, 1).value(QStringLiteral("assets")).toObject().value(QStringLiteral("large_image")).toString() ==
        info.poster.toString(QUrl::FullyEncoded));
}

TEST_CASE("Without the title the card says only the kind, with no poster or links") {
  PresenceInfo info = movie();
  info.links = presenceLinks(PresenceInfo::Kind::Movie, {{QStringLiteral("Imdb"), QStringLiteral("tt2543164")}});
  info.groupSize = 2;
  const QJsonObject activity = buildActivity(info, 1, PresenceStyle{false});
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("Movie"));
  CHECK(state(activity) == QStringLiteral("Watching together"));
  CHECK_FALSE(activity.contains(QStringLiteral("buttons")));
  CHECK_FALSE(activity.contains(QStringLiteral("status_display_type")));
  const QByteArray json = QJsonDocument(activity).toJson();
  CHECK_FALSE(json.contains("Arrival"));
  CHECK_FALSE(json.contains("media.example.org"));
}

TEST_CASE("Live TV shows the channel and what is on, with an elapsed timer only") {
  PresenceInfo info;
  info.kind = PresenceInfo::Kind::LiveTv;
  info.title = QStringLiteral("Channel One");
  info.program = QStringLiteral("News");
  info.durationMs = 3'600'000;
  info.playing = true;
  QJsonObject activity = buildActivity(info, 1800000000);
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("Channel One"));
  CHECK(state(activity) == QStringLiteral("News"));
  CHECK_FALSE(activity.value(QStringLiteral("timestamps")).toObject().contains(QStringLiteral("end")));
  info.program.clear();
  CHECK(state(buildActivity(info, 1800000000)) == QStringLiteral("Live"));
}

TEST_CASE("Privacy: hidden for now, by kind and by library") {
  PresenceInfo info = movie();
  PresencePrivacy privacy;
  CHECK(presenceAllowed(info, privacy));
  privacy.hidden = true;
  CHECK_FALSE(presenceAllowed(info, privacy));
  privacy = {};
  privacy.movies = false;
  CHECK_FALSE(presenceAllowed(info, privacy));
  info.kind = PresenceInfo::Kind::Music;
  CHECK(presenceAllowed(info, privacy));
  privacy = {};
  privacy.hiddenLibraries = {QStringLiteral("home-videos")};
  // The library is not known yet: not shown.
  CHECK_FALSE(presenceAllowed(info, privacy));
  info.librariesKnown = true;
  info.libraryIds = {QStringLiteral("root"), QStringLiteral("music")};
  CHECK(presenceAllowed(info, privacy));
  info.libraryIds.append(QStringLiteral("home-videos"));
  CHECK_FALSE(presenceAllowed(info, privacy));
}

TEST_CASE("Presence removes the card after a long pause and when hidden") {
  const QString prefix = uniquePrefix();
  QLocalServer server;
  REQUIRE(server.listen(prefix + QLatin1Char('0')));
  DiscordPresence presence({prefix + QLatin1Char('0')});
  qint64 now = 1800000000;
  presence.setClock([&] { return now * 1000; });
  presence.configure(true, AppId);
  REQUIRE(waitFor([&] { return server.hasPendingConnections(); }));
  std::unique_ptr<QLocalSocket> peer(server.nextPendingConnection());
  CHECK_FALSE(readJson(peer.get()).isEmpty());
  ready(peer.get());
  auto next = [&] {
    const QJsonObject request = readJson(peer.get());
    acknowledge(peer.get(), request);
    return request.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity"));
  };
  CHECK(next().isNull());

  PresenceInfo info = movie();
  info.playing = false;
  presence.update(info);
  CHECK(state(next().toObject()).contains(QStringLiteral("Paused")));
  // Ten minutes later the card goes; playing brings it back.
  now += DiscordPresence::PauseHideSeconds;
  presence.update(info);
  CHECK(next().isNull());
  info.playing = true;
  presence.update(info);
  CHECK(next().toObject().contains(QStringLiteral("timestamps")));

  PresencePrivacy privacy;
  privacy.hidden = true;
  presence.setPrivacy(privacy);
  CHECK(next().isNull());
  privacy.hidden = false;
  privacy.showTitle = false;
  presence.setPrivacy(privacy);
  CHECK(next().toObject().value(QStringLiteral("details")).toString() == QStringLiteral("Movie"));
}

TEST_CASE("Text limits: characters, not bytes; at least two; the tail of the state survives") {
  // Cyrillic is two bytes a letter; Discord counts letters.
  PresenceInfo info = movie();
  info.title = QString::fromUtf8("Ж").repeated(100);
  CHECK(buildActivity(info, 1).value(QStringLiteral("details")).toString().size() == 100);
  info.title = QString::fromUtf8("Ж").repeated(200);
  CHECK(buildActivity(info, 1).value(QStringLiteral("details")).toString().size() == 128);
  CHECK(presenceText(QString::fromUtf8("a🎬"), 2) == QStringLiteral("a"));
  CHECK_FALSE(presenceTextFits(QString::fromUtf8("🎬")));
  CHECK(presenceTextFits(QStringLiteral("Up")));

  // A one-letter title is too short for Discord: the kind is added.
  info = movie();
  info.title = QStringLiteral("M");
  QJsonObject activity = buildActivity(info, 1);
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("M · Movie"));
  CHECK(activity.value(QStringLiteral("assets")).toObject().value(QStringLiteral("large_text")).toString() ==
        QStringLiteral("M (2016)"));
  PresenceInfo track;
  track.kind = PresenceInfo::Kind::Music;
  track.title = QStringLiteral("9");
  track.album = QStringLiteral("1");
  track.playing = true;
  activity = buildActivity(track, 1);
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("9 · Music"));
  // An optional text that is too short is left out.
  CHECK_FALSE(activity.value(QStringLiteral("assets")).toObject().contains(QStringLiteral("large_text")));
  CHECK_FALSE(activity.contains(QStringLiteral("state")));

  // A long episode name is clipped so the group and the position still show.
  PresenceInfo episode;
  episode.kind = PresenceInfo::Kind::Episode;
  episode.seriesName = QStringLiteral("Show");
  episode.title = QString::fromUtf8("Очень длинное название серии ").repeated(8);
  episode.season = 1;
  episode.episode = 2;
  episode.groupSize = 3;
  episode.positionMs = 65'000;
  const QString line = state(buildActivity(episode, 1));
  CHECK(line.size() <= 128);
  CHECK(line.startsWith(QStringLiteral("S1 E2 · ")));
  CHECK(line.endsWith(QStringLiteral(" · Watching together · Paused · 1:05")));
}

TEST_CASE("The timer anchor does not move with rounding; a seek or another speed moves it") {
  const qint64 base = 1800000000'000;
  // Half a second off the whole: plain rounding would flip between two.
  const qint64 anchor = presenceStart(0, 10'000, true, base + 500);
  CHECK(anchor == 1800000000 - 9);
  // Every sample over three seconds, the position a little behind or ahead.
  for (int t = 0; t <= 3000; t += 50) {
    const int jitter = (t / 50) % 2 == 0 ? 40 : -40;
    CHECK(presenceStart(anchor, 10'000 + t + jitter, true, base + 500 + t) == anchor);
  }
  // A seek: rebased.
  CHECK(presenceStart(anchor, 60'000, true, base + 1000) == 1800000000 + 1 - 60);
  // Twice as fast: position 60 s is 30 s of real time.
  CHECK(presenceStart(0, 60'000, true, base, 2.0) == 1800000000 - 30);
  PresenceInfo info = movie();
  info.durationMs = 6'000'000;
  info.rate = 2.0;
  const QJsonObject activity = buildActivity(info, 1800000000);
  CHECK(activity.value(QStringLiteral("timestamps")).toObject().value(QStringLiteral("end")).toDouble() ==
        1800000000.0 + 3000);
}

TEST_CASE("Audiobooks are listened to, music videos and other videos are not movies") {
  PresenceInfo book;
  book.kind = PresenceInfo::Kind::Audiobook;
  book.title = QStringLiteral("The Hobbit");
  book.artist = QStringLiteral("J. R. R. Tolkien");
  book.playing = true;
  book.groupSize = 2;
  QJsonObject activity = buildActivity(book, 1);
  CHECK(activity.value(QStringLiteral("type")).toInt() == 2);
  CHECK(state(activity) == QStringLiteral("J. R. R. Tolkien"));
  CHECK(activity.value(QStringLiteral("assets")).toObject().value(QStringLiteral("small_text")).toString().isEmpty());
  CHECK(presenceLinks(PresenceInfo::Kind::Audiobook, {{QStringLiteral("Imdb"), QStringLiteral("tt1")}}).isEmpty());

  PresenceInfo video = movie();
  video.kind = PresenceInfo::Kind::Video;
  video.year = 2020;
  activity = buildActivity(video, 1);
  CHECK(activity.value(QStringLiteral("type")).toInt() == 3);
  CHECK(state(activity) == QStringLiteral("Video · 2020"));

  PresenceInfo clip;
  clip.kind = PresenceInfo::Kind::MusicVideo;
  clip.title = QStringLiteral("Around the World");
  clip.artist = QStringLiteral("Daft Punk");
  clip.album = QStringLiteral("Homework");
  clip.playing = true;
  activity = buildActivity(clip, 1);
  CHECK(activity.value(QStringLiteral("type")).toInt() == 3);
  CHECK(state(activity) == QStringLiteral("Daft Punk"));

  PresencePrivacy privacy;
  privacy.audiobooks = false;
  CHECK_FALSE(presenceAllowed(book, privacy));
  CHECK(presenceAllowed(video, privacy));
  privacy = {};
  privacy.videos = false;
  CHECK_FALSE(presenceAllowed(video, privacy));
  CHECK(presenceAllowed(clip, privacy));
  privacy = {};
  privacy.music = false;
  CHECK_FALSE(presenceAllowed(clip, privacy));
}

TEST_CASE("Without details the kind is a guess: every kind must be shown, and none is named") {
  PresenceInfo info = movie();
  info.title = QStringLiteral("The Pilot");
  info.detailsKnown = false;
  PresencePrivacy privacy;
  CHECK(presenceAllowed(info, privacy));
  for (bool PresencePrivacy::*kind : {&PresencePrivacy::movies, &PresencePrivacy::series, &PresencePrivacy::music,
                                      &PresencePrivacy::liveTv, &PresencePrivacy::audiobooks, &PresencePrivacy::videos}) {
    privacy = {};
    privacy.*kind = false;
    CHECK_FALSE(presenceAllowed(info, privacy));
  }
  const QJsonObject activity = buildActivity(info, 1);
  CHECK(activity.value(QStringLiteral("details")).toString() == QStringLiteral("The Pilot"));
  CHECK_FALSE(activity.contains(QStringLiteral("state")));
  CHECK(buildActivity(info, 1, PresenceStyle{false}).value(QStringLiteral("details")).toString() == QStringLiteral("Video"));
}

TEST_CASE("Links may be as long as Discord allows; the app's icon is not repeated as a badge") {
  const QString artist = QString::fromUtf8("Исполнитель с очень длинным именем");
  const QString track = QString::fromUtf8("Песня с очень длинным названием");
  const auto links = presenceLinks(PresenceInfo::Kind::Music, {}, artist, track);
  REQUIRE(links.size() == 1);
  const int length = static_cast<int>(links[0].url.toString(QUrl::FullyEncoded).size());
  CHECK(length > 256);
  CHECK(length <= 512);
  PresenceInfo info = movie();
  info.links = links;
  CHECK(buildActivity(info, 1).value(QStringLiteral("buttons")).toArray().size() == 1);

  QJsonObject assets = buildActivity(info, 1).value(QStringLiteral("assets")).toObject();
  CHECK(assets.value(QStringLiteral("small_image")).toString() == presenceLogoUrl());
  info.poster = QUrl();
  assets = buildActivity(info, 1).value(QStringLiteral("assets")).toObject();
  CHECK(assets.value(QStringLiteral("large_image")).toString() == presenceLogoUrl());
  CHECK_FALSE(assets.contains(QStringLiteral("small_image")));
  CHECK_FALSE(assets.contains(QStringLiteral("small_text")));
}

namespace {
  // A connected fake Discord for one DiscordPresence or DiscordIpc.
  struct FakeDiscord {
    QLocalServer server;
    std::unique_ptr<QLocalSocket> peer;

    bool accept() {
      if (!waitFor([&] { return server.hasPendingConnections(); }, 20000)) return false;
      peer.reset(server.nextPendingConnection());
      if (readJson(peer.get()).isEmpty()) return false;
      ready(peer.get());
      return true;
    }
    QJsonObject request() { return readJson(peer.get()); }
    QJsonValue next() {
      const QJsonObject request = readJson(peer.get());
      acknowledge(peer.get(), request);
      return request.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity"));
    }
    void refuse(const QJsonObject& request) {
      peer->write(jsonFrame({{QStringLiteral("cmd"), QStringLiteral("SET_ACTIVITY")},
                             {QStringLiteral("evt"), QStringLiteral("ERROR")},
                             {QStringLiteral("nonce"), request.value(QStringLiteral("nonce"))},
                             {QStringLiteral("data"), QJsonObject{{QStringLiteral("code"), 4000}}}}));
      peer->flush();
    }
  };
} // namespace

TEST_CASE("IPC: an activity Discord refuses clears the card and is not sent again until it changes") {
  const QString prefix = uniquePrefix();
  FakeDiscord discord;
  REQUIRE(discord.server.listen(prefix + QLatin1Char('0')));
  DiscordIpc ipc({prefix + QLatin1Char('0')});
  ipc.configure(true, AppId);
  REQUIRE(discord.accept());
  CHECK(discord.next().isNull());

  PresenceInfo info = movie();
  const QJsonObject shown = buildActivity(info, 1800000000);
  ipc.setActivity(shown);
  CHECK(discord.next().toObject() == shown);
  info.title = QStringLiteral("Refused");
  const QJsonObject refused = buildActivity(info, 1800000000);
  ipc.setActivity(refused);
  const QJsonObject request = discord.request();
  CHECK(request.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity")).toObject() == refused);
  discord.refuse(request);
  // The connection stays; the card, which showed the previous item, is
  // cleared instead.
  CHECK(discord.next().isNull());
  CHECK(discord.peer->state() == QLocalSocket::ConnectedState);
  // The same activity again: nothing is sent, also after the coalescing wait.
  ipc.setActivity(refused);
  pause(5500);
  CHECK(discord.peer->bytesAvailable() == 0);
  // A changed one is sent.
  info.title = QStringLiteral("Arrival 2");
  const QJsonObject changed = buildActivity(info, 1800000000);
  ipc.setActivity(changed);
  CHECK(discord.next().toObject() == changed);
  ipc.shutdown();
}

TEST_CASE("IPC: a Close frame from Discord reconnects and sends the latest activity") {
  const QString prefix = uniquePrefix();
  FakeDiscord discord;
  REQUIRE(discord.server.listen(prefix + QLatin1Char('0')));
  DiscordIpc ipc({prefix + QLatin1Char('0')});
  ipc.configure(true, AppId);
  REQUIRE(discord.accept());
  CHECK(discord.next().isNull());
  discord.peer->write(frame(2, QJsonDocument(QJsonObject{{QStringLiteral("code"), 1000}}).toJson(QJsonDocument::Compact)));
  discord.peer->flush();
  CHECK(waitFor([&] { return discord.peer->state() == QLocalSocket::UnconnectedState; }));
  const QJsonObject latest = buildActivity(movie(), 1800000000);
  ipc.setActivity(latest);
  REQUIRE(discord.accept());
  CHECK(discord.next().toObject() == latest);
  ipc.shutdown();
}

TEST_CASE("Presence: the card stays briefly when an item ends, so a queue does not blink") {
  const QString prefix = uniquePrefix();
  FakeDiscord discord;
  REQUIRE(discord.server.listen(prefix + QLatin1Char('0')));
  DiscordPresence presence({prefix + QLatin1Char('0')});
  presence.configure(true, AppId);
  REQUIRE(discord.accept());
  CHECK(discord.next().isNull());

  PresenceInfo first;
  first.kind = PresenceInfo::Kind::Music;
  first.itemId = QStringLiteral("track1");
  first.title = QStringLiteral("One");
  first.playing = true;
  presence.update(first);
  CHECK(discord.next().toObject().value(QStringLiteral("details")).toString() == QStringLiteral("One"));
  // The track ends and the next one starts: no empty card in between.
  presence.update(std::nullopt, true);
  PresenceInfo second = first;
  second.itemId = QStringLiteral("track2");
  second.title = QStringLiteral("Two");
  presence.update(second);
  CHECK(discord.next().toObject().value(QStringLiteral("details")).toString() == QStringLiteral("Two"));
  // Nothing follows: the card goes after the grace.
  QElapsedTimer ended;
  ended.start();
  presence.update(std::nullopt, true);
  CHECK(discord.next().isNull());
  CHECK(ended.elapsed() >= DiscordPresence::EndedGraceMs - 100);
  // Stopping clears at once.
  presence.update(first);
  CHECK(discord.next().toObject().value(QStringLiteral("details")).toString() == QStringLiteral("One"));
  ended.restart();
  presence.update(std::nullopt);
  CHECK(discord.next().isNull());
  CHECK(ended.elapsed() < DiscordPresence::EndedGraceMs);
}

TEST_CASE("Presence: an item without details waits, and a hidden kind never flashes") {
  const QString prefix = uniquePrefix();
  FakeDiscord discord;
  REQUIRE(discord.server.listen(prefix + QLatin1Char('0')));
  DiscordPresence presence({prefix + QLatin1Char('0')});
  qint64 now = 1800000000'000;
  presence.setClock([&] { return now; });
  PresencePrivacy privacy;
  privacy.series = false;
  presence.setPrivacy(privacy);
  presence.configure(true, AppId);
  REQUIRE(discord.accept());
  CHECK(discord.next().isNull());

  // An episode whose details have not come: series are hidden, so the
  // guess must not show it, neither at once nor after the grace.
  PresenceInfo unknown;
  unknown.itemId = QStringLiteral("episode1");
  unknown.title = QStringLiteral("The Pilot");
  unknown.playing = true;
  unknown.detailsKnown = false;
  presence.update(unknown);
  now += DiscordPresence::DetailsGraceMs + 1000;
  presence.update(unknown);
  // The details say it is an episode: still hidden.
  PresenceInfo episode = unknown;
  episode.detailsKnown = true;
  episode.kind = PresenceInfo::Kind::Episode;
  episode.seriesName = QStringLiteral("Show");
  presence.update(episode);
  // A movie is shown: it is the first card after the empty one.
  PresenceInfo film = movie();
  film.itemId = QStringLiteral("movie1");
  presence.update(film);
  CHECK(discord.next().toObject().value(QStringLiteral("details")).toString() == QStringLiteral("Arrival"));

  // With every kind shown, an unknown item appears only after the grace.
  presence.setPrivacy({});
  PresenceInfo other = unknown;
  other.itemId = QStringLiteral("video1");
  other.title = QStringLiteral("Holiday");
  presence.update(other);
  CHECK(discord.next().isNull());
  now += DiscordPresence::DetailsGraceMs;
  presence.update(other);
  const QJsonObject shown = discord.next().toObject();
  CHECK(shown.value(QStringLiteral("details")).toString() == QStringLiteral("Holiday"));
  CHECK_FALSE(shown.contains(QStringLiteral("state")));
}

TEST_CASE("A computer clock that is off: the timer uses the server's time") {
  const QString prefix = uniquePrefix();
  QLocalServer server;
  REQUIRE(server.listen(prefix + QLatin1Char('0')));
  DiscordPresence presence({prefix + QLatin1Char('0')});
  qint64 now = 1800000000;
  std::optional<qint64> correction;
  presence.setClock([&] { return now * 1000; });
  presence.setClockCorrection([&] { return correction; });
  presence.configure(true, AppId);
  REQUIRE(waitFor([&] { return server.hasPendingConnections(); }));
  std::unique_ptr<QLocalSocket> peer(server.nextPendingConnection());
  CHECK_FALSE(readJson(peer.get()).isEmpty());
  ready(peer.get());
  auto next = [&] {
    const QJsonObject request = readJson(peer.get());
    acknowledge(peer.get(), request);
    return request.value(QStringLiteral("args")).toObject().value(QStringLiteral("activity"));
  };
  CHECK(next().isNull());

  // Not measured yet: the computer's clock.
  PresenceInfo info = movie();
  info.positionMs = 600'000;
  presence.update(info);
  CHECK(std::abs(start(next().toObject()) - double(now - 600)) <= 10);

  // The computer runs two hours ahead of the server: the start moves back
  // by two hours, so Discord does not see a start in the future (00:00).
  correction = -2 * 3600 * 1000;
  info.title = QStringLiteral("Another movie");
  info.itemId = QStringLiteral("another");
  presence.update(info);
  CHECK(std::abs(start(next().toObject()) - double(now - 2 * 3600 - 600)) <= 10);

  // A few seconds apart is noise: the computer's clock is used.
  correction = 4000;
  info.title = QStringLiteral("A third movie");
  info.itemId = QStringLiteral("third");
  presence.update(info);
  CHECK(std::abs(start(next().toObject()) - double(now - 600)) <= 10);
}
