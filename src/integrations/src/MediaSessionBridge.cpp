#include <jfd/integrations/MediaSessionBridge.h>

#include <jfd/integrations/DiscordPresence.h>
#include <jfd/platform/SleepInhibitor.h>

#include <QCoreApplication>
#include <QLoggingCategory>

#include <algorithm>
#include <cstdlib>

namespace jfd::integrations {

  namespace {
    Q_LOGGING_CATEGORY(lcMediaControls, "jfd.integrations.media")

    const char* commandName(platform::MediaCommand command) {
      using platform::MediaCommand;
      switch (command) {
      case MediaCommand::Play: return "Play";
      case MediaCommand::Pause: return "Pause";
      case MediaCommand::PlayPause: return "PlayPause";
      case MediaCommand::Stop: return "Stop";
      case MediaCommand::Next: return "Next";
      case MediaCommand::Previous: return "Previous";
      }
      return "?";
    }
    using core::PlaybackPhase;
    using platform::MediaCommand;
    using Status = platform::MediaControlsState::Status;

    bool active(PlaybackPhase phase) {
      return phase != PlaybackPhase::Idle && phase != PlaybackPhase::Ended &&
             phase != PlaybackPhase::Failed;
    }

    // "Series · S1 E2" or "Series · S1 E2–3".
    QString episodeLine(const NowPlayingDetails& details) {
      QString line = details.seriesName;
      if (details.season && details.episode) {
        QString number = QStringLiteral("S%1 E%2").arg(*details.season).arg(*details.episode);
        if (details.episodeEnd && *details.episodeEnd > *details.episode)
          number += QStringLiteral("–%1").arg(*details.episodeEnd);
        line = line.isEmpty() ? number : line + QStringLiteral(" · ") + number;
      }
      return line;
    }
  } // namespace

  platform::MediaControlsState mediaControlsState(const core::SessionSnapshot& snapshot,
                                                  const NowPlayingDetails* details) {
    if (details && details->item != snapshot.item) details = nullptr;
    platform::MediaControlsState state;
    if (!active(snapshot.phase) || snapshot.title.empty()) return state;

    const bool playing =
        snapshot.phase == PlaybackPhase::Playing || snapshot.phase == PlaybackPhase::Buffering;
    state.status = playing ? Status::Playing : Status::Paused;
    state.title = QString::fromStdString(snapshot.title);
    state.positionMs = snapshot.position.milliseconds();
    state.durationMs = snapshot.duration ? snapshot.duration->milliseconds() : 0;
    state.rate = snapshot.effectiveRate.value();
    state.canSeek = state.durationMs > 0;
    const bool inGroup = snapshot.group.has_value();
    state.canGoNext = inGroup || (details && details->hasNext);
    state.canGoPrevious = inGroup || (details && details->hasPrevious);
    if (details) {
      state.artUrl = details->artUrl;
      if (details->kind == PresenceInfo::Kind::Episode)
        state.subtitle = episodeLine(*details);
      else if (details->kind == PresenceInfo::Kind::Music || details->kind == PresenceInfo::Kind::Audiobook) {
        state.kind = platform::MediaControlsState::Kind::Music;
        state.subtitle = details->artist;
        state.artist = details->artist;
        state.album = details->album;
      }
      else if (details->kind == PresenceInfo::Kind::LiveTv)
        state.subtitle = details->program;
      else if (details->year > 0)
        state.subtitle = QString::number(details->year);
    }
    return state;
  }

  std::optional<PresenceInfo> presenceInfo(const core::SessionSnapshot& snapshot,
                                           const NowPlayingDetails* details) {
    if (details && details->item != snapshot.item) details = nullptr;
    if (!active(snapshot.phase) || snapshot.title.empty()) return std::nullopt;
    PresenceInfo info;
    info.title = QString::fromStdString(snapshot.title);
    info.itemId = QString::fromStdString(snapshot.item.value());
    info.detailsKnown = details != nullptr;
    info.rate = snapshot.effectiveRate.value();
    info.positionMs = snapshot.position.milliseconds();
    info.durationMs = snapshot.duration ? snapshot.duration->milliseconds() : 0;
    info.playing = snapshot.phase == PlaybackPhase::Playing;
    info.buffering =
        snapshot.phase == PlaybackPhase::Buffering || snapshot.phase == PlaybackPhase::Loading;
    if (snapshot.group) {
      info.groupSize = static_cast<int>(snapshot.group->participants.size());
      info.groupId = QString::fromStdString(snapshot.group->group.value());
    }
    if (details) {
      info.kind = details->kind;
      info.seriesName = details->seriesName;
      info.episodeName = details->name;
      info.artist = details->artist;
      info.album = details->album;
      info.season = details->season;
      info.episode = details->episode;
      info.episodeEnd = details->episodeEnd;
      info.year = details->year;
      info.genres = details->genres;
      info.rating = details->rating;
      info.program = details->program;
      info.poster = details->publicPoster;
      info.externalPoster = details->externalPoster;
      info.links = details->links;
      info.segments = details->segments;
      info.chapters = details->chapters;
      info.seasonEpisodeCount = details->seasonEpisodeCount;
      info.libraryIds = details->libraryIds;
      info.librariesKnown = details->librariesKnown;
    }
    return info;
  }

  bool keepsDisplayAwake(const core::SessionSnapshot& snapshot) {
    return snapshot.phase == PlaybackPhase::Playing || snapshot.phase == PlaybackPhase::Buffering;
  }

