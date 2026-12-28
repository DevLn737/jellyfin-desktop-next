#pragma once

#include <jfd/api/DeviceProfile.h>
#include <jfd/api/LiveTv.h>
#include <jfd/api/Models.h>
#include <jfd/api/Playback.h>
#include <jfd/core/SessionSnapshot.h>
#include <jfd/playback/AttachmentFonts.h>
#include <jfd/playback/PlaybackReporter.h>
#include <jfd/playback/SegmentSkipper.h>
#include <jfd/playback/TrackController.h>
#include <jfd/playback/TrackPreference.h>
#include <jfd/session/PlaybackLauncher.h>
#include <jfd/session/SessionHub.h>

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <optional>

class QQuickItem;
class QWindow;

namespace jfd::api {
  class JellyfinClient;
}
namespace jfd::media {
  class ChapterFrames;
  class MpvPlayer;
}
namespace jfd::session {
  class SessionRuntime;
}
namespace jfd::platform {
  class DisplayModeSwitcher;
}

namespace jfd::ui {

  // The player screen's state and commands, as the QML singleton
  // PlayerSession. Reads the playback session's snapshots; every command
  // is a session intent, so in a SyncPlay group pause, seek and skip act for
  // the whole group. Runs the track table, the media segments and the
  // playback reports for the file the session plays.
  class PlayerModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY stateChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged)
    Q_PROPERTY(bool ended READ ended NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString title READ title NOTIFY stateChanged)
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY stateChanged)
    // Seconds past the position already read (the seek bar's buffered
    // band); 0 when nothing is or mpv does not say.
    Q_PROPERTY(double bufferedSeconds READ bufferedSeconds NOTIFY bufferedChanged)
    Q_PROPERTY(double rate READ rate NOTIFY stateChanged)
    // The speed the viewer chose (the group's in a group), without the
    // temporary corrections `rate` includes.
    Q_PROPERTY(double baseRate READ baseRate NOTIFY stateChanged)
    // 0-100, local to this client (mpv's volume), kept across files.
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY volumeChanged)
    // The most the server may stream, in bits per second; 0 for no limit.
    // A file above it is transcoded down.
    // Bits per second the viewer chose: 0 the original, AutoBitrate the
    // measured link (autoBitrate).
    Q_PROPERTY(qint64 maxBitrate READ maxBitrate WRITE setMaxBitrate NOTIFY maxBitrateChanged)
    // The limit "Auto" uses now: 0 for none (a fast link, or not measured yet).
    Q_PROPERTY(qint64 autoBitrate READ autoBitrate NOTIFY maxBitrateChanged)
    // How the file plays: "DirectPlay", "DirectStream" or "Transcode".
    Q_PROPERTY(QString playMethod READ playMethod NOTIFY tracksChanged)
    // A Live TV channel: no end and no seeking, so `duration` is 0 and the
    // page shows no timeline and no "ends at".
    Q_PROPERTY(bool live READ live NOTIFY tracksChanged)
    // Live TV: the channel playing, the programme on it now (title, start
    // and end in local time, how far it is, 0..1) and whether there are
    // other channels to switch to. Empty for anything but a channel.
    Q_PROPERTY(QString channelName READ channelName NOTIFY liveInfoChanged)
    Q_PROPERTY(QString channelNumber READ channelNumber NOTIFY liveInfoChanged)
    Q_PROPERTY(QString programTitle READ programTitle NOTIFY liveInfoChanged)
    Q_PROPERTY(QDateTime programStart READ programStart NOTIFY liveInfoChanged)
    Q_PROPERTY(QDateTime programEnd READ programEnd NOTIFY liveInfoChanged)
    Q_PROPERTY(double programProgress READ programProgress NOTIFY liveInfoChanged)
    Q_PROPERTY(bool canChangeChannel READ canChangeChannel NOTIFY liveInfoChanged)
    Q_PROPERTY(bool inGroup READ inGroup NOTIFY stateChanged)
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    // Jellyfin stream indices; -1 when none (subtitles off).
    Q_PROPERTY(int audioIndex READ audioIndex NOTIFY tracksChanged)
    Q_PROPERTY(int subtitleIndex READ subtitleIndex NOTIFY tracksChanged)
    // The chosen subtitles are a file the server is still preparing (it can
    // take minutes for a transcoded film).
    Q_PROPERTY(bool subtitleLoading READ subtitleLoading NOTIFY tracksChanged)
    // The skippable segment playing now ("Intro", "Outro", ...), or empty.
    Q_PROPERTY(QString segment READ segment NOTIFY segmentChanged)
    // The file's media segments, in order: {type, start, end} in seconds.
    Q_PROPERTY(QVariantList segments READ segments NOTIFY segmentsChanged)
    Q_PROPERTY(bool autoSkip READ autoSkip WRITE setAutoSkip NOTIFY autoSkipChanged)
    // Seconds; positive delays subtitles or audio. Local to this client.
    Q_PROPERTY(double subtitleDelay READ subtitleDelay WRITE setSubtitleDelay NOTIFY delaysChanged)
    Q_PROPERTY(double audioDelay READ audioDelay WRITE setAudioDelay NOTIFY delaysChanged)
    // Quiet scenes louder, loud ones quieter (audio/stableVolume; the
    // application stores it). Videos only: music keeps its own levels.
    Q_PROPERTY(bool stableVolume READ stableVolume WRITE setStableVolume NOTIFY stableVolumeChanged)
    // Voices over the music and effects (audio/clearDialogue; the
    // application stores it). Videos only, like stable volume.
    Q_PROPERTY(bool clearDialogue READ clearDialogue WRITE setClearDialogue NOTIFY clearDialogueChanged)
    // The subtitles' look, kept in the settings (subtitles/size and
    // subtitles/placement): mpv's sub-font-size (-1 the default) and
    // "" (bottom centre) or "center,top". The application stores them.
    Q_PROPERTY(int subtitleSize READ subtitleSize WRITE setSubtitleSize NOTIFY subtitleStyleChanged)
    Q_PROPERTY(QString subtitlePlacement READ subtitlePlacement WRITE setSubtitlePlacement NOTIFY subtitleStyleChanged)
    // Outside a group: the series' next and previous episodes, if any.
    // At the end of an episode the next one plays when autoNext is on.
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY queueChanged)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY queueChanged)
    Q_PROPERTY(bool autoNext READ autoNext WRITE setAutoNext NOTIFY autoNextChanged)
    // The clock and the end time in the page's header (a setting).
    Q_PROPERTY(bool showClock READ showClock WRITE setShowClock NOTIFY showClockChanged)
    // The arrows' and the step buttons' jump in seconds (playback/seekStep).
    Q_PROPERTY(int seekStep READ seekStep WRITE setSeekStep NOTIFY seekStepChanged)
    // When a click on the video pauses it (playback/clickToPause):
    // "always", "solo" (not in a room, the default) or "never".
    Q_PROPERTY(QString clickToPause READ clickToPause WRITE setClickToPause NOTIFY clickToPauseChanged)
    // The series' episodes in order, for the episodes panel: maps with id,
    // name, season, number, played, progress (0-1), runTimeTicks, imageSource
    // (image://jfd/..., the still) and current. Empty for anything but an
    // episode. In a group the page sends the chosen one to the group's
    // queue (GroupSession.watchTogether) instead of playEpisode.
    Q_PROPERTY(QVariantList episodes READ episodes NOTIFY queueChanged)
    // The video is in the small picture-in-picture window; the player page
    // is not shown and must not stop the playback.
    Q_PROPERTY(bool pip READ pip NOTIFY pipChanged)
    // Picture in picture opens mpv's own window instead of the application's
    // (playback/pipWindow "simple"): the video never moves between Qt
    // windows, at the cost of the window's buttons (keys and mouse only).
    Q_PROPERTY(bool simplePip READ simplePip WRITE setSimplePip NOTIFY simplePipChanged)
    // The video is in mpv's own window now; the application's window stays
    // hidden. False again when mpv could not open its window (the
    // application's window takes over).
    Q_PROPERTY(bool pipInMpvWindow READ pipInMpvWindow NOTIFY pipChanged)
    // The server has thumbnails for the seek bar (trickplayFrame).
    Q_PROPERTY(bool hasTrickplay READ hasTrickplay NOTIFY trickplayChanged)
    // The item's chapters, [{start (seconds), name, imageSource}] in order;
    // empty when it has none or one only. imageSource is the server's
    // chapter picture (image://jfd/...), empty when it has none.
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY chaptersChanged)
    // Pictures for those chapters made from the video itself (file URLs, ""
    // where there is none yet), by chapter index; see requestChapterFrames.
    Q_PROPERTY(QVariantList chapterFrames READ chapterFrames NOTIFY chapterFramesChanged)

  public:
    // `sink` takes the playback reports (the app's sends them through the
    // offline journal); empty: straight to the server.
    PlayerModel(session::SessionRuntime& runtime, api::JellyfinClient& client,
                media::MpvPlayer* player, QObject* parent = nullptr,
                std::unique_ptr<playback::ReportSink> sink = {});
    ~PlayerModel() override;

    // Before quitting: sends Stopped for the playing file; done runs once
    // the server answered, or at once when nothing was playing.
    void endReport(std::function<void()> done) { m_reporter.end(std::move(done)); }

    bool active() const;
    bool paused() const;
    bool loading() const;
    bool ended() const { return m_snapshot.phase == core::PlaybackPhase::Ended; }
    QString error() const;
    QString title() const;
    // In a room, a seek asked of the server shows at once and the next step
    // counts from it, until the room's seek arrives.
    double position() const;
    double duration() const;
    double bufferedSeconds() const;
    double rate() const { return m_snapshot.effectiveRate.value(); }
    double baseRate() const {
      return (m_snapshot.group ? m_snapshot.group->baseRate : m_snapshot.personalRate).value();
    }
    int volume() const { return m_volume; }
    void setVolume(int volume);
    bool muted() const { return m_muted; }
    void setMuted(bool muted);
    static constexpr qint64 AutoBitrate = -1;
    qint64 maxBitrate() const { return m_maxBitrate; }
    qint64 autoBitrate() const { return m_autoBitrate; }
    // The limit for the next file opened with "Auto" (see api::autoBitrateLimit);
    // the playing file keeps its stream.
    void setAutoBitrate(qint64 bitsPerSecond);
    // The limit the server gets: the chosen one, or Auto's.
    qint64 effectiveBitrate() const { return m_maxBitrate == AutoBitrate ? m_autoBitrate : m_maxBitrate; }
    // Reopens the playing file at the same position under the new limit.
    void setMaxBitrate(qint64 bitsPerSecond);
    QString playMethod() const;
    bool live() const { return m_current && m_current->stream.isLive; }
    QString channelName() const;
    QString channelNumber() const;
    QString programTitle() const { return m_program ? m_program->name : QString(); }
    QDateTime programStart() const { return m_program ? m_program->start.toLocalTime() : QDateTime(); }
    QDateTime programEnd() const { return m_program ? m_program->end.toLocalTime() : QDateTime(); }
    double programProgress() const;
    bool canChangeChannel() const { return !m_liveChannel.isEmpty() && m_channels.size() > 1; }
    // The clock for the programme on now; tests set their own.
    void setClock(std::function<QDateTime()> clock) { m_clock = std::move(clock); }
    // What the device profile allows (the transcoding settings); applies to
    // files opened from now on.
    void setProfileOptions(const api::DeviceProfileOptions& options);
    bool inGroup() const { return m_snapshot.group.has_value(); }
    QVariantList audioTracks() const { return tracks(core::TrackKind::Audio); }
    QVariantList subtitleTracks() const { return tracks(core::TrackKind::Subtitle); }
    int audioIndex() const { return m_tracks.table().selected(core::TrackKind::Audio).value_or(-1); }
    bool subtitleLoading() const { return m_tracks.table().loading(core::TrackKind::Subtitle); }
    int subtitleIndex() const {
      return m_tracks.table().selected(core::TrackKind::Subtitle).value_or(-1);
    }
    QString segment() const;
    QVariantList segments() const;
    QVariantList chapters() const;
    QVariantList chapterFrames() const { return m_chapterFrameFiles; }
    // When the chapters are shown: for a file whose server has neither
    // chapter images nor trickplay, takes a frame of each chapter from the
    // file (its original on the server, read in a few small pieces, or the
    // downloaded copy) and keeps them on disk. Does nothing when it is off.
    Q_INVOKABLE void requestChapterFrames();
    // Who takes the frames (the app's; none in tests: never), and the setting.
    void setChapterFrames(media::ChapterFrames* frames);
    void setChapterFramesFromVideo(bool on) { m_chapterFramesOn = on; }
    // The name of the chapter playing at `seconds`, or "".
    Q_INVOKABLE QString chapterAt(double seconds) const;
    bool autoSkip() const { return m_skipper.autoSkip(); }
    void setAutoSkip(bool on);
    bool autoNext() const { return m_autoNext; }
    int subtitleSize() const { return m_subtitleSize; }
    void setSubtitleSize(int size);
    QString subtitlePlacement() const { return m_subtitlePlacement; }
    void setSubtitlePlacement(const QString& placement);
    // Preferred languages and subtitle mode, for files opened from now on.
    void setTrackDefaults(playback::TrackDefaults defaults) { m_trackPreference.setDefaults(std::move(defaults)); }
    void setAutoNext(bool on);
    bool showClock() const { return m_showClock; }
    void setShowClock(bool on);
    int seekStep() const { return m_seekStep; }
    void setSeekStep(int seconds);
    QString clickToPause() const { return m_clickToPause; }
    void setClickToPause(const QString& mode);
    double subtitleDelay() const { return m_subtitleDelay; }
    void setSubtitleDelay(double seconds);
    double audioDelay() const { return m_audioDelay; }
    void setAudioDelay(double seconds);
    bool stableVolume() const { return m_stableVolume; }
    void setStableVolume(bool on);
    bool clearDialogue() const { return m_clearDialogue; }
    void setClearDialogue(bool on);
    bool hasNext() const { return !m_nextId.isEmpty(); }
    bool hasPrevious() const { return !m_previousId.isEmpty(); }
    QVariantList episodes() const { return m_episodes; }
    bool pip() const { return m_pip; }
    bool simplePip() const { return m_simplePip; }
    void setSimplePip(bool on);
    bool pipInMpvWindow() const { return m_pipInMpvWindow; }
    bool hasTrickplay() const { return m_trickplayInfo.has_value(); }

    // Plays an item alone. Waits for the video renderer when the page has
    // not drawn its first frame yet.
    Q_INVOKABLE void play(const QString& itemId, qint64 startTicks = 0, const QString& mediaSourceId = QString());
    Q_INVOKABLE void togglePause();
    // Plays or pauses, whatever the state is by the time it applies (a
    // double-click takes back its first click's pause with it).
    Q_INVOKABLE void setPaused(bool paused);
    Q_INVOKABLE void seek(double seconds);
    Q_INVOKABLE void seekBy(double seconds);
    // In a group this asks the group for the speed.
    Q_INVOKABLE void setRate(double rate);
    Q_INVOKABLE void selectAudio(int streamIndex);
    // -1 turns subtitles off.
    Q_INVOKABLE void selectSubtitle(int streamIndex);
    Q_INVOKABLE void skipSegment();
    // Seeks to the start of the next segment (direction > 0) or of the
    // segment before the playing one (direction < 0); does nothing when
    // there is none.
    Q_INVOKABLE void jumpToSegment(int direction);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    // Live TV: the next channel in the server's order (step 1, channel up)
    // or the one before (-1), round the list; on this device only, like
    // the channel itself.
    Q_INVOKABLE void changeChannel(int step);
    // Moves the programme on with the clock (a timer does it too).
    Q_INVOKABLE void updateProgram();
    // Plays one of `episodes` from the start, alone.
    Q_INVOKABLE void playEpisode(const QString& itemId);
    // The next play() of one of these items plays them in this order, one
    // after another (Next and the automatic next go along the list).
    void setPlayList(const QStringList& itemIds);
    Q_INVOKABLE void stop();
    // The video moves to the picture-in-picture window (its host calls
    // attachVideo) and back; playback goes on. leavePip() also emits
    // leftPip() so the application shows the player page again.
    Q_INVOKABLE void enterPip();
    Q_INVOKABLE void leavePip();
    // The seek bar thumbnail at `seconds`: {source, x, y, width, height,
    // tileWidth, tileHeight} in tile pixels, where source is the tile image
    // (image://jfd/...) and x, y, width, height the thumbnail inside it.
    // Empty without trickplay.
    Q_INVOKABLE QVariantMap trickplayFrame(double seconds) const;
    // What the player's statistics overlay shows, read from mpv now:
    // method (the server's play method), container, videoCodec, width,
    // height, fps, displayFps, hwdec, droppedFrames, videoBitrate,
    // audioCodec, channels, sampleRate, audioBitrate (bits per second),
    // cacheSeconds, cacheSpeed (bytes per second) and speed. A value mpv
    // does not know (yet) is left out. Empty with nothing playing.
    Q_INVOKABLE QVariantMap stats() const;
    // The overlay closed: mpv stops sending the values stats() reads.
    Q_INVOKABLE void stopStats();

    // The display's refresh rate follows the video (docs/display-refresh-
    // rate.md): with a switcher set and the switch on, a video opened while
    // the video window is full screen opens after the display switched to
    // a rate its RealFrameRate divides. The original rate comes back on
    // stop, quit, leaving full screen and picture-in-picture. Not owned;
    // must outlive this model or be cleared first.
    void setDisplayModeSwitcher(platform::DisplayModeSwitcher* switcher);
    // Fetches a transcoded file's subtitle fonts before it opens; none: the
    // fallback font draws its styled subtitles.
    void setAttachmentFonts(playback::AttachmentFonts* fonts) { m_fonts = fonts; }
    void setRefreshRateSwitch(bool on);
    bool refreshRateSwitch() const { return m_refreshRateSwitch; }
    // The window the video is in, whose screen is switched while it is full
    // screen; attachVideo sets it.
    void setVideoWindow(QWindow* window);
    // The session's open gate (SessionRuntime::setOpenGate): switches the
    // display if it should, then calls `open`.
    void beforeOpen(const session::PlaybackLauncher::Request& request, const api::Item& item,
                    const api::MediaSource& source, std::function<void()> open);
    // beforeOpen once the fonts are in place.
    void openOnDisplay(const api::Item& item, const api::MediaSource& source, std::function<void()> open);
    // mpv's sub-fonts-dir: a source's fonts, or mpv's own folder when empty.
    void useFontsFolder(const QString& folder);

    // Creates the video item for this platform's renderer inside `host`,
    // filling it. The page calls it once; the item is the host's child and
    // goes away with `owner` too, when given (a host outside the page).
    Q_INVOKABLE void attachVideo(QQuickItem* host, QQuickItem* owner = nullptr);

  Q_SIGNALS:
    void stateChanged();
    void positionChanged();
    void bufferedChanged();
    void tracksChanged();
    void segmentChanged();
    void segmentsChanged();
    void autoSkipChanged();
    void stableVolumeChanged();
    void clearDialogueChanged();
    void subtitleStyleChanged();
    void autoNextChanged();
    void showClockChanged();
    void seekStepChanged();
    void clickToPauseChanged();
    void volumeChanged();
    void maxBitrateChanged();
    void delaysChanged();
    void queueChanged();
    void pipChanged();
    void simplePipChanged();
    void leftPip();
    void trickplayChanged();
    void chaptersChanged();
    void chapterFramesChanged();
    void liveInfoChanged();
    // A play request could not be resolved, or the renderer failed.
    void failed(const QString& message);
    // The chosen external subtitles (or audio) could not be loaded.
    void trackLoadFailed(bool subtitles);
    // From the phone (remote control): show or hide the controls, or the
    // statistics overlay. The player page acts on them.
    void osdToggleRequested();
    void statsToggleRequested();

  private:
    struct Pending {
      session::PlaybackLauncher::Request request;
      api::MediaSource source;
      api::PlaybackStream stream;
    };

    void onSnapshot(const core::SessionSnapshot& snapshot);
    // Files the session plays that this player did not open (music) are not
    // shown, reported, stepped past or stopped by it.
    bool belongsToPlayer(const core::SessionSnapshot& snapshot) const;
    void releaseFile(const core::SessionSnapshot& snapshot);
    void onResolved(const session::PlaybackLauncher::Request& request, const api::Item& item,
                    const api::MediaSource& source, const api::PlaybackStream& stream);
    void beginFile(core::MediaEpoch epoch);
    void reopen(const playback::command::Reopen& reopen);
    // A track the viewer picked: remembered for the next file.
    void selectTrack(core::TrackKind kind, std::optional<int> streamIndex);
    void videoReady();
    void videoFailed();
    void checkTracks();
    // The video item goes away and mpv's video track is switched off, which
    // lets the next window create the render context (freeing the context of
    // a playing video would end the file).
    void suspendVideo();
    void setPip(bool on);
    // mpv's own window: opens it (mpv's video output switches from the
    // render API to its own window on the same core, so the file, its
    // tracks and the room go on) and closes it again.
    void openMpvPipWindow();
    void closeMpvPipWindow();
    void startMpvPipOutput();
    void checkMpvPipWindow();
    void onClientMessage(const QStringList& arguments);
    // Puts the display's original mode back; drops an open still waiting
    // for the display.
    void restoreDisplay();
    void setWaitingDisplay(bool waiting);
    // The screen to switch: the video window's, when it is full screen.
    std::optional<QString> fullscreenScreen() const;
    // After a file opened: mpv's container-fps against RealFrameRate.
    void checkFrameRate();
    void loadEpisodes(const api::Item& item);
    void step(bool forward);
    void loadTrickplay(const QString& itemId);
    void chooseTrickplay();
    // The videos' audio filters (clear dialogue, stable volume) into mpv's af.
    void applyAudioFilters();
    QVariantList tracks(core::TrackKind kind) const;
    // Live TV: the channel list (for switching) and the guide of the
    // channel playing (for the programme on now).
    void beginLive(const QString& channelId);
    void endLive();
    void loadLivePrograms();
    QDateTime now() const;
    const api::LiveTvChannel* liveChannel() const;

    session::SessionRuntime& m_runtime;
    api::JellyfinClient& m_client;
    QPointer<media::MpvPlayer> m_player;
    std::unique_ptr<playback::ReportSink> m_sink;
    playback::PlaybackReporter m_reporter;
    playback::TrackController m_tracks;
    playback::SegmentSkipper m_skipper;
    // The viewer's last audio and subtitle pick, for the next file.
    playback::TrackPreference m_trackPreference;
    bool m_autoNext = true;
    bool m_showClock = true;
    int m_seekStep = 15;
    QString m_clickToPause = QStringLiteral("solo");
    int m_subtitleSize = -1;
    QString m_subtitlePlacement;
    void applyDeviceProfile();

    api::DeviceProfileOptions m_profileOptions;
    qint64 m_maxBitrate = 0;
    qint64 m_autoBitrate = 0;
    int m_volume = 100;
    bool m_muted = false;
    session::SessionHub::Subscription m_subscription;

    core::SessionSnapshot m_snapshot;
    std::optional<core::MediaEpoch> m_epoch;
    // The latest resolved stream, waiting for the session to open it.
    std::optional<Pending> m_pending;
    // What plays now, for reopening a transcode with other tracks.
    std::optional<Pending> m_current;
    QList<api::MediaSegment> m_segments;
    QString m_segmentsItem;
    QString m_segment;
    double m_subtitleDelay = 0;
    double m_audioDelay = 0;
    bool m_stableVolume = false;
    bool m_clearDialogue = false;
    // The episode the queue was built for, and its neighbours.
    QString m_queueItem;
    QStringList m_playList;
    QString m_nextId;
    QString m_previousId;
    QVariantList m_episodes;
    // Trickplay resolutions of the item (by media source id), and the one
    // the seek bar uses for the file playing now.
    QString m_trickplayItem;
    QHash<QString, QList<api::TrickplayInfo>> m_trickplay;
    QList<api::ItemChapter> m_chapters;
    std::optional<api::TrickplayInfo> m_trickplayInfo;
    QPointer<media::ChapterFrames> m_chapterFrames;
    bool m_chapterFramesOn = true;
    // The file the frames are for, and the frames by chapter index.
    QString m_chapterFramesKey;
    QVariantList m_chapterFrameFiles;
    void clearChapterFrames();
    bool m_videoReady = false;
    bool m_pip = false;
    bool m_simplePip = false;
    bool m_pipInMpvWindow = false;
    bool m_mpvPipBound = false;
    // Waiting for the render API output to end before mpv's own starts.
    bool m_mpvPipWaiting = false;
    bool m_videoSuspended = false;
    QPointer<QQuickItem> m_video;
    struct WaitingPlay {
      QString itemId;
      qint64 startTicks = 0;
      QString mediaSourceId;
    };
    std::optional<WaitingPlay> m_waitingPlay;
    // A seek asked of the room (seconds), and since when.
    std::optional<double> m_groupSeek;
    QElapsedTimer m_groupSeekAge;
    // An open from elsewhere (a room, a remote) held by the open gate until
    // the video's render context exists; a newer one replaces it.
    std::function<void()> m_waitingOpen;

    api::LiveTvApi m_liveTv;
    std::function<QDateTime()> m_clock;
    QList<api::LiveTvChannel> m_channels;
    QElapsedTimer m_channelsAge;
    bool m_channelsLoading = false;
    // Bumped by stop() (also on sign-out): a list asked for before it is dropped.
    int m_channelsGeneration = 0;
    QString m_liveChannel;
    QList<api::LiveTvProgram> m_livePrograms;
    bool m_programsLoading = false;
    // When the last guide request ended: a failed, empty or stale answer is
    // asked again after a minute, not on every tick.
    QDateTime m_programsTriedAt;
    std::optional<api::LiveTvProgram> m_program;
    QTimer m_liveTick;
    QPointer<platform::DisplayModeSwitcher> m_displayModes;
    QPointer<playback::AttachmentFonts> m_fonts;
    // mpv's sub-fonts-dir before a source's fonts replaced it.
    std::optional<QByteArray> m_defaultFontsFolder;
    bool m_refreshRateSwitch = false;
    // A resolved file waits for the display to settle before it opens.
    bool m_waitingDisplay = false;
    QPointer<QWindow> m_videoWindow;
    QMetaObject::Connection m_windowVisibility;
    std::optional<core::MediaEpoch> m_frameRateChecked;
    std::optional<core::MediaEpoch> m_tracksChecked;
  };

} // namespace jfd::ui
