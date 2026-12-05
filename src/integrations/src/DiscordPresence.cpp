#include <jfd/integrations/DiscordPresence.h>

#include <QCoreApplication>
#include <QLoggingCategory>

#include <cmath>
#include <cstdlib>

namespace jfd::integrations {

  namespace {
    Q_LOGGING_CATEGORY(lcPresence, "jfd.integrations.discord")

    // A position this far from the expected one is a seek.
    constexpr qint64 SeekThresholdMs = 1500;

    bool sameItem(const PresenceInfo& a, const PresenceInfo& b) {
      if (!a.itemId.isEmpty() && !b.itemId.isEmpty()) return a.itemId == b.itemId;
      return a.title == b.title && a.seriesName == b.seriesName && a.season == b.season && a.episode == b.episode;
    }
  } // namespace

  bool presenceAllowed(const PresenceInfo& info, const PresencePrivacy& privacy) {
    if (privacy.hidden) return false;
    if (!info.detailsKnown) {
      if (!(privacy.movies && privacy.series && privacy.music && privacy.liveTv && privacy.audiobooks &&
            privacy.videos))
        return false;
    } else switch (info.kind) {
    case PresenceInfo::Kind::Movie:
      if (!privacy.movies) return false;
      break;
    case PresenceInfo::Kind::Episode:
      if (!privacy.series) return false;
      break;
    case PresenceInfo::Kind::Music:
      if (!privacy.music) return false;
      break;
    case PresenceInfo::Kind::LiveTv:
      if (!privacy.liveTv) return false;
      break;
    case PresenceInfo::Kind::Audiobook:
      if (!privacy.audiobooks) return false;
      break;
    case PresenceInfo::Kind::MusicVideo:
      if (!privacy.music) return false;
      break;
    case PresenceInfo::Kind::Video:
      if (!privacy.videos) return false;
      break;
    }
    if (privacy.hiddenLibraries.isEmpty()) return true;
    if (!info.librariesKnown) return false;
    for (const QString& id : info.libraryIds)
      if (privacy.hiddenLibraries.contains(id)) return false;
    return true;
  }

  DiscordPresence::DiscordPresence(QStringList endpoints, QObject* parent)
      : QObject(parent), m_ipc(std::move(endpoints)) {
    // Keeps the paused position and the group size current between changes.
    m_refresh.setInterval(15000);
    connect(&m_refresh, &QTimer::timeout, this, &DiscordPresence::publish);
    m_endedGrace.setSingleShot(true);
    connect(&m_endedGrace, &QTimer::timeout, this, &DiscordPresence::clear);
    m_detailsGrace.setSingleShot(true);
    connect(&m_detailsGrace, &QTimer::timeout, this, &DiscordPresence::publish);
    if (QCoreApplication::instance())
      connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, &m_ipc, &DiscordIpc::shutdown);
  }

  void DiscordPresence::configure(bool enabled, const QString& applicationId) {
    m_ipc.configure(enabled, applicationId);
    if (enabled)
      m_refresh.start();
    else
      m_refresh.stop();
    publish();
  }

  void DiscordPresence::setShowPoster(bool show) {
    if (show == m_showPoster) return;
    m_showPoster = show;
    publish();
  }

  void DiscordPresence::setPrivacy(const PresencePrivacy& privacy) {
    if (privacy == m_privacy) return;
    m_privacy = privacy;
    publish();
  }

  void DiscordPresence::setLinks(const QStringList& choices) {
    if (choices == m_style.links) return;
    m_style.links = choices;
    publish();
  }

  void DiscordPresence::setJoinButton(bool enabled, const QString& serverId) {
    if (enabled == m_style.joinButton && serverId == m_style.serverId) return;
    m_style.joinButton = enabled;
    m_style.serverId = serverId;
    publish();
  }

  void DiscordPresence::clear() {
    m_endedGrace.stop();
    m_detailsGrace.stop();
    m_info.reset();
    m_start = 0;
    m_pausedSince = 0;
    m_unknownSince = 0;
    m_positionClock.invalidate();
    publish();
  }

  void DiscordPresence::update(const std::optional<PresenceInfo>& info, bool keepBriefly) {
    if (!info) {
      if (keepBriefly && m_info) {
        if (!m_endedGrace.isActive()) m_endedGrace.start(EndedGraceMs);
        return;
      }
      clear();
      return;
    }
    m_endedGrace.stop();
    if (m_info) {
      const double rate = m_info->rate > 0 ? m_info->rate : 1.0;
      const qint64 played = m_info->playing && m_positionClock.isValid()
                                ? std::llround(static_cast<double>(m_positionClock.elapsed()) * rate)
                                : 0;
      const qint64 expected = m_info->positionMs + played;
      const bool same = sameItem(*m_info, *info);
      if (!same) {
        m_pausedSince = 0;
        m_unknownSince = 0;
      }
      if (!same || std::abs(info->positionMs - expected) > SeekThresholdMs || info->rate != m_info->rate) m_start = 0;
    }
    if (info->detailsKnown) {
      m_unknownSince = 0;
      m_detailsGrace.stop();
    } else if (m_unknownSince == 0) {
      m_unknownSince = m_now();
      m_detailsGrace.start(DetailsGraceMs);
    }
    m_info = info;
    m_positionClock.start();
    publish();
  }

  qint64 DiscordPresence::clockCorrection() {
    const std::optional<qint64> offset = m_clockCorrection ? m_clockCorrection() : std::nullopt;
    const qint64 applied = offset && std::abs(*offset) >= ClockCorrectionMinimumMs ? *offset : 0;
    if (applied != 0 && std::abs(applied - m_loggedCorrection) >= ClockCorrectionMinimumMs)
      qCInfo(lcPresence) << "This computer's clock is off by" << applied / 1000
                         << "s from the server's; the Discord timer uses the server's time";
    m_loggedCorrection = applied;
    return applied;
  }

  void DiscordPresence::publish() {
    if (!m_info) {
      m_ipc.setActivity({});
      return;
    }
    PresenceInfo now = *m_info;
    const double rate = now.rate > 0 ? now.rate : 1.0;
    if (now.playing && m_positionClock.isValid())
      now.positionMs += std::llround(static_cast<double>(m_positionClock.elapsed()) * rate);
    if (!m_showPoster) {
      now.poster = QUrl();
      now.externalPoster = QUrl();
    }
    const qint64 nowMs = m_now();
    m_start = presenceStart(m_start, now.positionMs, now.playing, nowMs + clockCorrection(), rate);
    const bool paused = !now.playing && !now.buffering;
    if (!paused)
      m_pausedSince = 0;
    else if (m_pausedSince == 0)
      m_pausedSince = nowMs;
    const bool waitingForDetails = !now.detailsKnown && m_unknownSince > 0 && nowMs - m_unknownSince < DetailsGraceMs;
    if (waitingForDetails || !presenceAllowed(now, m_privacy) ||
        (paused && nowMs - m_pausedSince >= PauseHideSeconds * 1000)) {
      m_ipc.setActivity({});
      return;
    }
    PresenceStyle style = m_style;
    style.showTitle = m_privacy.showTitle;
    m_ipc.setActivity(buildActivity(now, m_start, style));
  }

} // namespace jfd::integrations