  std::optional<core::SessionInput> commandInput(MediaCommand command, PlaybackPhase phase) {
    switch (command) {
    case MediaCommand::Play: return core::intent::Play{};
    case MediaCommand::Pause: return core::intent::Pause{};
    case MediaCommand::PlayPause:
      if (!active(phase)) return std::nullopt;
      if (phase == PlaybackPhase::Paused) return core::intent::Play{};
      return core::intent::Pause{};
    case MediaCommand::Stop: return core::intent::Stop{};
    case MediaCommand::Next: return core::intent::Next{};
    case MediaCommand::Previous: return core::intent::Previous{};
    }
    return std::nullopt;
  }

  MediaSessionBridge::MediaSessionBridge(Post post, QObject* parent)
      : QObject(parent), m_post(std::move(post)) {}

  void MediaSessionBridge::addControls(platform::MediaControls* controls) {
    if (!controls) return;
    m_controls.emplace_back(controls);
    connect(controls, &platform::MediaControls::commandRequested, this, [this](MediaCommand command) {
      // The system's media keys and panels: named in the log, so a pause
      // nobody remembers can be traced.
      qCInfo(lcMediaControls) << "From the system's media controls:" << commandName(command);
      this->command(command);
    });
    connect(controls, &platform::MediaControls::seekRequested, this, &MediaSessionBridge::seek);
    const auto state = mediaControlsState(m_snapshot, currentDetails());
    controls->setState(state);
    m_lastControls = state;
  }

  void MediaSessionBridge::setPresence(DiscordPresence* presence) {
    m_presence = presence;
    publishPresence();
  }

  void MediaSessionBridge::publishPresence() {
    // At the end of a file the next one in the queue may follow at once.
    if (m_presence)
      m_presence->update(presenceInfo(m_snapshot, currentDetails()), m_snapshot.phase == PlaybackPhase::Ended);
  }

  void MediaSessionBridge::setSleepInhibitor(platform::SleepInhibitor* inhibitor) {
    m_inhibitor = inhibitor;
    m_lastAwake.reset();
    publish();
  }

  void MediaSessionBridge::setDetails(NowPlayingDetails details) {
    m_details = std::move(details);
    publish();
    publishPresence();
  }

  void MediaSessionBridge::update(const core::SessionSnapshot& snapshot) {
    m_snapshot = snapshot;
    publish();
    publishPresence();
  }

  const NowPlayingDetails* MediaSessionBridge::currentDetails() const {
    if (m_details && m_details->item == m_snapshot.item) return &*m_details;
    return nullptr;
  }

  bool MediaSessionBridge::controlsChanged(const platform::MediaControlsState& state) const {
    if (!m_lastControls) return true;
    platform::MediaControlsState last = *m_lastControls;
    // The position moves with every snapshot (about four a second); the
    // systems' panels move it on by themselves while playing. It is sent
    // again on a jump (a seek) and every few seconds, not on every step.
    const qint64 elapsed = m_lastControlsAt.isValid() ? m_lastControlsAt.elapsed() : 0;
    const qint64 expected =
        last.status == platform::MediaControlsState::Status::Playing
            ? last.positionMs + static_cast<qint64>(static_cast<double>(elapsed) * last.rate)
            : last.positionMs;
    const bool jumped = std::abs(state.positionMs - expected) > PositionJumpMs;
    const bool stale = state.positionMs != last.positionMs && elapsed >= PositionRefreshMs;
    last.positionMs = state.positionMs;
    return last != state || jumped || stale;
  }

  void MediaSessionBridge::publish() {
    const auto state = mediaControlsState(m_snapshot, currentDetails());
    if (controlsChanged(state)) {
      m_lastControls = state;
      m_lastControlsAt.start();
      for (const auto& controls : m_controls)
        if (controls) controls->setState(state);
    }
    const bool awake = keepsDisplayAwake(m_snapshot);
    // Music keeps the system from sleeping but lets the screen go dark.
    const auto* details = currentDetails();
    const bool music = details && (details->kind == PresenceInfo::Kind::Music ||
                                   details->kind == PresenceInfo::Kind::Audiobook);
    if (m_inhibitor && (awake != m_lastAwake || music != m_lastMusic)) {
      m_lastAwake = awake;
      m_lastMusic = music;
      m_inhibitor->setInhibited(awake,
                                music ? QCoreApplication::translate("MediaSessionBridge", "Playing music")
                                      : QCoreApplication::translate("MediaSessionBridge", "Playing video"),
                                music ? platform::SleepInhibitor::Level::System : platform::SleepInhibitor::Level::Display);
    }
  }

  void MediaSessionBridge::command(MediaCommand command) {
    if (auto input = commandInput(command, m_snapshot.phase)) m_post(std::move(*input));
  }

  void MediaSessionBridge::requestCommand(MediaCommand command) { this->command(command); }

  void MediaSessionBridge::seekBy(qint64 deltaMs) {
    if (!active(m_snapshot.phase)) return;
    std::int64_t target = m_snapshot.position.milliseconds() + deltaMs;
    if (m_snapshot.duration) target = std::min(target, m_snapshot.duration->milliseconds());
    seek(std::max<std::int64_t>(target, 0));
  }

  void MediaSessionBridge::seek(qint64 positionMs) {
    if (!active(m_snapshot.phase)) return;
    if (auto position = core::MediaTicks::fromMilliseconds(positionMs))
      m_post(core::intent::Seek{*position});
  }

} // namespace jfd::integrations
