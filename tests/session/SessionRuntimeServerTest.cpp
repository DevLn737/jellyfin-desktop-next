#include "../support/DoctestQt.h"
#include "../support/FakeServer.h"
#include "../support/VirtualBackend.h"

#include <jfd/api/DeviceProfile.h>
#include <jfd/api/JellyfinClient.h>
#include <jfd/api/SessionSocket.h>
#include <jfd/api/SyncPlayApi.h>
#include <jfd/session/GroupModel.h>
#include <jfd/session/RoomsModel.h>
#include <jfd/session/SessionRuntime.h>

#ifdef JFD_SESSION_TEST_MPV
#include "MpvMediaBackend.h"
#include "MpvPlayer.h"
#endif

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTest>

#include <memory>
#include <optional>

// The session runtime on a live server (scripts/test-server): our client
// creates a group, plays the group's item and follows another member. Built
// with a virtual backend, and with headless mpv when the app is built
// (JFD_SESSION_TEST_MPV), which then plays the server's real stream.

using namespace jfd;
using namespace jfd::api;
using jfd::session::SessionRuntime;
using jfd::test::waitFor;

namespace {
  QString env(const char* name) { return qEnvironmentVariable(name); }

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

  std::unique_ptr<JellyfinClient> signedIn(const QString& deviceId) {
    auto client = std::make_unique<JellyfinClient>(
        ClientIdentity{QStringLiteral("Jellyfin Desktop Next Tests"), QStringLiteral("0.0.1"),
                       QStringLiteral("CI ") + deviceId, deviceId});
    const auto url = JellyfinClient::normalizeServerUrl(env("JFD_TEST_SERVER_URL"));
    REQUIRE_MESSAGE(url.has_value(), "Set JFD_TEST_SERVER_URL (scripts/test-server/stock-server.sh up)");
    client->setServerUrl(*url);
    auto auth = run<AuthenticationResult>([&](auto done) {
      client->signIn(env("JFD_TEST_USER"), env("JFD_TEST_PASSWORD"), nullptr, done);
    });
    REQUIRE(auth.ok());
    return client;
  }

  Item findItem(JellyfinClient& client, const QString& type) {
    ItemQuery query;
    query.includeItemTypes = {type};
    auto page = run<ItemPage>([&](auto done) { client.items(query, nullptr, done); });
    REQUIRE(page.ok());
    REQUIRE_FALSE(page->items.isEmpty());
    return page->items.front();
  }

  SessionCapabilities capabilities() {
    SessionCapabilities c;
    c.supportsSyncPlayPlaybackRate = true;
    c.deviceProfile = buildDeviceProfile({});
    return c;
  }

  // A signed-in client with its session socket ready.
  struct Connection {
    std::unique_ptr<JellyfinClient> client;
    std::unique_ptr<SessionSocket> socket;
    std::unique_ptr<SyncPlayApi> syncPlay;

    explicit Connection(const QString& deviceId) : client(signedIn(deviceId)) {
      REQUIRE(run<Empty>([&](auto done) { client->reportCapabilities(capabilities(), nullptr, done); }).ok());
      socket = std::make_unique<SessionSocket>(*client);
      syncPlay = std::make_unique<SyncPlayApi>(*client);
      QSignalSpy ready(socket.get(), &SessionSocket::ready);
      socket->start();
      REQUIRE(waitFor([&] { return ready.count() == 1; }, 20000));
    }
  };

#ifdef JFD_SESSION_TEST_MPV
  struct Backend {
    media::MpvPlayer player{[] {
      media::MpvPlayer::Options options;
      options.audioOutput = QStringLiteral("null");
      options.extra = {{"vo", "null"}, {"hr-seek", "yes"}};
      return options;
    }()};
    SessionRuntime::BackendFactory factory() {
      return [this](const core::Clock& clock, SessionRuntime::Post post) {
        return std::make_unique<media::MpvMediaBackend>(player, clock, std::move(post));
      };
    }
  };
#else
  struct Backend {
    SessionRuntime::BackendFactory factory() {
      return [](const core::Clock& clock, SessionRuntime::Post post) {
        return std::make_unique<testing::VirtualBackend>(clock, std::move(post));
      };
    }
  };
#endif

