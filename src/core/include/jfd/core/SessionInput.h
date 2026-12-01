#pragma once

#include <jfd/core/Epoch.h>
#include <jfd/core/Ids.h>
#include <jfd/core/MediaBackend.h>
#include <jfd/core/Reconciler.h>
#include <jfd/core/SyncPlay.h>
#include <jfd/core/Time.h>
#include <jfd/core/Timers.h>

#include <optional>
#include <string>
#include <variant>

// Everything the playback session reacts to arrives as one SessionInput on one
// queue: user intents, backend events, SyncPlay group messages and timers.
namespace jfd::core {

  // How backend positions of one file relate to Jellyfin's media timeline.
  struct StreamTimeline {
    enum class Kind {
      // Backend time is rebased to start at zero; media = backend + offset.
      // The offset is TranscodingOffsetTicks for non-HLS transcodes without
      // copied timestamps and zero for everything else not preserved.
      Relative,
      // Original decoder timestamps kept (video in copy-timestamp transcodes):
      // media = backend, duration = source start + stream duration.
      PreservedVideo,
      // Original timestamps, but the backend clock is rebased to zero (music):
      // media = backend + source start.
      PreservedMusic,
    };

    Kind kind = Kind::Relative;
    MediaTicks offset;
  };

  // One file to play, already resolved through PlaybackInfo by the app.
  struct MediaRequest {
    ItemId item;
    MediaSourceId mediaSource;
    // The SyncPlay queue occurrence; empty outside a group.
    PlaylistItemId playlistItem;
    std::string url;
    // Shown by the UI and the media integrations (SMTC, MPRIS, Discord).
    std::string title;
    StreamTimeline timeline;
    MediaTicks start;
    std::optional<MediaTicks> runTime;
    bool startPaused = false;
    // Music: its player keeps its own queue and reopens nothing by itself,
    // so a stream error ends the track (no notice::ReopenAfterError).
    bool audioOnly = false;
  };

  namespace intent {
    struct Open {
      MediaRequest media;
    };
    struct Play {};
    struct Pause {};
    struct Seek {
      MediaTicks position;
    };
    // In a group this asks the group; outside it sets the personal rate.
    struct SetRate {
      PlaybackRate rate = PlaybackRate::normal();
    };
    // Outside a group: stops the file. In a group: leaves the room's
    // playback without leaving the room. Only this player stops; the group
    // goes on without waiting for us (outgoing::IgnoreWait) until we come
    // back (ReturnToGroup) or the room starts another item.
    struct Stop {};
    // Back to the room's playback after Stop: opens the room's current item
    // where the room is now and follows it, without pausing the others.
    struct ReturnToGroup {};

    // Media-session commands (SMTC, MPRIS, Discord) that Play, Pause and
    // Seek do not cover. In a group they ask the group; outside one the
    // session passes them to the app's queue as notice::QueueStepRequested.
    struct Next {};
    struct Previous {};

    // Track intents name the file they are meant for, so one posted for a
    // file that has since been replaced is dropped like a stale backend event.
    // Track ids are the backend's (mpv aid/sid); none disables the type.
    struct SelectTrack {
      MediaEpoch epoch;
      TrackKind kind = TrackKind::Audio;
      std::optional<int> trackId;
    };
    // Adds and selects an external audio or subtitle file. Progress is shown
    // in SessionSnapshot::externalTracks.
    struct AddExternalTrack {
      MediaEpoch epoch;
      ExternalTrack track;
    };
    // The file that follows the current one, opened ahead so that the
    // transition has no gap (MediaBackend::preload). It replaces an earlier
    // one; ignored in a group, where the server's queue picks the next item,
    // and while nothing is playing. Open, Stop and the end of the current
    // file by any other way than reaching its end drop it.
    struct PreloadNext {
      MediaRequest media;
    };
    // The user's SyncPlay correction settings; apply from the next decision.
    struct SetSyncCorrection {
      ReconcilerSettings reconciler;
    };
    // The user's "play the next one" setting. In a group it decides whether
    // the end of the group's item asks the group for the next one.
    struct SetAutoNext {
      bool enabled = true;
    };
    // An item the app was asked to open (notice::GroupItemRequested or
    // notice::ReopenAfterError) could not be resolved: no Open follows.
    struct OpenFailed {
      ItemId item;
      std::string error;
    };
  } // namespace intent

  namespace backend {

    // State read from the backend at one instant. Position is empty when the
    // backend could not provide one; the session never invents a zero.
    struct Sample {
      std::optional<BackendSeconds> position;
      bool paused = false;
      bool seeking = false;
      bool buffering = false;
      LocalInstant sampledAt;
    };

    // The file is open and held before playback (see MediaBackend::load).
    struct SourceOpened {
      MediaEpoch epoch;
      // demuxer-start-time; empty or non-finite fails a preserved timeline.
      std::optional<double> demuxerStart;
      std::optional<double> duration;
    };

    // MPV_EVENT_SEEK.
    struct SeekStarted {
      MediaEpoch epoch;
    };

    // MPV_EVENT_PLAYBACK_RESTART, with a fresh sample read after the event
    // queue was drained.
    struct PlaybackRestarted {
      MediaEpoch epoch;
      Sample sample;
    };

    // Periodic position and any pause, seeking or buffering change.
    struct Progress {
      MediaEpoch epoch;
      Sample sample;
    };

    enum class EndReason { EndOfFile, Stopped, Error };

    struct Ended {
      MediaEpoch epoch;
      EndReason reason = EndReason::EndOfFile;
      std::string error;
    };

    struct RequestFailed {
      MediaEpoch epoch;
      RequestId request;
      std::string error;
    };

    // The current file reached its end and the backend went on to the one
    // queued by preload() without unloading: the session's media is now `to`.
    struct Advanced {
      MediaEpoch from;
      MediaEpoch to;
    };

    struct TrackAdded {
      MediaEpoch epoch;
      RequestId request;
      int trackId = 0;
    };

  } // namespace backend

  struct TimerFired {
    TimerId id;
  };

  using SessionInput =
      std::variant<intent::Open, intent::Play, intent::Pause, intent::Seek, intent::SetRate,
                   intent::Stop, backend::SourceOpened, backend::SeekStarted,
                   backend::PlaybackRestarted, backend::Progress, backend::Ended,
                   backend::RequestFailed, backend::TrackAdded, group::Joined, group::Left,
                   group::ConnectionLost, group::StateChanged, group::Command,
                   group::QueueChanged, group::RateChangeRejected, group::ClockSynced,
                   TimerFired, intent::Next, intent::Previous, intent::SelectTrack,
                   intent::AddExternalTrack, group::ParticipantsChanged,
                   intent::SetSyncCorrection, intent::PreloadNext, backend::Advanced,
                   group::ClockLost, group::RequestFailed, intent::SetAutoNext,
                   intent::OpenFailed, intent::ReturnToGroup>;

} // namespace jfd::core
