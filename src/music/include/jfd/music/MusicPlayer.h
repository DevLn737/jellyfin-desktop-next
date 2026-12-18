#pragma once

#include <jfd/api/MusicApi.h>
#include <jfd/core/SessionSnapshot.h>
#include <jfd/music/MusicQueue.h>
#include <jfd/music/MusicQueueModel.h>
#include <jfd/playback/PlaybackReporter.h>
#include <jfd/session/PlaybackLauncher.h>
#include <jfd/session/SessionHub.h>

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <optional>

namespace jfd::api {
  class JellyfinClient;
}
namespace jfd::session {
  class SessionRuntime;
}

namespace jfd::music {

  // The music player, as the QML singleton MusicSession: the queue and the
  // session's music file. The session plays one file at a time, video or
  // music; this plays the queue's tracks through it, reports each to the
  // server on a report of its own, and lets go when somebody else's file
  // (a video) takes the session: the queue stays, the track's report ends
  // with its position. The next track is queued behind the current one
  // (intent::PreloadNext) as soon as it plays, so the backend moves on
  // without a gap.
  class MusicPlayer : public QObject {
    Q_OBJECT
    // Music cannot play in a SyncPlay group.
    Q_PROPERTY(bool available READ available NOTIFY stateChanged)
    // A music file is open: loading, playing or paused.
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged)
    // A video (or any file that is not ours) plays; starting a track would
    // replace it, so the UI asks first.
    Q_PROPERTY(bool videoActive READ videoActive NOTIFY stateChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap currentTrack READ currentTrack NOTIFY currentChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(QString repeat READ repeat WRITE setRepeat NOTIFY modeChanged)
    Q_PROPERTY(bool shuffle READ shuffle WRITE setShuffle NOTIFY modeChanged)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY queueChanged)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY queueChanged)
    Q_PROPERTY(int queueSize READ queueSize NOTIFY queueChanged)
    Q_PROPERTY(jfd::music::MusicQueueModel* queue READ queueModel CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    // 0..100, applied to the player's output when a track opens and at once.
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)

  public:
    // `sink` takes the playback reports (the app's sends them through the
    // offline journal); empty: straight to the server.
    MusicPlayer(session::SessionRuntime& runtime, api::JellyfinClient& client, QObject* parent = nullptr,
                std::unique_ptr<playback::ReportSink> sink = {});
    ~MusicPlayer() override;

    // Before quitting: sends Stopped for the playing track; done runs once
    // the server answered, or at once when nothing was playing.
    void endReport(std::function<void()> done) { m_reporter.end(std::move(done)); }

    bool available() const { return !m_snapshot.group.has_value(); }
    bool active() const;
    bool playing() const { return active() && m_snapshot.phase == core::PlaybackPhase::Playing; }
    bool paused() const { return active() && m_snapshot.phase == core::PlaybackPhase::Paused; }
    bool loading() const;
    bool videoActive() const { return m_foreignActive; }
    double position() const { return m_epoch ? m_snapshot.position.seconds() : 0.0; }
    double duration() const;
    QVariantMap currentTrack() const;
    int currentIndex() const { return m_queue.current(); }
    QString repeat() const;
    bool shuffle() const { return m_queue.shuffle(); }
    bool hasNext() const { return m_queue.nextIndex(false).has_value(); }
    bool hasPrevious() const { return m_queue.previousIndex().has_value(); }
    int queueSize() const { return m_queue.size(); }
    MusicQueueModel* queueModel() { return &m_model; }
    const MusicQueue& queueState() const { return m_queue; }
    QString error() const { return m_error; }
    // How many tracks the backend moved on to by itself (queued behind the
    // one before), and how many were opened one by one; for diagnostics.
    // The next track is queued behind the current one.
    bool nextQueued() const { return m_preloaded.has_value(); }
    int handoverCount() const { return m_handovers; }
    int openCount() const { return m_opens; }

    int volume() const { return m_volume; }
    void setVolume(int volume);
    // The app's hooks into the player: `applyVolume` sets the output volume,
    // `beforeOpen` gets each track just before it opens (normalization).
    void setOutputHooks(std::function<void(int)> applyVolume, std::function<void(const Track&)> beforeOpen) {
      m_applyVolume = std::move(applyVolume);
      m_beforeOpen = std::move(beforeOpen);
    }

    void setRepeat(const QString& mode);
    void setShuffle(bool on);

    // Plays `tracks` from `start`, replacing the queue.
    void play(QList<Track> tracks, int start);
    // At the end of the queue / right after the current track.
    void append(QList<Track> tracks);
    void playNext(QList<Track> tracks);

    // Fetch an album's, a playlist's or an artist's tracks and play (or
    // queue) them.
    Q_INVOKABLE void playAlbum(const QString& albumId, int startIndex = 0, bool shuffle = false);
    Q_INVOKABLE void playPlaylist(const QString& playlistId, int startIndex = 0, bool shuffle = false);
    Q_INVOKABLE void playArtist(const QString& artistId, bool shuffle = true);
    Q_INVOKABLE void queueAlbum(const QString& albumId, bool next);
    // Queue a playlist's or an artist's tracks: next or at the end.
    Q_INVOKABLE void queuePlaylist(const QString& playlistId, bool next);
    Q_INVOKABLE void queueArtist(const QString& artistId, bool next);
    // Plays one track with its album as the queue, from that track; a track
    // without an album (or not found in it) plays alone.
    Q_INVOKABLE void playTrack(const QString& trackId, const QString& albumId);

    // Plays the queue's track at `index`.
    Q_INVOKABLE void jumpTo(int index);
    // Picks up the saved queue where it stopped.
    Q_INVOKABLE void resume();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void unpause();
    // Stops playing; the queue stays.
    Q_INVOKABLE void stop();
    Q_INVOKABLE void next();
    // After the first seconds of a track this restarts it.
    Q_INVOKABLE void previous();
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void removeAt(int index);
    Q_INVOKABLE void move(int from, int to);
    // Moves a queued track to play right after the current one.
    Q_INVOKABLE void moveNext(int index);
    Q_INVOKABLE void clear();

    // The queue and the position as saved in the profile; restoreState
    // ignores a state saved for another server or user.
    QByteArray saveState() const;
    void restoreState(const QByteArray& state);
    // Called a moment after the queue or the track changed.
    void setPersistence(std::function<void(const QByteArray&)> save) { m_save = std::move(save); }

  Q_SIGNALS:
    void stateChanged();
    void positionChanged();
    void currentChanged();
    void queueChanged();
    void modeChanged();
    void volumeChanged();
    void failed(const QString& message);

  private:
    struct Resolved {
      std::int64_t entryId = 0;
      session::PlaybackLauncher::Request request;
      api::PlaybackStream stream;
    };

    bool belongsToPlayer(const core::SessionSnapshot& snapshot) const;
    void onSnapshot(const core::SessionSnapshot& snapshot);
    void releaseFile(const core::SessionSnapshot& snapshot);
    void beginFile(core::MediaEpoch epoch, const Resolved& resolved);
    void onResolved(const session::PlaybackLauncher::Request& request, const api::Item& item,
                    const api::PlaybackStream& stream);
    void onPreloaded(const session::PlaybackLauncher::Request& request, const api::Item& item,
                     const api::PlaybackStream& stream);
    void step(bool forward);
    void open(int index, std::int64_t startTicks = 0);
    void preload();
    void queueEdited(bool nextMayHaveChanged);
    void currentMoved(int before);
    void fetchAndPlay(const QString& what, std::function<void(api::MusicApi&, QObject*, api::Callback<api::ItemPage>)> fetch,
                      int startIndex, bool shuffle);
    void playItems(const QList<api::Item>& items, int startIndex, bool shuffle);
    void fetchArtist(const QString& artistId, QList<api::Item> sofar, std::function<void(QList<api::Item>)> done);
    void queueItems(const QList<api::Item>& items, bool next);
    void changed();

    session::SessionRuntime& m_runtime;
    api::JellyfinClient& m_client;
    api::MusicApi m_api;
    std::unique_ptr<playback::ReportSink> m_sink;
    playback::PlaybackReporter m_reporter;
    session::SessionHub::Subscription m_subscription;
    QTimer m_saveTimer;
    // Since the state was last saved; the position is saved every few
    // seconds while a track plays.
    QElapsedTimer m_lastSave;
    std::function<void(const QByteArray&)> m_save;
    std::function<void(int)> m_applyVolume;
    std::function<void(const Track&)> m_beforeOpen;
    int m_volume = 100;

    MusicQueue m_queue;
    MusicQueueModel m_model;
    core::SessionSnapshot m_snapshot;
    std::optional<core::MediaEpoch> m_epoch;
    // The track asked for and not yet resolved.
    std::optional<std::int64_t> m_requested;
    std::optional<Resolved> m_pending;
    // Queued behind the current file.
    std::optional<Resolved> m_preloaded;
    // The entry a preload was asked for (the answer may come later).
    std::optional<std::int64_t> m_preloadAsked;
    bool m_foreignActive = false;
    // Where the next resume() starts: the saved position, where the track
    // stopped (stop(), or a video took the session) or where it opens.
    std::int64_t m_resumeTicks = 0;
    QString m_error;
    int m_handovers = 0;
    int m_opens = 0;
  };

} // namespace jfd::music