  // The virtual and mpv builds may run at the same time: separate sessions.
  QString device(const char* name) {
#ifdef JFD_SESSION_TEST_MPV
    return QStringLiteral("jfd-runtime-mpv-") + QLatin1String(name);
#else
    return QStringLiteral("jfd-runtime-") + QLatin1String(name);
#endif
  }

  bool contains(const std::vector<std::string>& names, const QString& name) {
    return std::find(names.begin(), names.end(), name.toStdString()) != names.end();
  }
} // namespace

TEST_CASE("Our client creates a group, plays its item and follows another member") {
  Connection host(device("host"));
  Connection guest(device("guest"));
  const Item movie = findItem(*host.client, QStringLiteral("Movie"));
  const Item episode = findItem(*host.client, QStringLiteral("Episode"));

  Backend backend;
  SessionRuntime::Settings settings;
  settings.deviceProfile = buildDeviceProfile({});
  SessionRuntime runtime(*host.client, *host.socket, backend.factory(), settings);
  core::SessionSnapshot latest;
  auto subscription = runtime.hub().subscribe([&](const core::SessionSnapshot& s) { latest = s; });
  const auto& user = env("JFD_TEST_USER");

  runtime.createGroup(device("group"));
  REQUIRE(waitFor([&] { return latest.group.has_value(); }, 20000));
  CHECK(latest.group->name == device("group").toStdString());
  CHECK(contains(latest.group->participants, user));
  const QString groupId = QString::fromStdString(latest.group->group.value());

  // The group's item reaches the launcher, which opens the server's stream.
  REQUIRE(run<Empty>([&](auto done) { host.syncPlay->setNewQueue({movie.id, episode.id}, 0, 0, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return latest.item.value() == movie.id.toStdString() &&
                               latest.phase == core::PlaybackPhase::Paused; }, 30000));
  CHECK(latest.title == movie.name.toStdString());

  // Play through the session: the group unpauses everyone, us included.
  runtime.post(core::intent::Play{});
  REQUIRE(waitFor([&] { return latest.phase == core::PlaybackPhase::Playing &&
                               latest.group->state == core::GroupState::Playing; }, 20000));
  REQUIRE(waitFor([&] { return latest.position.milliseconds() > 2'000 && latest.group->driftMilliseconds; }, 20000));
  MESSAGE("drift while playing: " << *latest.group->driftMilliseconds << " ms");
  CHECK(std::abs(*latest.group->driftMilliseconds) < 400);

  // Another member joins (without holding the group back) and leaves.
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->joinGroup(groupId, nullptr, done); }).ok());
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->setIgnoreWait(true, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return latest.group && latest.group->participants.size() == 2; }, 20000));

  // A seek by the other member moves us too.
  const std::int64_t target = 15'000;
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->seek(target * 10'000, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return latest.phase == core::PlaybackPhase::Playing &&
                               latest.position.milliseconds() >= target &&
                               latest.position.milliseconds() < target + 5'000; }, 20000));

  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->leaveGroup(nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return latest.group && latest.group->participants.size() == 1; }, 20000));

  // Alone in the group, Pause pauses the video and the group, and Play goes on.
  runtime.post(core::intent::Pause{});
  REQUIRE(waitFor([&] { return latest.phase == core::PlaybackPhase::Paused &&
                               latest.group->state == core::GroupState::Paused; }, 20000));
  // The group's Pause names its position and lands on a timer after the
  // group state changes: we seek there (up to a frame or two from where we
  // paused). Measure from the position once that seek is done.
  auto pausedAt = latest.position.milliseconds();
  REQUIRE(waitFor([&] {
    const auto before = latest.position.milliseconds();
    QTest::qWait(400);
    const bool still = latest.position.milliseconds() == before;
    pausedAt = latest.position.milliseconds();
    return still;
  }, 10000));
  QTest::qWait(1500);
  CHECK(std::abs(latest.position.milliseconds() - pausedAt) < 100);
  runtime.post(core::intent::Play{});
  REQUIRE(waitFor([&] { return latest.phase == core::PlaybackPhase::Playing; }, 20000));

  // Next from the media keys moves the group to the episode.
  runtime.post(core::intent::Next{});
  REQUIRE(waitFor([&] { return latest.item.value() == episode.id.toStdString() && latest.phase != core::PlaybackPhase::Loading; }, 30000));
  CHECK(latest.title == (episode.seriesName + QStringLiteral(" – ") + episode.name).toStdString());

  bool left = false;
  runtime.leaveBeforeExit([&] { left = true; });
  REQUIRE(waitFor([&] { return left; }, 5000));
  REQUIRE(waitFor([&] { return !latest.group.has_value(); }, 10000));
}

