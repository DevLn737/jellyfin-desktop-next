#pragma once

#include <jfd/integrations/DiscordActivity.h>
#include <jfd/integrations/DiscordIpc.h>

#include <QDateTime>
#include <QElapsedTimer>
#include <QObject>
#include <QSet>
#include <QTimer>

#include <functional>
#include <optional>

// Discord Rich Presence for what plays, off by default (a setting). Keeps the
// card's timer steady across refreshes, and rebases it on seeks and new items;
// a long pause removes the card.
namespace jfd::integrations {

  // What the user keeps off the card (Settings → Integrations).
  struct PresencePrivacy {
    // "Hide for now": nothing is shown.
    bool hidden = false;
    // Only "Watching a movie", without the title, poster or links.
    bool showTitle = true;
    bool movies = true;
    bool series = true;
    bool music = true;
    bool liveTv = true;
    bool audiobooks = true;
    // Home videos, trailers and recordings.
    bool videos = true;
    // Library ids; an item in one of them is not shown, nor one whose
    // library is not known yet.
    QSet<QString> hiddenLibraries;

    bool operator==(const PresencePrivacy&) const = default;
  };

  // Whether the card may show this item at all. While its details are not
  // known (detailsKnown false) the kind is a guess: every kind must be shown.
  bool presenceAllowed(const PresenceInfo& info, const PresencePrivacy& privacy);

  class DiscordPresence final : public QObject {
    Q_OBJECT
  public:
    // The public Application ID of the "Jellyfin Desktop" application, the
    // one the 2.x client uses.
    static QString defaultApplicationId() { return QStringLiteral("1557831977250463766"); }

    explicit DiscordPresence(QStringList endpoints = {}, QObject* parent = nullptr);

    void configure(bool enabled, const QString& applicationId = defaultApplicationId());
    // The poster: from the server's metadata providers (TMDB, ...) when
    // they have one, else from the server, whose address everyone who sees
    // the card can then see. Off unless the user opts in
    // (keys::DiscordPoster); off, the card shows the app's icon.
    void setShowPoster(bool show);
    void setPrivacy(const PresencePrivacy& privacy);
    // The two link buttons (PresenceStyle::links).
    void setLinks(const QStringList& choices);
    // "Join" for the room (opt-in) and the server the user is signed in to.
    void setJoinButton(bool enabled, const QString& serverId);
    // nullopt: nothing plays; the card is removed. keepBriefly: the item
    // ended and the next one may follow (a queue): the card stays for
    // EndedGraceMs, so it does not blink off between tracks.
    void update(const std::optional<PresenceInfo>& info, bool keepBriefly = false);

    // After this long paused the card is removed; it comes back on play.
    static constexpr qint64 PauseHideSeconds = 10 * 60;
    static constexpr int EndedGraceMs = 3000;
    // An item whose details have not come yet is shown only after this
    // long, so a known kind the user hides never flashes on the card.
    static constexpr int DetailsGraceMs = 5000;

    // Milliseconds since the epoch; replaced in tests.
    void setClock(std::function<qint64()> nowMs) { m_now = std::move(nowMs); }
    // The true time minus this computer's clock, in milliseconds, when
    // known (the server's clock, measured in a room). Discord compares the
    // timer's start with the viewer's clock, so a computer clock that is
    // off by an hour shows 00:00 or a wrong time to everybody.
    void setClockCorrection(std::function<std::optional<qint64>()> offsetMs) {
      m_clockCorrection = std::move(offsetMs);
    }
    // Smaller differences are measurement noise, not a wrong clock.
    static constexpr qint64 ClockCorrectionMinimumMs = 30'000;

  private:
    void publish();
    void clear();
    qint64 clockCorrection();

    DiscordIpc m_ipc;
    QTimer m_refresh;
    QTimer m_endedGrace;
    QTimer m_detailsGrace;
    std::optional<PresenceInfo> m_info;
    QElapsedTimer m_positionClock;
    qint64 m_start = 0;
    bool m_showPoster = false;
    PresencePrivacy m_privacy;
    PresenceStyle m_style;
    qint64 m_pausedSince = 0;  // Milliseconds since the epoch; 0 while it plays.
    qint64 m_unknownSince = 0; // Since when the item plays without details; 0 when known.
    std::function<qint64()> m_now = [] { return QDateTime::currentMSecsSinceEpoch(); };
    std::function<std::optional<qint64>()> m_clockCorrection;
    qint64 m_loggedCorrection = 0;
  };

} // namespace jfd::integrations
