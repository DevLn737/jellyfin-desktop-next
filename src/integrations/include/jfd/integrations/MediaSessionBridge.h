#pragma once

#include <jfd/core/SessionInput.h>
#include <jfd/core/SessionSnapshot.h>
#include <jfd/integrations/DiscordActivity.h>
#include <jfd/platform/MediaControls.h>

#include <QDateTime>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include <functional>
#include <optional>
#include <vector>

namespace jfd::platform {
  class SleepInhibitor;
}

// Feeds the session's snapshots to the system media controls (SMTC, MPRIS),
// Discord and sleep inhibition, and turns the controls' commands into session
// intents, so in a SyncPlay group they act like the player's own buttons.
namespace jfd::integrations {

  class DiscordPresence;

  // What the snapshot does not carry about the item that plays; the app fills
  // it from the library item it opened.
  struct NowPlayingDetails {
    core::ItemId item; // The details apply only while this item plays.
    PresenceInfo::Kind kind = PresenceInfo::Kind::Movie;
    QString seriesName;
    QString name; // The item's own name (an episode's, not "Series – Episode").
    QString artist; // Music.
    QString album;
    std::optional<int> season;
    std::optional<int> episode;
    std::optional<int> episodeEnd;
    int year = 0;
    QStringList genres;
    std::optional<double> rating;
    QString program; // Live TV: what is on now,
    QDateTime programEnd; // and when it ends (invalid: not known).
    QUrl artUrl;       // Media controls; must load without credentials.
    QUrl publicPoster; // Discord: publicPosterUrl() or empty.
    // Discord: the poster on a metadata provider's host (TMDB, ...), when
    // the server found one; and the links for friends.
    QUrl externalPoster;
    QList<PresenceLink> links;
    // Discord: the item's segments (asked for while Discord is on) and
    // chapters, and for an episode the number of episodes in its season.
    QList<PresencePart> segments;
    QList<PresencePart> chapters;
    int seasonEpisodeCount = 0;
    // The item's library and the folders above it (Items/{id}/Ancestors).
    QStringList libraryIds;
    bool librariesKnown = false;
    // The app's queue, used outside a group; a group always has both.
    bool hasNext = false;
    bool hasPrevious = false;
  };

  // details may be null or for another item; then only the snapshot is used.
  platform::MediaControlsState mediaControlsState(const core::SessionSnapshot& snapshot,
                                                  const NowPlayingDetails* details);
  // nullopt: nothing to show. Without details, detailsKnown is false.
  std::optional<PresenceInfo> presenceInfo(const core::SessionSnapshot& snapshot,
                                           const NowPlayingDetails* details);
  // Playing or waiting for data to play.
  bool keepsDisplayAwake(const core::SessionSnapshot& snapshot);
  std::optional<core::SessionInput> commandInput(platform::MediaCommand command,
                                                 core::PlaybackPhase phase);

  // No Q_OBJECT: it has no signals, and moc of older Qt cannot parse core's
  // C++20 headers.
  class MediaSessionBridge final : public QObject {
  public:
    using Post = std::function<void(core::SessionInput)>;

    // post: session::SessionRuntime::post.
    explicit MediaSessionBridge(Post post, QObject* parent = nullptr);

    // None is owned; each may be added once, before or after snapshots.
    void addControls(platform::MediaControls* controls);
    void setPresence(DiscordPresence* presence);
    void setSleepInhibitor(platform::SleepInhibitor* inhibitor);

    void setDetails(NowPlayingDetails details);
    // A session::SessionHub snapshot handler.
    void update(const core::SessionSnapshot& snapshot);

    // Other inputs take the same path as the media controls (a gamepad's
    // PlayPause and seek buttons), so in a group they are requests to the
    // group, and they work whichever screen is shown.
    void requestCommand(platform::MediaCommand command);
    // Seeks this far from the position that plays, within the file.
    void seekBy(qint64 deltaMs);

  private:
    const NowPlayingDetails* currentDetails() const;
    void publish();
    bool controlsChanged(const platform::MediaControlsState& state) const;
    void publishPresence();
    void command(platform::MediaCommand command);
    void seek(qint64 positionMs);

    Post m_post;
    std::vector<QPointer<platform::MediaControls>> m_controls;
    QPointer<DiscordPresence> m_presence;
    QPointer<platform::SleepInhibitor> m_inhibitor;
    core::SessionSnapshot m_snapshot;
    std::optional<NowPlayingDetails> m_details;
    std::optional<platform::MediaControlsState> m_lastControls;
    QElapsedTimer m_lastControlsAt;
    static constexpr qint64 PositionJumpMs = 1500;
    static constexpr qint64 PositionRefreshMs = 5000;
    std::optional<bool> m_lastAwake;
    bool m_lastMusic = false;
  };

} // namespace jfd::integrations
