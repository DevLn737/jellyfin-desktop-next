#include "SessionHarness.h"

#include <doctest/doctest.h>

using namespace jfd::core;
using namespace jfd::testing;
using namespace std::chrono_literals;

TEST_CASE("Local playback loads, starts at the requested position and plays") {
  SessionHarness h;
  h.post(intent::Open{h.media({}, 30'000)});
  CHECK(h.snapshot().phase == PlaybackPhase::Loading);
  const auto load = h.backend.last<command::Load>();
  REQUIRE(load);
  CHECK_FALSE(load->request.startPaused);

  h.post(backend::SourceOpened{load->epoch, 0.0, 600.0});
  const auto start = h.backend.last<command::Start>();
  REQUIRE(start);
  CHECK(start->position->value == doctest::Approx(30.0));
  CHECK(h.snapshot().phase == PlaybackPhase::Loading);

  h.post(backend::PlaybackRestarted{load->epoch, h.sample(30.0, false)});
  CHECK(h.snapshot().phase == PlaybackPhase::Playing);
  CHECK(h.snapshot().position.milliseconds() == 30'000);
  CHECK(h.snapshot().duration->milliseconds() == 600'000);
  CHECK_FALSE(h.timers.isArmed(TimerPurpose::ReadyDeadline));
}

TEST_CASE("Events of an earlier file are dropped on entry") {
  SessionHarness h;
  const auto first = h.open(h.media());
  h.post(intent::Open{h.media({}, 5'000)});
  const auto second = h.currentEpoch();
  CHECK(first != second);
  CHECK(h.backend.last<command::Stop>()->epoch == first);

  const auto before = h.session->droppedInputs();
  h.post(backend::PlaybackRestarted{first, h.sample(100.0, false)});
  h.post(backend::Ended{first, backend::EndReason::EndOfFile, {}});
  CHECK(h.session->droppedInputs() == before + 2);
  CHECK(h.snapshot().phase == PlaybackPhase::Loading);
  CHECK(h.snapshot().media == second);
}

TEST_CASE("A preserved stream without a start time fails visibly") {
  SessionHarness h;
  auto request = h.media();
  request.timeline.kind = StreamTimeline::Kind::PreservedMusic;
  h.post(intent::Open{request});
  CHECK(h.backend.last<command::Load>()->request.rebaseStartTime);
  h.post(backend::SourceOpened{h.currentEpoch(), std::nullopt, 100.0});
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);
  CHECK_FALSE(h.snapshot().error.empty());
  CHECK(h.backend.last<command::Stop>());
}

TEST_CASE("Personal rate applies outside a group and returns after leaving") {
  SessionHarness h;
  const auto epoch = h.open(h.media());
  h.post(intent::SetRate{*PlaybackRate::base(1.5)});
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 1500);

  // A file of its own is not the group's: it keeps the personal rate.
  h.join("p1", *PlaybackRate::base(1.25));
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 1500);
  CHECK(h.snapshot().personalRate.perMille() == 1500);

  h.post(group::Left{h.group});
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 1500);
  CHECK(h.backend.last<command::SetRate>()->epoch == epoch);
  CHECK_FALSE(h.snapshot().group);
}

TEST_CASE("A file opened on its own inside a group is controlled locally and ignores the group's Stop") {
  SessionHarness h;
  h.join("p1");
  h.open(h.media(), true);
  h.outbox.sent.clear();
  h.post(intent::Pause{});
  CHECK(h.outbox.all<outgoing::RequestPause>().empty());
  CHECK(h.backend.last<command::SetPaused>());
  h.post(intent::SetRate{*PlaybackRate::base(1.5)});
  CHECK(h.outbox.all<outgoing::RequestPlaybackRate>().empty());
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 1500);
  CHECK(h.snapshot().group->baseRate.perMille() == 1500);

  // The server answers every request with the group's last command.
  h.post(h.command(GroupCommandType::Stop, 0));
  CHECK(h.snapshot().phase != PlaybackPhase::Idle);
  CHECK(h.snapshot().media.isValid());
}

TEST_CASE("Joining asks the app for the group's item and reports Ready only after a real restart") {
  SessionHarness h;
  h.join("p1");
  const auto requested = h.observer.all<notice::GroupItemRequested>();
  REQUIRE(requested.size() == 1);
  CHECK(requested[0].playlistItem == PlaylistItemId("p1"));

  h.post(intent::Open{h.media("p1", 12'000)});
  CHECK(h.backend.last<command::Load>()->request.startPaused);
  h.post(backend::SourceOpened{h.currentEpoch(), 0.0, 600.0});
  CHECK(h.outbox.all<outgoing::Ready>().empty());

  // Paused restart far from the start target: not ready yet.
  h.post(backend::PlaybackRestarted{h.currentEpoch(), h.sample(2.0, true)});
  CHECK(h.outbox.all<outgoing::Ready>().empty());

  h.post(backend::PlaybackRestarted{h.currentEpoch(), h.sample(12.04, true)});
  const auto ready = h.outbox.all<outgoing::Ready>();
  REQUIRE(ready.size() == 1);
  CHECK(ready[0].position.milliseconds() == 12'040);
  CHECK_FALSE(ready[0].isPlaying);
  CHECK(ready[0].playlistItem == PlaylistItemId("p1"));
  CHECK(ready[0].epoch == h.group);
}

TEST_CASE("Group seek reports Ready with the new position, never an earlier restart") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(h.media("p1"), true);
  h.outbox.sent.clear();

  h.post(h.command(GroupCommandType::Seek, 30'000));
  const auto seek = h.backend.last<command::Seek>();
  REQUIRE(seek);
  CHECK(seek->target.value == doctest::Approx(30.0));

  // A restart from before the seek began must not count.
  h.post(backend::PlaybackRestarted{epoch, h.sample(0.0, true)});
  CHECK(h.outbox.all<outgoing::Ready>().empty());

  h.post(backend::SeekStarted{epoch});
  h.post(backend::PlaybackRestarted{epoch, h.sample(30.01, true)});
  const auto ready = h.outbox.all<outgoing::Ready>();
  REQUIRE(ready.size() == 1);
  CHECK(ready[0].position.milliseconds() == 30'010);
}

TEST_CASE("A future unpause waits for its instant; a late one joins the group position") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(h.media("p1"), true);

  h.post(h.command(GroupCommandType::Unpause, 0, 500ms));
  CHECK_FALSE(h.backend.last<command::SetPaused>());
  h.advance(499ms);
  CHECK_FALSE(h.backend.last<command::SetPaused>());
  h.advance(1ms);
  REQUIRE(h.backend.last<command::SetPaused>());
  CHECK_FALSE(h.backend.last<command::SetPaused>()->paused);

  // A second client receiving the same command 2 s late at 1.5x seeks to 3 s.
  SessionHarness late;
  late.join("p1", *PlaybackRate::base(1.5));
  late.open(late.media("p1"), true);
  auto command = late.command(GroupCommandType::Unpause, 0, -2000ms, *PlaybackRate::base(1.5));
  late.post(command);
  REQUIRE(late.backend.last<command::SetPaused>());
  const auto seek = late.backend.last<command::Seek>();
  REQUIRE(seek);
  CHECK(seek->target.value == doctest::Approx(3.0));
  CHECK_FALSE(late.backend.last<command::SetPaused>()->paused);
  (void)epoch;
}

TEST_CASE("Drift is corrected by speed after the cooldown, then the base rate returns") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(h.media("p1"), true);
  h.post(h.command(GroupCommandType::Unpause, 0));
  h.post(backend::Progress{epoch, h.sample(0.0, false)});
  CHECK(h.snapshot().group->driftMilliseconds == 0);

  h.advance(2000ms);
  // 300 ms behind the group.
  h.post(backend::Progress{epoch, h.sample(1.7, false)});
  CHECK(h.snapshot().group->driftMilliseconds == 300);
  CHECK(h.snapshot().group->correction == SyncCorrection::Speed);
  // At most 10 % faster than the group: 300 ms take 3 s at 1.1x.
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 1100);
  CHECK(h.snapshot().effectiveRate.perMille() == 1100);

  h.advance(2900ms);
  CHECK(h.snapshot().group->correction == SyncCorrection::Speed);
  h.advance(100ms);
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 1000);
  CHECK(h.snapshot().group->correction == SyncCorrection::None);
}

TEST_CASE("A base rate change without a command keeps the time before it at the old rate") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(h.media("p1"), true);
  h.post(h.command(GroupCommandType::Unpause, 0));
  h.post(backend::Progress{epoch, h.sample(0.0, false)});
  h.advance(2000ms);
  // 300 ms behind: a speed nudge is running.
  h.post(backend::Progress{epoch, h.sample(1.7, false)});
  REQUIRE(h.snapshot().group->correction == SyncCorrection::Speed);

  h.advance(8000ms);
  // The group goes to 1.5x at 10 s (fork server: only the queue says so).
  group::QueueChanged queue;
  queue.epoch = h.group;
  queue.reason = QueueChangeReason::Unknown;
  queue.lastUpdate = h.serverNow();
  queue.currentPlaylistItem = PlaylistItemId("p1");
  queue.currentItem = ItemId("item");
  queue.isPlaying = true;
  queue.baseRate = *PlaybackRate::base(1.5);
  h.post(queue);
  // The nudge's old absolute rate is gone.
  CHECK(h.snapshot().group->correction == SyncCorrection::None);
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 1500);

  h.advance(2000ms);
  // 10 s at 1x and 2 s at 1.5x: 13 s, not 12 s at 1.5x.
  h.post(backend::Progress{epoch, h.sample(13.0, false)});
  CHECK(h.snapshot().group->driftMilliseconds == 0);
}

TEST_CASE("Sync correction settings change while playing: speed off, a lower seek threshold") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(h.media("p1"), true);
  h.post(h.command(GroupCommandType::Unpause, 0));
  h.post(backend::Progress{epoch, h.sample(0.0, false)});

  // Speed off: 300 ms behind stays under the default 400 ms seek threshold.
  ReconcilerSettings settings;
  settings.useSpeed = false;
  h.post(intent::SetSyncCorrection{settings});
  h.advance(2000ms);
  h.post(backend::Progress{epoch, h.sample(1.7, false)});
  CHECK(h.snapshot().group->driftMilliseconds == 300);
  CHECK(h.snapshot().group->correction == SyncCorrection::None);
  CHECK(h.snapshot().effectiveRate.perMille() == 1000);
  CHECK_FALSE(h.backend.last<command::Seek>());

  // With the threshold at 200 ms the same drift is a seek to the group.
  settings.skipMinimum = MediaDelta::fromMilliseconds(200);
  h.post(intent::SetSyncCorrection{settings});
  h.advance(2000ms);
  h.post(backend::Progress{epoch, h.sample(3.7, false)});
  CHECK(h.snapshot().group->correction == SyncCorrection::Skip);
  REQUIRE(h.backend.last<command::Seek>());
  CHECK(h.backend.last<command::Seek>()->target.value == doctest::Approx(4.0).epsilon(0.01));
}

TEST_CASE("Leaving cancels a pending correction before restoring the personal rate") {
  SessionHarness h;
  const auto epoch = h.open(h.media("p1"));
  h.post(intent::SetRate{*PlaybackRate::base(2.0)});
  h.join("p1");
  h.post(h.command(GroupCommandType::Unpause, 0));
  h.advance(2000ms);
  h.post(backend::Progress{epoch, h.sample(1.7, false)});
  REQUIRE(h.timers.isArmed(TimerPurpose::CorrectionEnd));

  h.post(group::Left{h.group});
  CHECK_FALSE(h.timers.isArmed(TimerPurpose::CorrectionEnd));
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 2000);
  h.advance(5000ms);
  CHECK(h.backend.last<command::SetRate>()->rate.perMille() == 2000);
}

TEST_CASE("Intents inside a group go to the group") {
  SessionHarness h;
  h.join("p1");
  h.open(h.media("p1"), true);
  h.outbox.sent.clear();
  h.post(intent::Play{});
  h.post(intent::Pause{});
  h.post(intent::Seek{SessionHarness::ms(5'000)});
  h.post(intent::SetRate{*PlaybackRate::base(1.25)});
  h.post(intent::SetRate{*PlaybackRate::effective(0.2)});
  CHECK(h.outbox.all<outgoing::RequestUnpause>().size() == 1);
  CHECK(h.outbox.all<outgoing::RequestPause>().size() == 1);
  CHECK(h.outbox.all<outgoing::RequestSeek>()[0].position.milliseconds() == 5'000);
  const auto rates = h.outbox.all<outgoing::RequestPlaybackRate>();
  REQUIRE(rates.size() == 1);
  CHECK(rates[0].rate.perMille() == 1250);

  h.post(group::RateChangeRejected{h.group, 409, 1});
  const auto rejected = h.observer.all<notice::GroupRateRejected>();
  REQUIRE(rejected.size() == 1);
  CHECK(rejected[0].httpStatus == 409);
}

TEST_CASE("Buffering while the group plays is reported, and Ready on recovery") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(h.media("p1"), true);
  h.post(h.command(GroupCommandType::Unpause, 0));
  h.outbox.sent.clear();
  h.advance(1000ms);
  h.post(backend::Progress{epoch, h.sample(1.0, false, true)});
  REQUIRE(h.outbox.all<outgoing::Buffering>().size() == 1);
  CHECK(h.outbox.all<outgoing::Buffering>()[0].isPlaying);
  h.post(backend::Progress{epoch, h.sample(1.0, false, false)});
  CHECK(h.outbox.all<outgoing::Ready>().size() == 1);
}

TEST_CASE("Old play queue updates and messages of an earlier group are ignored") {
  SessionHarness h;
  h.join("p1", *PlaybackRate::base(1.5));
  group::QueueChanged old;
  old.epoch = h.group;
  old.reason = QueueChangeReason::SetCurrentItem;
  old.lastUpdate = h.serverNow() - 1s;
  old.currentPlaylistItem = PlaylistItemId("p0");
  old.baseRate = PlaybackRate::normal();
  h.post(old);
  CHECK(h.snapshot().group->baseRate.perMille() == 1500);
  CHECK(h.snapshot().group->playlistItem == PlaylistItemId("p1"));

  const auto previous = h.group;
  h.join("p1");
  const auto dropped = h.session->droppedInputs();
  h.post(group::Left{previous});
  CHECK(h.session->droppedInputs() == dropped + 1);
  CHECK(h.snapshot().group);
}

TEST_CASE("A seek before the start of an offset transcode asks for a new stream") {
  SessionHarness h;
  auto request = h.media({}, 600'000);
  request.timeline.offset = SessionHarness::ms(600'000);
  h.open(request);
  h.post(intent::Seek{SessionHarness::ms(10'000)});
  const auto reopen = h.observer.all<notice::StreamReopenNeeded>();
  REQUIRE(reopen.size() == 1);
  CHECK(reopen[0].position.milliseconds() == 10'000);
}

TEST_CASE("Snapshots are published only when they change") {
  SessionHarness h;
  h.open(h.media());
  const auto count = h.observer.snapshots.size();
  h.post(group::ClockSynced{{}, WallTicks(0)});
  CHECK(h.observer.snapshots.size() == count);
  CHECK(h.observer.snapshots.back().revision == h.snapshot().revision);
}

TEST_CASE("External tracks added before the file opens are issued once it opens") {
  SessionHarness h;
  h.post(intent::Open{h.media()});
  const auto epoch = h.currentEpoch();
  const ExternalTrack audio{TrackKind::Audio, "http://server/audio.mka", "Commentary", "en"};
  h.post(intent::AddExternalTrack{epoch, audio});
  CHECK(h.backend.all<command::AddTrack>().empty());
  REQUIRE(h.snapshot().externalTracks.size() == 1);
  CHECK(h.snapshot().externalTracks[0].status == ExternalTrackState::Status::Adding);

  h.post(backend::SourceOpened{epoch, 0.0, 600.0});
  const auto added = h.backend.all<command::AddTrack>();
  REQUIRE(added.size() == 1);
  CHECK(added[0].track == audio);

  h.post(backend::TrackAdded{epoch, added[0].request, 3});
  CHECK(h.snapshot().externalTracks[0].status == ExternalTrackState::Status::Added);
  CHECK(h.snapshot().externalTracks[0].trackId == 3);
}

TEST_CASE("A failed external track is shown and does not touch readiness") {
  SessionHarness h;
  const auto epoch = h.open(h.media());
  h.post(intent::Seek{SessionHarness::ms(20'000)});
  const auto seek = h.backend.last<command::Seek>();
  REQUIRE(seek);
  h.post(intent::AddExternalTrack{epoch, {TrackKind::Subtitle, "http://server/missing.srt", {}, {}}});
  const auto add = h.backend.last<command::AddTrack>();
  REQUIRE(add);

  h.post(backend::RequestFailed{epoch, add->request, "not found"});
  CHECK(h.snapshot().externalTracks[0].status == ExternalTrackState::Status::Failed);
  CHECK(h.snapshot().externalTracks[0].error == "not found");
  // The seek is still pending and completes as usual.
  CHECK(h.timers.isArmed(TimerPurpose::ReadyDeadline));
  h.post(backend::SeekStarted{epoch});
  h.post(backend::PlaybackRestarted{epoch, h.sample(20.0, false)});
  CHECK_FALSE(h.timers.isArmed(TimerPurpose::ReadyDeadline));
}

TEST_CASE("Track intents for a replaced file are dropped") {
  SessionHarness h;
  const auto first = h.open(h.media());
  h.open(h.media());
  const auto dropped = h.session->droppedInputs();
  h.post(intent::SelectTrack{first, TrackKind::Audio, 2});
  h.post(intent::AddExternalTrack{first, {TrackKind::Audio, "http://server/a.mka", {}, {}}});
  CHECK(h.session->droppedInputs() == dropped + 2);
  CHECK(h.backend.all<command::SelectTrack>().empty());
  CHECK(h.backend.all<command::AddTrack>().empty());
  CHECK(h.snapshot().externalTracks.empty());
}

TEST_CASE("Selecting a track in a group stays local") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(h.media("p1"), true);
  h.post(h.command(GroupCommandType::Unpause, 0));
  h.outbox.sent.clear();
  h.post(intent::SelectTrack{epoch, TrackKind::Subtitle, std::nullopt});
  const auto select = h.backend.last<command::SelectTrack>();
  REQUIRE(select);
  CHECK(select->kind == TrackKind::Subtitle);
  CHECK_FALSE(select->trackId);
  CHECK(h.outbox.sent.empty());
}

TEST_CASE("Next and Previous go to the group, or to the app's queue outside one") {
  SessionHarness h;
  h.open(h.media());
  h.post(intent::Next{});
  h.post(intent::Previous{});
  const auto steps = h.observer.all<notice::QueueStepRequested>();
  REQUIRE(steps.size() == 2);
  CHECK(steps[0].forward);
  CHECK_FALSE(steps[1].forward);

  h.join("p7");
  h.post(intent::Next{});
  h.post(intent::Previous{});
  const auto next = h.outbox.all<outgoing::RequestNextItem>();
  REQUIRE(next.size() == 1);
  CHECK(next[0].playlistItem == PlaylistItemId("p7"));
  CHECK(next[0].epoch == h.group);
  CHECK(h.outbox.all<outgoing::RequestPreviousItem>().size() == 1);
  CHECK(h.observer.all<notice::QueueStepRequested>().size() == 2);
}

TEST_CASE("The snapshot carries the title, the group name and its participants") {
  SessionHarness h;
  auto request = h.media("p1");
  request.title = "Episode 3";
  h.group = h.groupEpochs.advance();
  h.post(group::Joined{h.group, GroupId("g"), "Movie night", {"anna", "boris"}});
  CHECK(h.snapshot().group->name == "Movie night");
  CHECK(h.snapshot().group->participants == std::vector<std::string>{"anna", "boris"});
  h.post(group::ParticipantsChanged{h.group, {"anna", "boris", "anna"}});
  CHECK(h.snapshot().group->participants.size() == 3);

  h.post(intent::Open{request});
  CHECK(h.snapshot().title == "Episode 3");
}

TEST_CASE("Buffering that ends during the group's pause seek is followed by Ready") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(h.media("p1"), true);
  h.post(h.command(GroupCommandType::Unpause, 0));
  h.advance(1000ms);
  h.post(backend::Progress{epoch, h.sample(1.0, false, true)});
  REQUIRE(h.outbox.all<outgoing::Buffering>().size() == 1);
  h.outbox.sent.clear();

  // The group pauses everyone; our buffering ends while that seek runs.
  h.post(h.command(GroupCommandType::Pause, 1'000));
  h.post(backend::Progress{epoch, h.sample(1.0, true, false)});
  CHECK(h.outbox.all<outgoing::Ready>().empty());
  h.post(backend::SeekStarted{epoch});
  // While paused mpv may report nothing after the restart: Ready goes now.
  h.post(backend::PlaybackRestarted{epoch, h.sample(1.0, true)});
  const auto ready = h.outbox.all<outgoing::Ready>();
  REQUIRE(ready.size() == 1);
  CHECK_FALSE(ready[0].isPlaying);
  CHECK(ready[0].position.milliseconds() == 1'000);
  h.post(backend::Progress{epoch, h.sample(1.0, true)});
  CHECK(h.outbox.all<outgoing::Ready>().size() == 1);
}

TEST_CASE("A preloaded file takes over when the backend advances, without a stop") {
  SessionHarness h;
  const auto first = h.open(h.media(), false);
  h.post(backend::Progress{first, h.sample(5.0, false)});

  MediaRequest next = h.media();
  next.item = ItemId("next-item");
  next.url = "http://server/next";
  next.title = "Next";
  h.post(intent::PreloadNext{next});
  const auto preload = h.backend.last<command::Preload>();
  REQUIRE(preload);
  CHECK(preload->request.url == "http://server/next");
  CHECK_FALSE(preload->request.startPaused);
  CHECK_FALSE(preload->epoch == first);

  h.post(backend::Advanced{first, preload->epoch});
  CHECK(h.snapshot().media == preload->epoch);
  CHECK(h.snapshot().item == ItemId("next-item"));
  CHECK(h.snapshot().title == "Next");
  CHECK(h.snapshot().phase == PlaybackPhase::Loading);
  CHECK(h.backend.all<command::Stop>().empty());

  // The new file reports as any file does; it is not started by the session.
  h.post(backend::SourceOpened{preload->epoch, 0.0, 200.0});
  h.post(backend::PlaybackRestarted{preload->epoch, h.sample(0.0, false)});
  CHECK(h.snapshot().phase == PlaybackPhase::Playing);
  CHECK(h.snapshot().duration);

  // Whatever the old file still reports is dropped.
  h.post(backend::Progress{first, h.sample(99.0, true)});
  CHECK(h.snapshot().media == preload->epoch);
  CHECK(h.snapshot().phase == PlaybackPhase::Playing);
}

TEST_CASE("A preload is ignored in a group and while nothing plays") {
  SessionHarness idle;
  idle.post(intent::PreloadNext{idle.media()});
  CHECK(idle.backend.all<command::Preload>().empty());

  SessionHarness h;
  h.join("p1");
  h.open(h.media("p1"), true);
  h.post(intent::PreloadNext{h.media()});
  CHECK(h.backend.all<command::Preload>().empty());
}

TEST_CASE("Opening, stopping or ending drops the preload; a stale Advanced changes nothing") {
  SessionHarness h;
  const auto first = h.open(h.media());
  h.post(intent::PreloadNext{h.media()});
  const auto queued = h.backend.last<command::Preload>()->epoch;
  const auto second = h.open(h.media());
  h.post(backend::Advanced{first, queued});
  CHECK(h.snapshot().media == second);

  h.post(intent::PreloadNext{h.media()});
  const auto queuedAgain = h.backend.last<command::Preload>()->epoch;
  h.post(backend::Ended{second, backend::EndReason::EndOfFile, {}});
  CHECK(h.snapshot().phase == PlaybackPhase::Ended);
  h.post(backend::Advanced{second, queuedAgain});
  CHECK(h.snapshot().phase == PlaybackPhase::Ended);

  // The preload that was asked for last is the one followed.
  const auto third = h.open(h.media());
  h.post(intent::PreloadNext{h.media()});
  h.post(intent::PreloadNext{h.media()});
  const auto newest = h.backend.last<command::Preload>()->epoch;
  h.post(backend::Advanced{third, newest});
  CHECK(h.snapshot().media == newest);
}

TEST_CASE("Before the first clock sync, group commands and Ready wait for server time") {
  SessionHarness h({}, false);
  h.join("p1");
  h.open(h.media("p1"), true);
  // The file is ready, but When cannot be stated without an offset.
  CHECK(h.outbox.all<outgoing::Ready>().empty());

  h.post(h.command(GroupCommandType::Unpause, 0, 500ms));
  CHECK_FALSE(h.timers.isArmed(TimerPurpose::GroupCommand));
  CHECK_FALSE(h.backend.last<command::SetPaused>());

  // The server clock is 2 s ahead of ours: the unpause was due 1.5 s ago.
  h.post(group::ClockSynced{ClockOffset{std::chrono::seconds(2)}, WallTicks(0)});
  REQUIRE(h.outbox.all<outgoing::Ready>().size() == 1);
  REQUIRE(h.backend.last<command::SetPaused>());
  CHECK_FALSE(h.backend.last<command::SetPaused>()->paused);
}

TEST_CASE("A command armed before the clock was lost is re-armed by the new offset") {
  SessionHarness h;
  h.join("p1");
  h.open(h.media("p1"), true);
  h.post(h.command(GroupCommandType::Unpause, 0, 10s));
  REQUIRE(h.timers.isArmed(TimerPurpose::GroupCommand));

  // A reconnect (after sleep): the old offset may be off by hours.
  h.post(group::ClockLost{});
  CHECK_FALSE(h.timers.isArmed(TimerPurpose::GroupCommand));
  h.advance(5s);
  CHECK_FALSE(h.backend.last<command::SetPaused>());

  // The new offset puts the command's instant 1 s from now.
  h.post(group::ClockSynced{ClockOffset{std::chrono::seconds(4)}, WallTicks(0)});
  REQUIRE(h.timers.isArmed(TimerPurpose::GroupCommand));
  h.advance(999ms);
  CHECK_FALSE(h.backend.last<command::SetPaused>());
  h.advance(1ms);
  REQUIRE(h.backend.last<command::SetPaused>());
  CHECK_FALSE(h.backend.last<command::SetPaused>()->paused);
}

TEST_CASE("A changed offset re-arms a scheduled command") {
  SessionHarness h;
  h.join("p1");
  h.open(h.media("p1"), true);
  h.post(h.command(GroupCommandType::Unpause, 0, 10s));
  // Server time turns out 9 s further ahead: the command is 1 s away.
  h.post(group::ClockSynced{ClockOffset{std::chrono::seconds(9)}, WallTicks(0)});
  h.advance(1s);
  REQUIRE(h.backend.last<command::SetPaused>());
  CHECK_FALSE(h.backend.last<command::SetPaused>()->paused);
}

TEST_CASE("A failed group request of the current membership is a notice; a stale one is not") {
  SessionHarness h;
  h.join("p1");
  h.post(group::RequestFailed{h.group, group::Request::Ready, 500});
  REQUIRE(h.observer.all<notice::GroupRequestFailed>().size() == 1);
  CHECK(h.observer.all<notice::GroupRequestFailed>()[0].httpStatus == 500);
  h.post(group::RequestFailed{GroupEpoch{}, group::Request::Ready, 500});
  CHECK(h.observer.all<notice::GroupRequestFailed>().size() == 1);
  h.post(group::RequestFailed{GroupEpoch{}, group::Request::Create, 403});
  CHECK(h.observer.all<notice::GroupRequestFailed>().size() == 2);
}

namespace {
  MediaRequest withRunTime(MediaRequest request) {
    request.runTime = SessionHarness::ms(600'000);
    return request;
  }

  // Plays the group's item p1 from 0 s and lets the cooldown pass.
  MediaEpoch playInGroup(SessionHarness& h) {
    h.join("p1");
    const auto epoch = h.open(withRunTime(h.media("p1")), true);
    h.post(h.command(GroupCommandType::Unpause, 0));
    h.post(backend::Progress{epoch, h.sample(0.0, false)});
    return epoch;
  }

  void queueGoesOn(SessionHarness& h, bool hasNext = true) {
    group::QueueChanged queue;
    queue.epoch = h.group;
    queue.reason = QueueChangeReason::Queue;
    queue.lastUpdate = h.serverNow() + 1ms;
    queue.currentPlaylistItem = PlaylistItemId("p1");
    queue.currentItem = ItemId("item");
    queue.hasNextItem = hasNext;
    h.post(queue);
  }
} // namespace

TEST_CASE("A stream error while playing reopens the file once where it was, then fails") {
  SessionHarness h;
  const auto request = withRunTime(h.media());
  const auto epoch = h.open(request);
  h.advance(10s);
  h.post(backend::Progress{epoch, h.sample(10.0, false)});

  h.post(backend::Ended{epoch, backend::EndReason::Error, "network"});
  // Waiting for the reopen, not failed.
  CHECK(h.snapshot().phase == PlaybackPhase::Loading);
  CHECK(h.snapshot().error.empty());
  const auto reopen = h.observer.all<notice::ReopenAfterError>();
  REQUIRE(reopen.size() == 1);
  CHECK(reopen[0].item == ItemId("item"));
  CHECK(reopen[0].mediaSource == MediaSourceId("source"));
  CHECK(reopen[0].position.milliseconds() == 10'000);
  CHECK_FALSE(reopen[0].startPaused);
  CHECK(reopen[0].playlistItem.isEmpty());

  auto again = request;
  again.start = SessionHarness::ms(10'000);
  const auto second = h.open(again);
  CHECK(h.snapshot().phase == PlaybackPhase::Playing);
  CHECK(h.snapshot().media == second);

  // The reopened file fails too: now the viewer is told.
  h.advance(5s);
  h.post(backend::Progress{second, h.sample(15.0, false)});
  h.post(backend::Ended{second, backend::EndReason::Error, "network again"});
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);
  CHECK(h.snapshot().error == "network again");
  CHECK(h.observer.all<notice::ReopenAfterError>().size() == 1);
}

TEST_CASE("A reopened file may be reopened again once it played on for a minute") {
  SessionHarness h;
  auto request = withRunTime(h.media({}, 10'000));
  const auto first = h.open(request);
  h.post(backend::Ended{first, backend::EndReason::Error, {}});
  REQUIRE(h.observer.all<notice::ReopenAfterError>().size() == 1);
  const auto second = h.open(request);
  h.advance(61s);
  h.post(backend::Progress{second, h.sample(71.0, false)});
  h.post(backend::Ended{second, backend::EndReason::Error, {}});
  CHECK(h.snapshot().phase == PlaybackPhase::Loading);
  const auto reopen = h.observer.all<notice::ReopenAfterError>();
  REQUIRE(reopen.size() == 2);
  CHECK(reopen[1].position.milliseconds() == 71'000);
}

TEST_CASE("A reopen that cannot be resolved fails with the stream's error; Stop cancels a reopen") {
  SessionHarness h;
  const auto epoch = h.open(withRunTime(h.media({}, 20'000)));
  h.post(backend::Ended{epoch, backend::EndReason::Error, "network"});
  REQUIRE(h.snapshot().phase == PlaybackPhase::Loading);
  // Another item's failure is not ours.
  h.post(intent::OpenFailed{ItemId("other"), "not found"});
  CHECK(h.snapshot().phase == PlaybackPhase::Loading);
  h.post(intent::OpenFailed{ItemId("item"), "server down"});
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);
  CHECK(h.snapshot().error == "network");

  SessionHarness stop;
  const auto played = stop.open(withRunTime(stop.media({}, 20'000)));
  stop.post(backend::Ended{played, backend::EndReason::Error, "network"});
  stop.post(intent::Stop{});
  CHECK(stop.snapshot().phase == PlaybackPhase::Idle);
  stop.post(intent::OpenFailed{ItemId("item"), "server down"});
  CHECK(stop.snapshot().phase == PlaybackPhase::Idle);
}

TEST_CASE("Music, live streams and files that never started are not reopened") {
  SessionHarness h;
  auto music = withRunTime(h.media());
  music.audioOnly = true;
  auto epoch = h.open(music);
  h.post(backend::Ended{epoch, backend::EndReason::Error, {}});
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);

  epoch = h.open(h.media());
  h.post(backend::Ended{epoch, backend::EndReason::Error, {}});
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);

  h.post(intent::Open{withRunTime(h.media())});
  h.post(backend::Ended{h.currentEpoch(), backend::EndReason::Error, {}});
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);
  CHECK(h.observer.all<notice::ReopenAfterError>().empty());
  CHECK(h.observer.all<notice::GroupItemFailed>().empty());
}

TEST_CASE("In a group a stream error tells the group we buffer, reopens paused and reports Ready") {
  SessionHarness h;
  const auto epoch = playInGroup(h);
  h.advance(5s);
  h.post(backend::Progress{epoch, h.sample(5.0, false)});
  h.outbox.sent.clear();

  h.post(backend::Ended{epoch, backend::EndReason::Error, "network"});
  const auto buffering = h.outbox.all<outgoing::Buffering>();
  REQUIRE(buffering.size() == 1);
  CHECK(buffering[0].position.milliseconds() == 5'000);
  CHECK(buffering[0].playlistItem == PlaylistItemId("p1"));
  const auto reopen = h.observer.all<notice::ReopenAfterError>();
  REQUIRE(reopen.size() == 1);
  CHECK(reopen[0].startPaused);
  CHECK(reopen[0].playlistItem == PlaylistItemId("p1"));
  CHECK(h.snapshot().group);
  CHECK(h.snapshot().phase == PlaybackPhase::Loading);

  // The group pauses everyone meanwhile; the command waits for the file.
  h.post(h.command(GroupCommandType::Pause, 5'000));
  auto again = withRunTime(h.media("p1", 5'000));
  again.startPaused = true;
  h.post(intent::Open{again});
  CHECK(h.backend.last<command::Load>()->request.startPaused);
  h.post(backend::SourceOpened{h.currentEpoch(), 0.0, 600.0});
  h.post(backend::PlaybackRestarted{h.currentEpoch(), h.sample(5.0, true)});
  const auto ready = h.outbox.all<outgoing::Ready>();
  REQUIRE(ready.size() == 1);
  CHECK(ready[0].position.milliseconds() == 5'000);
  CHECK(h.observer.all<notice::GroupItemFailed>().empty());

  // Failing again: the group must not wait for us any longer.
  h.post(backend::Ended{h.currentEpoch(), backend::EndReason::Error, "network"});
  CHECK(h.observer.all<notice::GroupItemFailed>().size() == 1);
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);
}

TEST_CASE("The group's item that fails to load or never becomes ready asks the app to leave") {
  SessionHarness h;
  h.join("p1");
  h.post(intent::Open{withRunTime(h.media("p1"))});
  h.post(backend::SourceOpened{h.currentEpoch(), 0.0, 600.0});
  h.post(backend::Ended{h.currentEpoch(), backend::EndReason::Error, "codec"});
  CHECK(h.observer.all<notice::GroupItemFailed>().size() == 1);
  CHECK(h.observer.all<notice::ReopenAfterError>().empty());
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);

  // An HLS playlist that never yields a segment.
  SessionHarness stuck;
  stuck.join("p1");
  stuck.post(intent::Open{withRunTime(stuck.media("p1"))});
  stuck.advance(29s);
  CHECK(stuck.observer.all<notice::GroupItemFailed>().empty());
  stuck.advance(1s);
  CHECK(stuck.observer.all<notice::ReadyTimedOut>().size() == 1);
  CHECK(stuck.observer.all<notice::GroupItemFailed>().size() == 1);
  CHECK(stuck.snapshot().phase == PlaybackPhase::Failed);
  CHECK(stuck.backend.last<command::Stop>());

  // A file of one's own in the group only times out.
  SessionHarness own;
  own.join("p1");
  own.post(intent::Open{withRunTime(own.media())});
  own.advance(30s);
  CHECK(own.observer.all<notice::ReadyTimedOut>().size() == 1);
  CHECK(own.observer.all<notice::GroupItemFailed>().empty());
}

TEST_CASE("A group seek that never becomes ready is tried once more, then the group is left") {
  SessionHarness h;
  h.join("p1");
  h.open(withRunTime(h.media("p1")), true);
  h.post(h.command(GroupCommandType::Seek, 30'000));
  REQUIRE(h.backend.all<command::Seek>().size() == 1);
  h.advance(30s);
  CHECK(h.backend.all<command::Seek>().size() == 2);
  CHECK(h.observer.all<notice::GroupItemFailed>().empty());
  h.advance(30s);
  CHECK(h.observer.all<notice::GroupItemFailed>().size() == 1);
  CHECK(h.snapshot().phase == PlaybackPhase::Failed);
}

TEST_CASE("A correction seek whose restart never comes stops blocking after 5 s and reports Ready") {
  SessionHarness h;
  const auto epoch = playInGroup(h);
  h.advance(1000ms);
  h.post(backend::Progress{epoch, h.sample(1.0, false, true)});
  REQUIRE(h.outbox.all<outgoing::Buffering>().size() == 1);
  h.outbox.sent.clear();

  h.post(h.command(GroupCommandType::Pause, 1'000));
  h.post(backend::Progress{epoch, h.sample(1.0, true, false)});
  CHECK(h.outbox.all<outgoing::Ready>().empty());
  CHECK(h.timers.isArmed(TimerPurpose::ReadyDeadline));
  // mpv merged the seek: no SEEK, no restart.
  h.advance(5s);
  const auto ready = h.outbox.all<outgoing::Ready>();
  REQUIRE(ready.size() == 1);
  CHECK_FALSE(ready[0].isPlaying);
  CHECK(h.snapshot().phase == PlaybackPhase::Paused);
  CHECK(h.observer.all<notice::ReadyTimedOut>().empty());
}

TEST_CASE("Buffering that comes with a correction seek's restart is reported") {
  SessionHarness h;
  const auto epoch = playInGroup(h);
  h.advance(3000ms);
  // 2 s behind: more than 10 % can make up in 5 s, so a skip.
  h.post(backend::Progress{epoch, h.sample(1.0, false)});
  CHECK(h.snapshot().group->correction == SyncCorrection::Skip);
  const auto seek = h.backend.last<command::Seek>();
  REQUIRE(seek);
  CHECK(seek->target.value == doctest::Approx(3.0));
  h.outbox.sent.clear();
  h.post(backend::SeekStarted{epoch});
  h.post(backend::PlaybackRestarted{epoch, h.sample(3.0, false, true)});
  const auto buffering = h.outbox.all<outgoing::Buffering>();
  REQUIRE(buffering.size() == 1);
  CHECK(buffering[0].isPlaying);

  h.post(backend::Progress{epoch, h.sample(3.0, false, false)});
  CHECK(h.outbox.all<outgoing::Ready>().size() == 1);
}

TEST_CASE("A late join aims ahead by the time seeks take") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(withRunTime(h.media("p1")), true);
  h.outbox.sent.clear();
  // A paused group seek that takes 800 ms to become ready.
  h.post(h.command(GroupCommandType::Seek, 10'000));
  h.advance(800ms);
  h.post(backend::SeekStarted{epoch});
  h.post(backend::PlaybackRestarted{epoch, h.sample(10.0, true)});
  REQUIRE(h.outbox.all<outgoing::Ready>().size() == 1);

  // The group started 2 s ago at 10 s: it is at 12 s now and at 12.8 s once
  // our seek is done.
  h.post(h.command(GroupCommandType::Unpause, 10'000, -2000ms));
  const auto seek = h.backend.last<command::Seek>();
  REQUIRE(seek);
  CHECK(seek->target.value == doctest::Approx(12.8));
}

TEST_CASE("At the end of the group's item the group is asked for the next one, once") {
  SessionHarness h;
  auto epoch = playInGroup(h);
  queueGoesOn(h);
  h.outbox.sent.clear();
  h.post(backend::Ended{epoch, backend::EndReason::EndOfFile, {}});
  CHECK(h.snapshot().phase == PlaybackPhase::Ended);
  auto next = h.outbox.all<outgoing::RequestNextItem>();
  REQUIRE(next.size() == 1);
  CHECK(next[0].playlistItem == PlaylistItemId("p1"));
  CHECK(next[0].epoch == h.group);

  // The same occurrence ending again (opened anew) does not ask twice.
  epoch = h.open(withRunTime(h.media("p1")), true);
  h.post(backend::Ended{epoch, backend::EndReason::EndOfFile, {}});
  CHECK(h.outbox.all<outgoing::RequestNextItem>().size() == 1);

  // The last item of the queue, auto-next off, or a file of one's own: nothing.
  SessionHarness last;
  epoch = playInGroup(last);
  queueGoesOn(last, false);
  last.post(backend::Ended{epoch, backend::EndReason::EndOfFile, {}});
  CHECK(last.outbox.all<outgoing::RequestNextItem>().empty());

  SessionHarness off;
  off.post(intent::SetAutoNext{false});
  epoch = playInGroup(off);
  queueGoesOn(off);
  off.post(backend::Ended{epoch, backend::EndReason::EndOfFile, {}});
  CHECK(off.outbox.all<outgoing::RequestNextItem>().empty());

  SessionHarness own;
  own.join("p1");
  queueGoesOn(own);
  epoch = own.open(withRunTime(own.media()));
  own.post(backend::Ended{epoch, backend::EndReason::EndOfFile, {}});
  CHECK(own.outbox.all<outgoing::RequestNextItem>().empty());
}

TEST_CASE("Group controls while the connection is lost are not sent and say why") {
  SessionHarness h;
  playInGroup(h);
  h.post(group::ConnectionLost{h.group});
  h.outbox.sent.clear();
  h.post(intent::Pause{});
  h.post(intent::Play{});
  h.post(intent::Seek{SessionHarness::ms(60'000)});
  h.post(intent::Next{});
  CHECK(h.outbox.sent.empty());
  CHECK(h.observer.all<notice::GroupOffline>().size() == 4);
  CHECK(h.snapshot().group);
  CHECK_FALSE(h.snapshot().group->connected);

  // Back in the group (the group client rejoined): requests go out again.
  h.join("p1");
  h.post(intent::Pause{});
  CHECK(h.outbox.all<outgoing::RequestPause>().size() == 1);
  CHECK(h.observer.all<notice::GroupOffline>().size() == 4);
}

TEST_CASE("A Pause that arrives while a group seek runs still ends with the seek's Ready") {
  SessionHarness h;
  h.join("p1");
  const auto epoch = h.open(withRunTime(h.media("p1")), true);
  h.outbox.sent.clear();
  h.post(h.command(GroupCommandType::Seek, 30'000));
  // Someone joins: the server pauses everyone, also those still seeking.
  h.post(h.command(GroupCommandType::Pause, 30'000));
  CHECK(h.backend.all<command::Seek>().size() == 2);
  h.post(backend::SeekStarted{epoch});
  h.post(backend::PlaybackRestarted{epoch, h.sample(30.0, true)});
  const auto ready = h.outbox.all<outgoing::Ready>();
  REQUIRE(ready.size() == 1);
  CHECK(ready[0].position.milliseconds() == 30'000);
}

TEST_CASE("The paused seek of a group Pause while the group waits ends with Ready") {
  // Our Buffering and Ready can reach the server in either order: if the
  // Ready came first, the server still waits for one after its Pause.
  for (const auto state : {GroupState::Waiting, GroupState::Paused}) {
    SessionHarness h;
    const auto epoch = playInGroup(h);
    h.advance(1000ms);
    h.post(group::StateChanged{h.group, state});
    h.outbox.sent.clear();
    h.post(h.command(GroupCommandType::Pause, 1'000));
    h.post(backend::SeekStarted{epoch});
    h.post(backend::PlaybackRestarted{epoch, h.sample(1.0, true)});
    CHECK(h.outbox.all<outgoing::Ready>().size() == (state == GroupState::Waiting ? 1u : 0u));
  }
}

TEST_CASE("Stop in a room leaves the playback, not the room, and the room does not wait for us") {
  SessionHarness h;
  const auto epoch = playInGroup(h);
  h.post(group::StateChanged{h.group, GroupState::Playing});
  h.observer.notices.clear();
  h.advance(5s);
  h.post(backend::Progress{epoch, h.sample(5.0, false)});
  h.outbox.sent.clear();

  h.post(intent::Stop{});
  // Only this player stops: no Stop for the room.
  CHECK(h.outbox.all<outgoing::RequestStop>().empty());
  const auto ignore = h.outbox.all<outgoing::IgnoreWait>();
  REQUIRE(ignore.size() == 1);
  CHECK(ignore[0].ignore);
  CHECK(h.backend.last<command::Stop>());
  CHECK(h.snapshot().phase == PlaybackPhase::Idle);
  REQUIRE(h.snapshot().group);
  CHECK_FALSE(h.snapshot().group->watching);
  CHECK(h.snapshot().group->playlistItem == PlaylistItemId("p1"));

  // The room goes on: its commands are kept, nothing opens or reports.
  h.outbox.sent.clear();
  h.post(h.command(GroupCommandType::Seek, 20'000));
  h.post(h.command(GroupCommandType::Unpause, 20'000, 100ms));
  CHECK(h.outbox.sent.empty());
  CHECK(h.observer.all<notice::GroupItemRequested>().empty());
  CHECK(h.backend.last<command::Load>()->epoch == epoch);

  // The same item again (a queue edit, or the queue sent on a rejoin): still away.
  queueGoesOn(h);
  CHECK(h.observer.all<notice::GroupItemRequested>().empty());
  CHECK_FALSE(h.snapshot().group->watching);
}

TEST_CASE("Returning opens the room's item where the room is now and follows it without pausing anyone") {
  SessionHarness h;
  const auto first = playInGroup(h);
  h.post(group::StateChanged{h.group, GroupState::Playing});
  h.observer.notices.clear();
  h.post(intent::Stop{});
  // While we are away the room jumps to 20 s and plays on.
  h.post(h.command(GroupCommandType::Unpause, 20'000));
  h.advance(10s);
  h.outbox.sent.clear();

  h.post(intent::ReturnToGroup{});
  const auto requested = h.observer.all<notice::GroupItemRequested>();
  REQUIRE(requested.size() == 1);
  CHECK(requested[0].playlistItem == PlaylistItemId("p1"));
  CHECK(requested[0].item == ItemId("item"));
  CHECK(requested[0].position.milliseconds() == 30'000);
  CHECK(h.snapshot().group->watching);

  // The app opens it there (paused, as any group item); once ready we
  // report where we are and play from where the room got to.
  auto request = withRunTime(h.media("p1", 30'000));
  request.startPaused = true;
  h.post(intent::Open{request});
  const auto epoch = h.currentEpoch();
  CHECK(epoch != first);
  h.post(backend::SourceOpened{epoch, 0.0, 600.0});
  h.advance(2s);
  h.post(backend::PlaybackRestarted{epoch, h.sample(30.0, true)});
  // No Buffering (that would pause the room), one Ready.
  CHECK(h.outbox.all<outgoing::Buffering>().empty());
  CHECK(h.outbox.all<outgoing::Ready>().size() == 1);
  CHECK(h.outbox.all<outgoing::RequestPause>().empty());
  CHECK(h.outbox.all<outgoing::RequestUnpause>().empty());
  // Two seconds went by while it loaded: it seeks ahead and plays.
  const auto seek = h.backend.last<command::Seek>();
  REQUIRE(seek);
  CHECK(seek->target.value >= 32.0);
  const auto paused = h.backend.last<command::SetPaused>();
  REQUIRE(paused);
  CHECK_FALSE(paused->paused);
  // The room still does not wait for us until its next item.
  CHECK(h.outbox.all<outgoing::IgnoreWait>().empty());
}

TEST_CASE("A new item in the room brings back a member who left the playback, and the room waits for them again") {
  SessionHarness h;
  playInGroup(h);
  h.post(intent::Stop{});
  h.outbox.sent.clear();
  h.observer.notices.clear();

  group::QueueChanged queue;
  queue.epoch = h.group;
  queue.reason = QueueChangeReason::NewPlaylist;
  queue.lastUpdate = h.serverNow() + 1ms;
  queue.currentPlaylistItem = PlaylistItemId("p2");
  queue.currentItem = ItemId("other");
  h.post(queue);
  const auto ignore = h.outbox.all<outgoing::IgnoreWait>();
  REQUIRE(ignore.size() == 1);
  CHECK_FALSE(ignore[0].ignore);
  const auto requested = h.observer.all<notice::GroupItemRequested>();
  REQUIRE(requested.size() == 1);
  CHECK(requested[0].playlistItem == PlaylistItemId("p2"));
  CHECK(h.snapshot().group->watching);
}

TEST_CASE("Away from the playback, a rejoin after a lost connection stays away and tells the server again") {
  SessionHarness h;
  playInGroup(h);
  h.post(intent::Stop{});
  h.post(group::ConnectionLost{h.group});
  h.outbox.sent.clear();

  // The server makes a new member of us and sends its queue again.
  h.join("p1");
  const auto ignore = h.outbox.all<outgoing::IgnoreWait>();
  REQUIRE(ignore.size() == 1);
  CHECK(ignore[0].ignore);
  CHECK(ignore[0].epoch == h.group);
  CHECK(h.observer.all<notice::GroupItemRequested>().size() == 1); // the first join's
  CHECK_FALSE(h.snapshot().group->watching);

  // Nothing to return to once the room stopped.
  h.post(group::StateChanged{h.group, GroupState::Idle});
  h.post(intent::ReturnToGroup{});
  CHECK(h.observer.all<notice::GroupItemRequested>().size() == 1);
}

TEST_CASE("Stop outside a room's item stops locally; Return does nothing while watching") {
  SessionHarness h;
  h.join("p1");
  h.open(h.media(), false);
  h.outbox.sent.clear();
  h.post(intent::ReturnToGroup{});
  CHECK(h.observer.all<notice::GroupItemRequested>().size() == 1); // the join's
  h.post(intent::Stop{});
  CHECK(h.outbox.sent.empty());
  CHECK(h.snapshot().group->watching);
  CHECK(h.snapshot().phase == PlaybackPhase::Idle);
}