TEST_CASE("Playing alone resolves the item and reports Next to the app's queue") {
  Connection host(device("solo"));
  const Item movie = findItem(*host.client, QStringLiteral("Movie"));
  Backend backend;
  SessionRuntime::Settings settings;
  settings.deviceProfile = buildDeviceProfile({});
  SessionRuntime runtime(*host.client, *host.socket, backend.factory(), settings);
  QSignalSpy steps(&runtime, &SessionRuntime::queueStepRequested);

  runtime.play(movie.id, 5'000 * 10'000);
  REQUIRE(waitFor([&] { return runtime.snapshot().phase == core::PlaybackPhase::Playing &&
                               runtime.snapshot().position.milliseconds() >= 5'000; }, 30000));
  CHECK_FALSE(runtime.snapshot().group);
  runtime.post(core::intent::Next{});
  REQUIRE(waitFor([&] { return steps.count() == 1; }, 5000));
  CHECK(steps.front().front().toBool());
}

TEST_CASE("After the computer sleeps our client reconnects and rejoins its group") {
  Connection host(device("sleep-host"));
  Connection guest(device("sleep-guest"));
  const Item movie = findItem(*host.client, QStringLiteral("Movie"));
  Backend backend;
  SessionRuntime::Settings settings;
  settings.deviceProfile = buildDeviceProfile({});
  SessionRuntime runtime(*host.client, *host.socket, backend.factory(), settings);
  core::SessionSnapshot latest;
  auto subscription = runtime.hub().subscribe([&](const core::SessionSnapshot& s) { latest = s; });
  QSignalSpy ready(host.socket.get(), &SessionSocket::ready);

  runtime.createGroup(device("sleep-group"));
  REQUIRE(waitFor([&] { return latest.group.has_value(); }, 20000));
  const QString groupId = QString::fromStdString(latest.group->group.value());
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->joinGroup(groupId, nullptr, done); }).ok());
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->setIgnoreWait(true, nullptr, done); }).ok());
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->setNewQueue({movie.id}, 0, 0, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return latest.phase == core::PlaybackPhase::Paused; }, 30000));
  runtime.post(core::intent::Play{});
  REQUIRE(waitFor([&] { return latest.phase == core::PlaybackPhase::Playing &&
                               latest.position.milliseconds() > 2'000; }, 20000));

  // The group moves on while we sleep; on waking we reconnect and follow.
  // (The test clip is 30 s long; the server keeps seeks inside it.)
  runtime.resumeAfterSleep();
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->seek(20'000 * 10'000, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return ready.count() == 1; }, 20000));
  CHECK(ready.front().front().toULongLong() > 1);
  const bool followed = waitFor([&] { return latest.group && latest.phase == core::PlaybackPhase::Playing &&
                                             latest.position.milliseconds() >= 20'000; }, 30000);
  INFO("phase " << static_cast<int>(latest.phase) << ", position " << latest.position.milliseconds()
                << " ms, in group " << latest.group.has_value() << ", participants "
                << (latest.group ? latest.group->participants.size() : 0));
  REQUIRE(followed);

  bool left = false;
  runtime.leaveBeforeExit([&] { left = true; });
  REQUIRE(waitFor([&] { return left; }, 5000));
}

TEST_CASE("Reopening the stream mid-play keeps us in step with the playing group") {
  // The player reopens a transcode with other tracks from the current
  // position; the group plays on meanwhile and we must land back in sync.
  Connection host(device("reopen-host"));
  Connection guest(device("reopen-guest"));
  const Item movie = findItem(*host.client, QStringLiteral("Movie"));
  Backend backend;
  SessionRuntime::Settings settings;
  settings.deviceProfile = buildDeviceProfile({});
  SessionRuntime runtime(*host.client, *host.socket, backend.factory(), settings);
  core::SessionSnapshot latest;
  auto subscription = runtime.hub().subscribe([&](const core::SessionSnapshot& s) { latest = s; });

  runtime.createGroup(device("reopen-group"));
  REQUIRE(waitFor([&] { return latest.group.has_value(); }, 20000));
  const QString groupId = QString::fromStdString(latest.group->group.value());
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->joinGroup(groupId, nullptr, done); }).ok());
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->setIgnoreWait(true, nullptr, done); }).ok());
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->setNewQueue({movie.id}, 0, 0, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return latest.phase == core::PlaybackPhase::Paused; }, 30000));
  runtime.post(core::intent::Play{});
  REQUIRE(waitFor([&] { return latest.phase == core::PlaybackPhase::Playing &&
                               latest.position.milliseconds() > 3'000; }, 20000));

  // As PlayerModel::reopen does it.
  session::PlaybackLauncher::Request request;
  request.itemId = QString::fromStdString(latest.item.value());
  request.mediaSourceId = QString::fromStdString(latest.mediaSource.value());
  request.playlistItem = latest.group->playlistItem;
  request.startTicks = latest.position.ticks();
  request.startPaused = false;
  const auto media = latest.media;
  QElapsedTimer clock;
  clock.start();
  runtime.launcher().open(request);
  REQUIRE(waitFor([&] { return latest.media != media; }, 20000));

  // Back to playing with the group, close to where it is now.
  const bool synced = waitFor([&] {
    return latest.phase == core::PlaybackPhase::Playing && latest.group &&
           latest.group->state == core::GroupState::Playing && latest.group->driftMilliseconds &&
           std::abs(*latest.group->driftMilliseconds) < 400;
  }, 20000);
  INFO("phase " << static_cast<int>(latest.phase) << ", position " << latest.position.milliseconds()
                << " ms, group state "
                << (latest.group ? static_cast<int>(latest.group->state) : -1) << ", drift "
                << (latest.group && latest.group->driftMilliseconds ? *latest.group->driftMilliseconds : 99999));
  REQUIRE(synced);
  MESSAGE("back in sync " << clock.elapsed() << " ms after the reopen, drift "
                          << *latest.group->driftMilliseconds << " ms, position "
                          << latest.position.milliseconds() << " ms");
  // Stays in sync a few seconds later.
  QElapsedTimer settle;
  settle.start();
  waitFor([&] { return settle.elapsed() > 3000; }, 5000);
  REQUIRE(latest.group->driftMilliseconds);
  CHECK(std::abs(*latest.group->driftMilliseconds) < 400);
  CHECK(latest.phase == core::PlaybackPhase::Playing);

  bool left = false;
  runtime.leaveBeforeExit([&] { left = true; });
  REQUIRE(waitFor([&] { return left; }, 5000));
}

TEST_CASE("A member leaves the room's playback and comes back without pausing the others") {
  // Back from the player in a room stops that player only: the member stays
  // in the room, the others play on (also through a seek, which the server
  // would otherwise wait on everyone's Ready for), and Return opens the
  // room's item where the room is now without pausing anyone.
  Connection hostConnection(device("away-host"));
  Connection memberConnection(device("away-member"));
  const Item movie = findItem(*hostConnection.client, QStringLiteral("Movie"));
  Backend hostBackend;
  Backend memberBackend;
  SessionRuntime::Settings settings;
  settings.deviceProfile = buildDeviceProfile({});
  SessionRuntime host(*hostConnection.client, *hostConnection.socket, hostBackend.factory(), settings);
  SessionRuntime member(*memberConnection.client, *memberConnection.socket, memberBackend.factory(), settings);
  core::SessionSnapshot hostLatest;
  core::SessionSnapshot memberLatest;
  bool watchHost = false;
  int hostHeld = 0;
  auto hostSubscription = host.hub().subscribe([&](const core::SessionSnapshot& s) {
    hostLatest = s;
    if (watchHost && (s.phase != core::PlaybackPhase::Playing ||
                      (s.group && s.group->state != core::GroupState::Playing)))
      ++hostHeld;
  });
  auto memberSubscription = member.hub().subscribe([&](const core::SessionSnapshot& s) { memberLatest = s; });

  host.createGroup(device("away-group"));
  REQUIRE(waitFor([&] { return hostLatest.group.has_value(); }, 20000));
  const QString groupId = QString::fromStdString(hostLatest.group->group.value());
  member.joinGroup(groupId);
  REQUIRE(waitFor([&] { return memberLatest.group.has_value() && hostLatest.group->participants.size() == 2; }, 20000));

  REQUIRE(run<Empty>([&](auto done) { hostConnection.syncPlay->setNewQueue({movie.id}, 0, 0, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return hostLatest.phase == core::PlaybackPhase::Paused &&
                               memberLatest.phase == core::PlaybackPhase::Paused; }, 30000));
  host.post(core::intent::Play{});
  REQUIRE(waitFor([&] { return hostLatest.phase == core::PlaybackPhase::Playing &&
                               memberLatest.phase == core::PlaybackPhase::Playing &&
                               hostLatest.position.milliseconds() > 1'000; }, 30000));

  // The member goes back to the library.
  member.post(core::intent::Stop{});
  REQUIRE(waitFor([&] { return memberLatest.phase == core::PlaybackPhase::Idle; }, 10000));
  REQUIRE(memberLatest.group.has_value());
  CHECK_FALSE(memberLatest.group->watching);
  QTest::qWait(1500);
  CHECK(hostLatest.phase == core::PlaybackPhase::Playing);
  CHECK(hostLatest.group->state == core::GroupState::Playing);
  CHECK(hostLatest.group->participants.size() == 2);

  // A seek waits for everyone's Ready, but not for the member who left.
  host.post(core::intent::Seek{*core::MediaTicks::fromMilliseconds(10'000)});
  REQUIRE(waitFor([&] { return hostLatest.phase == core::PlaybackPhase::Playing &&
                               hostLatest.group->state == core::GroupState::Playing &&
                               hostLatest.position.milliseconds() >= 10'000; }, 15000));
  CHECK(memberLatest.phase == core::PlaybackPhase::Idle);
  QTest::qWait(1000);

  // Back to the playback: where the room is, the room not paused for it.
  watchHost = true;
  const auto hostAt = hostLatest.position.milliseconds();
  member.post(core::intent::ReturnToGroup{});
  const bool back = waitFor([&] { return memberLatest.phase == core::PlaybackPhase::Playing &&
                                         memberLatest.group && memberLatest.group->watching &&
                                         memberLatest.position.milliseconds() > hostAt; }, 20000);
  INFO("member phase " << static_cast<int>(memberLatest.phase) << " at " << memberLatest.position.milliseconds()
                       << " ms, host at " << hostLatest.position.milliseconds() << " ms");
  REQUIRE(back);
  QTest::qWait(1500);
  watchHost = false;
  MESSAGE("member " << memberLatest.position.milliseconds() << " ms, host " << hostLatest.position.milliseconds()
                    << " ms after returning");
  CHECK(hostHeld == 0);
  CHECK(std::abs(memberLatest.position.milliseconds() - hostLatest.position.milliseconds()) < 1'000);

  bool left = false;
  member.leaveBeforeExit([&] {
    host.leaveBeforeExit([&] { left = true; });
  });
  REQUIRE(waitFor([&] { return left; }, 10000));
}

#ifndef JFD_SESSION_TEST_MPV
namespace {
  bool forkServer() { return env("JFD_TEST_SERVER_FORK") == QLatin1String("1"); }

  bool noticed(const QSignalSpy& spy, const QString& part) {
    for (const auto& arguments : spy)
      if (arguments.front().toString().contains(part)) return true;
    return false;
  }
} // namespace

TEST_CASE("The player's track choice reaches every open, direct and transcoded") {
  Connection host(device("tracks"));
  const Item movie = findItem(*host.client, QStringLiteral("Movie"));
  for (const bool transcode : {false, true}) {
    CAPTURE(transcode);
    Backend backend;
    SessionRuntime::Settings settings;
    DeviceProfileOptions options;
    options.alwaysForceTranscode = transcode;
    settings.deviceProfile = buildDeviceProfile(options);
    SessionRuntime runtime(*host.client, *host.socket, backend.factory(), settings);

    // Choose the audio track the server would not: the last one.
    int chooserCalls = 0;
    std::optional<int> wanted;
    runtime.setTrackChooser([&](const Item&, const MediaSource& source, session::PlaybackLauncher::Request& request) {
      ++chooserCalls;
      for (const auto& stream : source.mediaStreams)
        if (stream.type == QLatin1String("Audio")) wanted = stream.index;
      request.audioStreamIndex = wanted;
    });
    std::optional<session::PlaybackLauncher::Request> resolved;
    std::optional<PlaybackStream> stream;
    QObject::connect(&runtime.launcher(), &session::PlaybackLauncher::resolved, &runtime,
                     [&](const auto& request, const Item&, const MediaSource&, const PlaybackStream& s) {
                       resolved = request;
                       stream = s;
                     });

    runtime.play(movie.id, 0);
    REQUIRE(waitFor([&] { return resolved.has_value(); }, 30000));
    REQUIRE(wanted.has_value());
    CHECK(chooserCalls == 1);
    CHECK(resolved->audioStreamIndex == wanted);
    CHECK((stream->method == PlayMethod::Transcode) == transcode);
    // A transcode is asked for again with the chosen track.
    if (transcode)
      CHECK(stream->url.query().contains(QStringLiteral("AudioStreamIndex=%1").arg(*wanted)));

    // A request that names its tracks (a reopen) keeps them.
    session::PlaybackLauncher::Request reopen = *resolved;
    reopen.audioStreamIndex = 1;
    resolved.reset();
    runtime.launcher().open(reopen);
    REQUIRE(waitFor([&] { return resolved.has_value(); }, 30000));
    CHECK(resolved->audioStreamIndex == 1);
  }
}

TEST_CASE("A device profile set while running applies to the next open") {
  Connection host(device("profile"));
  const Item movie = findItem(*host.client, QStringLiteral("Movie"));
  Backend backend;
  SessionRuntime::Settings settings;
  settings.deviceProfile = buildDeviceProfile({});
  SessionRuntime runtime(*host.client, *host.socket, backend.factory(), settings);
  std::optional<PlaybackStream> stream;
  QObject::connect(&runtime.launcher(), &session::PlaybackLauncher::resolved, &runtime,
                   [&](const auto&, const Item&, const MediaSource&, const PlaybackStream& s) { stream = s; });

  runtime.play(movie.id, 0);
  REQUIRE(waitFor([&] { return stream.has_value(); }, 30000));
  CHECK(stream->method != PlayMethod::Transcode);

  // "Always transcode" switched on: the next open is a transcode.
  DeviceProfileOptions options;
  options.alwaysForceTranscode = true;
  runtime.setDeviceProfile(buildDeviceProfile(options));
  CHECK(runtime.launcher().deviceProfile() == buildDeviceProfile(options));
  stream.reset();
  runtime.play(movie.id, 0);
  REQUIRE(waitFor([&] { return stream.has_value(); }, 30000));
  CHECK(stream->method == PlayMethod::Transcode);

  // And back off.
  runtime.setDeviceProfile(buildDeviceProfile({}));
  stream.reset();
  runtime.play(movie.id, 0);
  REQUIRE(waitFor([&] { return stream.has_value(); }, 30000));
  CHECK(stream->method != PlayMethod::Transcode);
}

TEST_CASE("The group model creates, lists, joins, changes speed and leaves groups") {
  Connection host(device("model-host"));
  Connection guest(device("model-guest"));
  const Item movie = findItem(*host.client, QStringLiteral("Movie"));
  Backend backend;
  SessionRuntime::Settings settings;
  settings.deviceProfile = buildDeviceProfile({});
  SessionRuntime runtime(*host.client, *host.socket, backend.factory(), settings);
  session::GroupModel model(runtime, *host.client, *host.socket);
  QSignalSpy notices(&model, &session::GroupModel::notice);
  const QString user = env("JFD_TEST_USER");

  // The playback-rate extension is found on the fork and not on stock 12.2.
  if (forkServer())
    REQUIRE(waitFor([&] { return model.rateSupported(); }, 10000));
  else
    CHECK_FALSE(waitFor([&] { return model.rateSupported(); }, 2000));

  // Create a group; it shows in the server's list.
  model.createGroup(device("model-group"));
  REQUIRE(waitFor([&] { return model.inGroup() && !model.busy(); }, 20000));
  CHECK(model.groupName() == device("model-group"));
  CHECK(model.participants().contains(user));
  session::RoomsModel rooms(model, *host.client);
  rooms.refresh();
  REQUIRE(waitFor([&] { return rooms.loaded() && !rooms.loading(); }, 10000));
  CHECK(rooms.indexOf(model.groupId()) >= 0);

  // Another member joins: the model says so and shows the queue they start.
  const QString groupId = model.groupId();
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->joinGroup(groupId, nullptr, done); }).ok());
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->setIgnoreWait(true, nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return model.participants().size() == 2; }, 20000));
  CHECK(noticed(notices, QStringLiteral("joined the group")));
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->setNewQueue({movie.id}, 0, 0, nullptr, done); }).ok());
  REQUIRE(waitFor([&] {
    return model.queue().size() == 1 &&
           model.queue().front().toMap().value(QStringLiteral("name")).toString() == movie.name;
  }, 20000));
  CHECK(model.queue().front().toMap().value(QStringLiteral("current")).toBool());

  // Speed: changed for everyone on the fork, refused up front on stock.
  model.setRate(1.5);
  if (forkServer()) {
    REQUIRE(waitFor([&] { return model.rate() == doctest::Approx(1.5); }, 20000));
    CHECK(noticed(notices, QStringLiteral("Group speed")));
  } else {
    CHECK(noticed(notices, QStringLiteral("cannot change the group's speed")));
    CHECK(model.rate() == doctest::Approx(1.0));
  }

  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->leaveGroup(nullptr, done); }).ok());
  REQUIRE(waitFor([&] { return model.participants().size() == 1; }, 20000));
  CHECK(noticed(notices, QStringLiteral("left the group")));
  model.leaveGroup();
  REQUIRE(waitFor([&] { return !model.inGroup() && !model.busy(); }, 20000));
  CHECK(model.queue().isEmpty());

  // Joining a group someone else made, and one that does not exist.
  auto made = run<SyncPlayGroup>([&](auto done) {
    guest.syncPlay->createGroup(device("model-guest-group"), nullptr, done);
  });
  REQUIRE(made.ok());
  model.joinGroup(made->groupId);
  REQUIRE(waitFor([&] { return model.inGroup() && !model.busy(); }, 20000));
  CHECK(model.groupId() == made->groupId);
  model.leaveGroup();
  REQUIRE(waitFor([&] { return !model.inGroup(); }, 20000));
  REQUIRE(run<Empty>([&](auto done) { guest.syncPlay->leaveGroup(nullptr, done); }).ok());

  model.joinGroup(QStringLiteral("00000000000000000000000000000000"));
  REQUIRE(waitFor([&] { return !model.busy(); }, 20000));
  CHECK_FALSE(model.inGroup());
  CHECK_FALSE(model.errorText().isEmpty());
}
// Package 3.9, test 4: rooms on a server without the rooms extension (stock
// 12.2 and the SyncPlay fork alike). One session makes a room; another sees
// it in its live list within 6 s (a 5 s poll), with the member on its card,
// joins and leaves; a room that is gone says so in words.
TEST_CASE("Rooms: a new room shows in another session's list within 6 s; its card, join and leave") {
  Connection host(device("rooms-host"));
  Connection guest(device("rooms-guest"));
  Backend hostBackend;
  Backend guestBackend;
  SessionRuntime::Settings settings;
  settings.deviceProfile = buildDeviceProfile({});
  SessionRuntime hostRuntime(*host.client, *host.socket, hostBackend.factory(), settings);
  SessionRuntime guestRuntime(*guest.client, *guest.socket, guestBackend.factory(), settings);
  session::GroupModel hostGroup(hostRuntime, *host.client, *host.socket);
  session::GroupModel guestGroup(guestRuntime, *guest.client, *guest.socket);
  session::RoomsModel hostRooms(hostGroup, *host.client);
  session::RoomsModel guestRooms(guestGroup, *guest.client);
  const QString user = env("JFD_TEST_USER");

  // The test user is an administrator: full access.
  REQUIRE(waitFor([&] { return guestGroup.access() == QStringLiteral("CreateAndJoinGroups"); }, 10000));
  CHECK(guestRooms.canCreate());

  // The guest's tab is open and polls at the app's interval.
  CHECK(guestRooms.pollInterval() == session::RoomsModel::DefaultPollInterval);
  guestRooms.setActive(true);
  REQUIRE(waitFor([&] { return guestRooms.loaded(); }, 10000));
  const int before = guestRooms.count();

  hostRooms.create(device("rooms-room"));
  REQUIRE(waitFor([&] { return hostGroup.inGroup() && !hostGroup.busy(); }, 20000));
  const QString roomId = hostGroup.groupId();
  QElapsedTimer seen;
  seen.start();
  REQUIRE(waitFor([&] { return guestRooms.indexOf(roomId) >= 0; }, 10000));
  MESSAGE("the guest saw the new room after " << seen.elapsed() << " ms");
  CHECK(seen.elapsed() <= 6000);
  CHECK(guestRooms.count() == before + 1);

  // Its card: the name, the member, the state.
  guestRooms.select(roomId);
  const QVariantMap card = guestRooms.selected();
  CHECK(card.value(QStringLiteral("name")).toString() == device("rooms-room"));
  CHECK(card.value(QStringLiteral("participants")).toStringList().contains(user));
  CHECK(card.value(QStringLiteral("participantCount")).toInt() == 1);
  CHECK(card.value(QStringLiteral("state")).toString() == QStringLiteral("idle"));

  // Join from the card; the host sees the second member.
  guestRooms.join(roomId);
  REQUIRE(waitFor([&] { return guestGroup.inGroup() && !guestGroup.busy(); }, 20000));
  CHECK(guestGroup.groupId() == roomId);
  CHECK(guestGroup.errorText().isEmpty());
  REQUIRE(waitFor([&] { return hostGroup.participants().size() == 2; }, 20000));
  // (The server's list names each user once, and both sessions here are
  // the same test user: the card's count stays at one.)

  // Leave: the room stays, with the host in it.
  guestGroup.leaveGroup();
  REQUIRE(waitFor([&] { return !guestGroup.inGroup() && !guestGroup.busy(); }, 20000));
  REQUIRE(waitFor([&] { return hostGroup.participants().size() == 1; }, 20000));
  CHECK(guestRooms.indexOf(roomId) >= 0);

  // The last member leaves: the room is gone from the list and the card.
  hostGroup.leaveGroup();
  REQUIRE(waitFor([&] { return !hostGroup.inGroup(); }, 20000));
  REQUIRE(waitFor([&] { return guestRooms.selectedGone(); }, 10000));
  CHECK(guestRooms.indexOf(roomId) < 0);

  // Joining it now: the refusal in words, not a spinner.
  guestRooms.join(roomId);
  REQUIRE(waitFor([&] { return !guestGroup.busy(); }, 20000));
  CHECK_FALSE(guestGroup.inGroup());
  CHECK(guestGroup.errorText() == session::GroupModel::refusalText(QStringLiteral("GroupDoesNotExist")));

  // Hidden: no more polls.
  guestRooms.setActive(false);
  QTest::qWait(200);
  CHECK_FALSE(guestRooms.loading());
}
#endif
