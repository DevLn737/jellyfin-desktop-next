#include <jfd/ui/PlayerModel.h>

#include <jfd/api/JellyfinClient.h>
#include <jfd/session/SessionRuntime.h>
#include <jfd/library/CardImages.h>
#include <jfd/library/ItemListModel.h>
#include <jfd/ui/LibraryImageProvider.h>

#include <ChapterFrames.h>
#include <MpvPlayer.h>
#include <MpvVideoItem.h>
#ifdef JFD_HAVE_D3D11_VIDEO
#include <MpvD3D11VideoItem.h>
#endif

#include <jfd/platform/DisplayModeSwitcher.h>
#include <jfd/playback/PlayerOptions.h>

#include <QDir>
#include <QLocale>
#include <QLoggingCategory>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QUrlQuery>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

#if defined(Q_OS_WIN) && QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
#include <QtGui/qscreen_platform.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define JFD_WINDOWS_SCREEN_HANDLE 1
#endif

namespace jfd::ui {

  namespace {
    Q_LOGGING_CATEGORY(lcPlayer, "jfd.player")

    using core::PlaybackPhase;
    using core::TrackKind;

    constexpr double TicksPerSecond = 1e7;
    // How long a seek asked of the room may take to come back before the
    // position stops waiting for it.
    constexpr qint64 GroupSeekPatienceMs = 5000;

    // Fills the host and keeps following its size.
    template <class Video> Video* makeVideo(QQuickItem* host, media::MpvPlayer* player) {
      auto* video = new Video(host);
      video->setObjectName(QStringLiteral("video"));
      video->setPlayer(player);
      video->setSize(host->size());
      QObject::connect(host, &QQuickItem::widthChanged, video,
                       [video, host] { video->setWidth(host->width()); });
      QObject::connect(host, &QQuickItem::heightChanged, video,
                       [video, host] { video->setHeight(host->height()); });
      return video;
    }

    // The name DisplayModes knows the screen by: the GDI device name
    // ("\\.\DISPLAY1") on Windows, where QScreen::name() is the monitor's
    // own name; the RandR output elsewhere.
    QString displayName(QScreen* screen) {
#ifdef JFD_WINDOWS_SCREEN_HANDLE
      if (auto* native = screen->nativeInterface<QNativeInterface::QWindowsScreen>()) {
        MONITORINFOEXW info = {};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(native->handle(), &info)) return QString::fromWCharArray(info.szDevice);
      }
#endif
      return screen->name();
    }

    // The video's frame rate as the server measured it (RealFrameRate).
    std::optional<double> videoFrameRate(const api::MediaSource& source) {
      for (const api::MediaStream& stream : source.mediaStreams)
        if (stream.type == QLatin1String("Video") && stream.realFrameRate && *stream.realFrameRate > 0)
          return stream.realFrameRate;
      return std::nullopt;
    }

    template <class Video> void watchVideo(Video* video, PlayerModel* model,
                                           std::function<void()> ready, std::function<void()> failed) {
      // Both signals come from the render thread.
      QObject::connect(video, &Video::renderContextReady, model,
                       [ready](const QString& renderer) {
                         qCInfo(lcPlayer) << "video renderer:" << renderer;
                         ready();
                       }, Qt::QueuedConnection);
      QObject::connect(video, &Video::renderError, model,
                       [model, failed](const QString& message) {
                         qCWarning(lcPlayer) << "video renderer failed:" << message;
                         failed();
                         Q_EMIT model->failed(message);
                       }, Qt::QueuedConnection);
    }
    // The stream's own name as the track menu shows it: rips often begin
    // or end names with a separator ("|Студия / Актёры").
    QString trackName(const QString& name) {
      static const QString separators = QStringLiteral("|/\\-_\u00b7");
      qsizetype first = 0;
      qsizetype last = name.size();
      while (first < last && (name.at(first).isSpace() || separators.contains(name.at(first))))
        ++first;
      while (last > first && (name.at(last - 1).isSpace() || separators.contains(name.at(last - 1))))
        --last;
      return name.mid(first, last - first);
    }

    // "rus", "ru" or "ru-RU" as "Russian"; a code Qt does not know as it is,
    // nothing for an undetermined one.
    QString languageName(const QString& code) {
      if (code.isEmpty() || code.compare(QLatin1String("und"), Qt::CaseInsensitive) == 0)
        return {};
      const qsizetype dash = code.indexOf(QLatin1Char('-'));
      const QLocale::Language language =
          QLocale::codeToLanguage(QStringView(code).left(dash < 0 ? code.size() : dash));
      return language == QLocale::AnyLanguage ? code : QLocale::languageToString(language);
    }

    // 6 channels as "5.1", 2 as "2.0".
    QString channelLayout(const std::optional<int>& channels) {
      if (!channels || *channels <= 0) return {};
      if (*channels >= 6) return QStringLiteral("%1.1").arg(*channels - 1);
      return QStringLiteral("%1.0").arg(*channels);
    }
  } // namespace

  PlayerModel::PlayerModel(session::SessionRuntime& runtime, api::JellyfinClient& client,
                           media::MpvPlayer* player, QObject* parent,
                           std::unique_ptr<playback::ReportSink> sink)
      : QObject(parent), m_runtime(runtime), m_client(client), m_player(player),
        m_sink(sink ? std::move(sink) : playback::clientReportSink(client)), m_reporter(*m_sink),
        m_tracks({
            [&runtime](core::SessionInput input) { runtime.post(std::move(input)); },
            [this](const playback::command::Reopen& command) { reopen(command); },
            [this](std::optional<int> audio, std::optional<int> subtitle) {
              m_reporter.setTracks(audio, subtitle);
              Q_EMIT tracksChanged();
            },
            [this] { Q_EMIT tracksChanged(); },
            [this](TrackKind kind) {
              qCInfo(lcPlayer) << "external" << (kind == TrackKind::Audio ? "audio" : "subtitles")
                               << "could not be loaded";
              Q_EMIT trackLoadFailed(kind == TrackKind::Subtitle);
            },
        }),
        m_skipper([&runtime](core::SessionInput input) { runtime.post(std::move(input)); }),
        m_liveTv(client) {
    // The programme on a channel moves on while it plays.
    m_liveTick.setInterval(30'000);
    connect(&m_liveTick, &QTimer::timeout, this, &PlayerModel::updateProgram);
    connect(&runtime.launcher(), &session::PlaybackLauncher::resolved, this, &PlayerModel::onResolved);
    // Every file opens with the viewer's own tracks, in a group too.
    runtime.setTrackChooser([this](const api::Item& item, const api::MediaSource& source,
                                   session::PlaybackLauncher::Request& request) {
      if (item.mediaType == QLatin1String("Audio")) return;
      m_trackPreference.choose(source, request.audioStreamIndex, request.subtitleStreamIndex);
    });
    // The display's refresh rate, before the session opens the file.
    runtime.setOpenGate([this](const session::PlaybackLauncher::Request& request, const api::Item& item,
                               const api::MediaSource& source, std::function<void()> open) {
      beforeOpen(request, item, source, std::move(open));
    });
    connect(&runtime.launcher(), &session::PlaybackLauncher::failed, this,
            [this](const QString&, const QString& message) {
              // A channel switch that failed before it opened: the old channel
              // still plays, so the header and channel up/down go back to it.
              if (m_current && m_current->stream.isLive && !m_liveChannel.isEmpty() &&
                  m_current->request.itemId != m_liveChannel)
                beginLive(m_current->request.itemId);
              Q_EMIT failed(message);
            });
    // Next and Previous outside a group; in a group the server's queue moves.
    connect(&runtime, &session::SessionRuntime::queueStepRequested, this, &PlayerModel::step);
    m_subscription = runtime.hub().subscribe(
        [this](const core::SessionSnapshot& snapshot) { onSnapshot(snapshot); });
    if (m_player) {
      connect(m_player, &media::MpvPlayer::cachedSecondsChanged, this, &PlayerModel::bufferedChanged);
      connect(m_player, &media::MpvPlayer::clientMessage, this, &PlayerModel::onClientMessage);
      connect(m_player, &media::MpvPlayer::currentVoChanged, this, [this] {
        if (m_mpvPipWaiting && m_player->currentVo().isEmpty()) startMpvPipOutput();
      });
    }
    // A file opened or closed (bufferedSeconds reads the current one).
    connect(this, &PlayerModel::stateChanged, this, &PlayerModel::bufferedChanged);
  }

  PlayerModel::~PlayerModel() {
    // Quitting: the display goes back to its own mode.
    restoreDisplay();
    m_runtime.setOpenGate({});
    m_runtime.setTrackChooser({});
    m_subscription.reset();
    m_reporter.end();
  }

  bool PlayerModel::active() const {
    return m_snapshot.phase != PlaybackPhase::Idle || m_waitingPlay.has_value() || m_waitingDisplay;
  }

  bool PlayerModel::paused() const { return m_snapshot.phase == PlaybackPhase::Paused; }

  bool PlayerModel::loading() const {
    return m_waitingPlay || m_waitingOpen || m_waitingDisplay || m_snapshot.phase == PlaybackPhase::Loading ||
           m_snapshot.phase == PlaybackPhase::Buffering;
  }

  QString PlayerModel::error() const {
    return m_snapshot.phase == PlaybackPhase::Failed ? QString::fromStdString(m_snapshot.error)
                                                     : QString();
  }

  QString PlayerModel::title() const { return QString::fromStdString(m_snapshot.title); }

  double PlayerModel::duration() const {
    // mpv reports what it has buffered of a live stream as its duration.
    if (live()) return 0.0;
    return m_snapshot.duration ? m_snapshot.duration->seconds() : 0.0;
  }

  QString PlayerModel::segment() const { return m_segment; }

  void PlayerModel::setAutoNext(bool on) {
    if (on == m_autoNext) return;
    m_autoNext = on;
    // In a group the session asks the group for the next item.
    m_runtime.post(core::intent::SetAutoNext{on});
    Q_EMIT autoNextChanged();
  }

  void PlayerModel::setShowClock(bool on) {
    if (on == m_showClock) return;
    m_showClock = on;
    Q_EMIT showClockChanged();
  }

  void PlayerModel::setSeekStep(int seconds) {
    seconds = qBound(1, seconds, 600);
    if (seconds == m_seekStep) return;
    m_seekStep = seconds;
    Q_EMIT seekStepChanged();
  }

  void PlayerModel::setClickToPause(const QString& mode) {
    const QString known = mode == QLatin1String("always") || mode == QLatin1String("never") ? mode
                                                                                            : QStringLiteral("solo");
    if (known == m_clickToPause) return;
    m_clickToPause = known;
    Q_EMIT clickToPauseChanged();
  }

  void PlayerModel::setSubtitleSize(int size) {
    if (size == m_subtitleSize) return;
    m_subtitleSize = size;
    Q_EMIT subtitleStyleChanged();
  }

  void PlayerModel::setSubtitlePlacement(const QString& placement) {
    if (placement == m_subtitlePlacement) return;
    m_subtitlePlacement = placement;
    Q_EMIT subtitleStyleChanged();
  }

  void PlayerModel::setAutoSkip(bool on) {
    if (on == m_skipper.autoSkip()) return;
    m_skipper.setAutoSkip(on);
    Q_EMIT autoSkipChanged();
  }

  void PlayerModel::setSubtitleDelay(double seconds) {
    seconds = std::round(seconds * 10) / 10;
    if (seconds == m_subtitleDelay) return;
    m_subtitleDelay = seconds;
    if (m_player) m_player->setDoubleProperty("sub-delay", seconds);
    Q_EMIT delaysChanged();
  }

  void PlayerModel::setAudioDelay(double seconds) {
    seconds = std::round(seconds * 10) / 10;
    if (seconds == m_audioDelay) return;
    m_audioDelay = seconds;
    if (m_player) m_player->setDoubleProperty("audio-delay", seconds);
    Q_EMIT delaysChanged();
  }

  void PlayerModel::setStableVolume(bool on) {
    if (on == m_stableVolume) return;
    m_stableVolume = on;
    // Music shares the player: only a video playing now takes it at once.
    if (m_player && m_current) applyAudioFilters();
    Q_EMIT stableVolumeChanged();
  }

  void PlayerModel::setClearDialogue(bool on) {
    if (on == m_clearDialogue) return;
    m_clearDialogue = on;
    if (m_player && m_current) applyAudioFilters();
    Q_EMIT clearDialogueChanged();
  }

  void PlayerModel::applyAudioFilters() {
    m_player->setStringProperty("af", playback::videoAudioFilters(m_clearDialogue, m_stableVolume));
  }

  void PlayerModel::play(const QString& itemId, qint64 startTicks, const QString& mediaSourceId) {
    // A new video opens in the player page (the caller shows it).
    if (m_pip) setPip(false);
    // Without a player (tests) nothing renders, so nothing to wait for.
    if (!m_videoReady && m_player) {
      // mpv opens its video output only once the render context exists.
      m_waitingPlay = WaitingPlay{itemId, startTicks, mediaSourceId};
      Q_EMIT stateChanged();
      return;
    }
    m_runtime.play(itemId, startTicks, mediaSourceId);
  }

  void PlayerModel::togglePause() {
    if (!m_current) return;
    if (paused())
      m_runtime.post(core::intent::Play{});
    else
      m_runtime.post(core::intent::Pause{});
  }

  void PlayerModel::setPaused(bool paused) {
    if (!m_current) return;
    if (paused)
      m_runtime.post(core::intent::Pause{});
    else
      m_runtime.post(core::intent::Play{});
  }

  void PlayerModel::seek(double seconds) {
    if (!m_current || live()) return;
    const double clamped = std::max(0.0, duration() > 0 ? std::min(seconds, duration()) : seconds);
    if (const auto position =
            core::MediaTicks::fromTicks(static_cast<std::int64_t>(clamped * TicksPerSecond))) {
      // While the group's connection is lost the seek is not sent (the
      // group model says so): the bar stays where the file is.
      if (inGroup() && m_snapshot.group->connected) {
        m_groupSeek = clamped;
        m_groupSeekAge.start();
        Q_EMIT positionChanged();
      }
      m_runtime.post(core::intent::Seek{*position});
    }
  }

  double PlayerModel::bufferedSeconds() const {
    if (!m_player || !m_current || live()) return 0;
    return m_player->cachedSeconds();
  }

  double PlayerModel::position() const {
    if (m_groupSeek && m_groupSeekAge.elapsed() < GroupSeekPatienceMs) return *m_groupSeek;
    return m_snapshot.position.seconds();
  }

  void PlayerModel::seekBy(double seconds) { seek(position() + seconds); }

  void PlayerModel::setRate(double rate) {
    if (!m_current) return;
    if (const auto value = core::PlaybackRate::base(rate)) m_runtime.post(core::intent::SetRate{*value});
  }

  void PlayerModel::setProfileOptions(const api::DeviceProfileOptions& options) {
    m_profileOptions = options;
    applyDeviceProfile();
  }

  void PlayerModel::applyDeviceProfile() {
    QJsonObject profile = api::buildDeviceProfile(m_profileOptions);
    if (const qint64 limit = effectiveBitrate(); limit > 0) {
      // The server's StreamBuilder reads the streaming limit for video and
      // the static one for direct play.
      profile.insert(QStringLiteral("MaxStreamingBitrate"), static_cast<double>(limit));
      profile.insert(QStringLiteral("MaxStaticBitrate"), static_cast<double>(limit));
    }
    m_runtime.setDeviceProfile(profile);
  }

  void PlayerModel::setMaxBitrate(qint64 bitsPerSecond) {
    bitsPerSecond = bitsPerSecond < 0 ? AutoBitrate : bitsPerSecond;
    if (bitsPerSecond == m_maxBitrate) return;
    const qint64 before = effectiveBitrate();
    m_maxBitrate = bitsPerSecond;
    applyDeviceProfile();
    Q_EMIT maxBitrateChanged();
    if (effectiveBitrate() != before && m_current && m_epoch) {
      const auto subtitle = m_tracks.table().selected(TrackKind::Subtitle);
      reopen(playback::command::Reopen{m_tracks.table().selected(TrackKind::Audio), subtitle.value_or(-1)});
    }
  }

  void PlayerModel::setAutoBitrate(qint64 bitsPerSecond) {
    bitsPerSecond = std::max<qint64>(0, bitsPerSecond);
    if (bitsPerSecond == m_autoBitrate) return;
    m_autoBitrate = bitsPerSecond;
    applyDeviceProfile();
    Q_EMIT maxBitrateChanged();
  }

  QString PlayerModel::playMethod() const {
    return m_current ? api::playMethodName(m_current->stream.method) : QString();
  }

  // The server names its reasons in the transcoding URL, for example
  // "SubtitleCodecNotSupported,AudioCodecNotSupported".
  static QString transcodeReasons(const api::MediaSource& source) {
    return QUrlQuery(QUrl(source.transcodingUrl).query())
        .queryItemValue(QStringLiteral("TranscodeReasons"), QUrl::FullyDecoded);
  }

  QVariantMap PlayerModel::stats() const {
    QVariantMap stats;
    if (!m_current) return stats;
    stats.insert(QStringLiteral("method"), playMethod());
    if (m_current->stream.method == api::PlayMethod::Transcode) {
      const QString reasons = transcodeReasons(m_current->source);
      if (!reasons.isEmpty()) stats.insert(QStringLiteral("transcodeReasons"), reasons);
    }
    if (!m_current->source.container.isEmpty())
      stats.insert(QStringLiteral("container"), m_current->source.container);
    if (!m_player) return stats;
    // Observed while the overlay is open, so this once-a-second poll reads
    // the last values mpv sent instead of waiting for its core each time.
    static const QList<QByteArray> watched{
        "video-format", "video-params/w", "video-params/h", "estimated-vf-fps", "container-fps", "display-fps",
        "hwdec-current", "video-bitrate", "audio-codec-name", "audio-params/channel-count", "audio-params/samplerate",
        "audio-bitrate", "demuxer-cache-duration", "cache-speed", "speed", "frame-drop-count",
        "decoder-frame-drop-count"};
    m_player->watch(watched);
    // mpv's name for each value; one it does not have is left out.
    const auto read = [&](const char* key, const char* property) {
      const QVariant value = m_player->watched(property);
      if (value.isValid() && !value.isNull() && !(value.typeId() == QMetaType::QString && value.toString().isEmpty()))
        stats.insert(QString::fromLatin1(key), value);
    };
    read("videoCodec", "video-format");
    read("width", "video-params/w");
    read("height", "video-params/h");
    read("fps", "estimated-vf-fps");
    if (!stats.contains(QStringLiteral("fps"))) read("fps", "container-fps");
    read("displayFps", "display-fps");
    read("hwdec", "hwdec-current");
    read("videoBitrate", "video-bitrate");
    read("audioCodec", "audio-codec-name");
    read("channels", "audio-params/channel-count");
    read("sampleRate", "audio-params/samplerate");
    read("audioBitrate", "audio-bitrate");
    read("cacheSeconds", "demuxer-cache-duration");
    read("cacheSpeed", "cache-speed");
    read("speed", "speed");
    const QVariant output = m_player->watched("frame-drop-count");
    const QVariant decoder = m_player->watched("decoder-frame-drop-count");
    if (output.isValid() || decoder.isValid())
      stats.insert(QStringLiteral("droppedFrames"), output.toLongLong() + decoder.toLongLong());
    return stats;
  }

  void PlayerModel::stopStats() {
    if (m_player) m_player->unwatchAll();
  }

  void PlayerModel::setVolume(int volume) {
    volume = std::clamp(volume, 0, 100);
    if (volume == m_volume) return;
    m_volume = volume;
    if (m_player) m_player->setDoubleProperty("volume", volume);
    m_reporter.setVolume(m_volume, m_muted);
    Q_EMIT volumeChanged();
  }

  void PlayerModel::setMuted(bool muted) {
    if (muted == m_muted) return;
    m_muted = muted;
    if (m_player) m_player->setStringProperty("mute", muted ? QByteArrayLiteral("yes") : QByteArrayLiteral("no"));
    m_reporter.setVolume(m_volume, m_muted);
    Q_EMIT volumeChanged();
  }

  void PlayerModel::selectAudio(int streamIndex) { selectTrack(TrackKind::Audio, streamIndex); }

  void PlayerModel::selectSubtitle(int streamIndex) {
    selectTrack(TrackKind::Subtitle, streamIndex < 0 ? std::nullopt : std::optional<int>(streamIndex));
  }

  void PlayerModel::selectTrack(TrackKind kind, std::optional<int> streamIndex) {
    if (m_current) m_trackPreference.remember(kind, m_current->source, streamIndex);
    m_tracks.select(kind, streamIndex);
  }

  QVariantList PlayerModel::segments() const {
    QVariantList out;
    for (const api::MediaSegment& segment : m_segments) {
      if (segment.endTicks <= segment.startTicks) continue;
      out.append(QVariantMap{{QStringLiteral("type"), segment.type},
                             {QStringLiteral("start"), double(segment.startTicks) / TicksPerSecond},
                             {QStringLiteral("end"), double(segment.endTicks) / TicksPerSecond}});
    }
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
      return a.toMap().value(QStringLiteral("start")).toDouble() < b.toMap().value(QStringLiteral("start")).toDouble();
    });
    return out;
  }

  QVariantList PlayerModel::chapters() const {
    QVariantList out;
    if (m_chapters.size() < 2) return out;
    for (const api::ItemChapter& chapter : m_chapters) {
      QString imageSource;
      if (!chapter.imageTag.isEmpty() && !m_trickplayItem.isEmpty()) {
        api::ImageRequest request;
        request.itemId = m_trickplayItem;
        request.type = QStringLiteral("Chapter");
        request.index = chapter.index;
        request.tag = chapter.imageTag;
        // A card of the strip, sharp on a high-density screen.
        request.maxWidth = 480;
        imageSource = LibraryImageProvider::sourceFor(m_client.imageUrl(request));
      }
      out.append(QVariantMap{{QStringLiteral("start"), double(chapter.startTicks) / TicksPerSecond},
                             {QStringLiteral("name"), chapter.name},
                             {QStringLiteral("imageSource"), imageSource}});
    }
    return out;
  }

  void PlayerModel::setChapterFrames(media::ChapterFrames* frames) {
    if (m_chapterFrames) disconnect(m_chapterFrames, nullptr, this, nullptr);
    m_chapterFrames = frames;
    if (!frames) return;
    connect(frames, &media::ChapterFrames::frameReady, this,
            [this](const QString& key, int index, const QString& file) {
              if (key != m_chapterFramesKey || index < 0 || index >= m_chapterFrameFiles.size()) return;
              m_chapterFrameFiles[index] = QUrl::fromLocalFile(file).toString();
              Q_EMIT chapterFramesChanged();
            });
    connect(frames, &media::ChapterFrames::failed, this, [](const QString&, const QString& error) {
      qCInfo(lcPlayer) << "no chapter frames from the video:" << error;
    });
  }

  void PlayerModel::clearChapterFrames() {
    if (m_chapterFrames && !m_chapterFramesKey.isEmpty()) m_chapterFrames->cancel();
    m_chapterFramesKey.clear();
    if (m_chapterFrameFiles.isEmpty()) return;
    m_chapterFrameFiles.clear();
    Q_EMIT chapterFramesChanged();
  }

  void PlayerModel::requestChapterFrames() {
    // The server's pictures come first, then its trickplay thumbnails.
    if (!m_chapterFrames || !m_chapterFramesOn || !m_current || m_trickplayInfo || m_chapters.size() < 2) return;
    if (m_current->request.itemId != m_trickplayItem || m_current->stream.isLive) return;
    const bool local = m_current->stream.url.isLocalFile();
    // Whatever plays (a transcode too), the frames come from the original:
    // the server sends it as is, no transcoding for them.
    const QString source =
        local ? m_current->stream.url.toLocalFile()
              : api::staticStreamUrl(m_client.streamContext(), m_current->request.itemId, m_current->source)
                    .toString(QUrl::FullyEncoded);
    // No source to read (a remote one that needs headers): what is cached.
    const QString key = m_current->request.itemId + QLatin1Char('/') + m_current->source.id;
    if (key != m_chapterFramesKey) {
      clearChapterFrames();
      m_chapterFramesKey = key;
      for (qsizetype i = 0; i < m_chapters.size(); ++i)
        m_chapterFrameFiles.append(QString());
      Q_EMIT chapterFramesChanged();
    }
    // From the chapter playing on, then the ones before it.
    const double now = position();
    qsizetype current = 0;
    for (qsizetype i = 0; i < m_chapters.size(); ++i)
      if (double(m_chapters[i].startTicks) / TicksPerSecond <= now) current = i;
    QList<media::ChapterFrames::Chapter> wanted;
    for (qsizetype n = 0; n < m_chapters.size(); ++n) {
      const qsizetype i = (current + n) % m_chapters.size();
      if (!m_chapters[i].imageTag.isEmpty()) continue;
      media::ChapterFrames::Chapter chapter;
      chapter.index = int(i);
      chapter.start = double(m_chapters[i].startTicks) / TicksPerSecond;
      chapter.end = i + 1 < m_chapters.size() ? double(m_chapters[i + 1].startTicks) / TicksPerSecond : duration();
      wanted.append(chapter);
    }
    m_chapterFrames->request(key, source, wanted);
  }

  QString PlayerModel::chapterAt(double seconds) const {
    if (m_chapters.size() < 2) return {};
    QString name;
    for (const api::ItemChapter& chapter : m_chapters) {
      if (double(chapter.startTicks) / TicksPerSecond > seconds) break;
      name = chapter.name;
    }
    return name;
  }

  void PlayerModel::jumpToSegment(int direction) {
    if (!m_current || direction == 0) return;
    const double now = position();
    const QVariantList list = segments();
    if (direction > 0) {
      for (const QVariant& entry : list) {
        const double start = entry.toMap().value(QStringLiteral("start")).toDouble();
        if (start > now + 1.0) {
          seek(start);
          return;
        }
      }
    } else {
      // A few seconds into a segment, "previous" goes to its own start.
      for (qsizetype i = list.size() - 1; i >= 0; --i) {
        const double start = list.at(i).toMap().value(QStringLiteral("start")).toDouble();
        if (start < now - 3.0) {
          seek(start);
          return;
        }
      }
    }
  }

  void PlayerModel::skipSegment() {
    if (m_current) m_skipper.skip();
  }

  void PlayerModel::next() {
    if (m_current) m_runtime.post(core::intent::Next{});
  }

  void PlayerModel::previous() {
    if (m_current) m_runtime.post(core::intent::Previous{});
  }

  // Stops the player's own file. Music (or anything else the session plays)
  // is not the video player's to stop.
  void PlayerModel::stop() {
    m_waitingPlay.reset();
    m_waitingOpen = nullptr;
    m_runtime.launcher().cancel();
    restoreDisplay();
    if (m_current) m_runtime.post(core::intent::Stop{});
    if (m_pip) setPip(false);
    // The channel list belongs to the signed-in user: read it again next time.
    m_channels.clear();
    m_channelsAge.invalidate();
    m_channelsLoading = false;
    ++m_channelsGeneration;
    endLive();
    Q_EMIT stateChanged();
  }

  void PlayerModel::setDisplayModeSwitcher(platform::DisplayModeSwitcher* switcher) {
    if (m_displayModes == switcher) return;
    restoreDisplay();
    m_displayModes = switcher;
  }

  void PlayerModel::setRefreshRateSwitch(bool on) {
    if (on == m_refreshRateSwitch) return;
    m_refreshRateSwitch = on;
    // Turned off while switched: back at once.
    if (!on) restoreDisplay();
  }

  void PlayerModel::setVideoWindow(QWindow* window) {
    if (m_videoWindow == window) return;
    disconnect(m_windowVisibility);
    m_videoWindow = window;
    if (!window) return;
    m_windowVisibility = connect(window, &QWindow::visibilityChanged, this, [this](QWindow::Visibility visibility) {
      // Back to a window (or minimised): the desktop gets its own rate. Going
      // full screen during a video switches nothing (no HDMI resync mid-film).
      if (visibility != QWindow::FullScreen) restoreDisplay();
    });
  }

  std::optional<QString> PlayerModel::fullscreenScreen() const {
    if (!m_videoWindow || m_videoWindow->visibility() != QWindow::FullScreen) return std::nullopt;
    QScreen* screen = m_videoWindow->screen();
    if (!screen) return std::nullopt;
    return displayName(screen);
  }

  void PlayerModel::setWaitingDisplay(bool waiting) {
    if (waiting == m_waitingDisplay) return;
    m_waitingDisplay = waiting;
    Q_EMIT stateChanged();
  }

  void PlayerModel::restoreDisplay() {
    if (m_displayModes) m_displayModes->restore();
    setWaitingDisplay(false);
  }

  void PlayerModel::beforeOpen(const session::PlaybackLauncher::Request& request, const api::Item& item,
                               const api::MediaSource& source, std::function<void()> open) {
    // mpv opens its video output only once the render context exists: a
    // video opened before the player page first showed (a room's item,
    // opened as the page appears) would stay black and without subtitles.
    // play() waits on its own; this catches the opens it does not start.
    if (m_player && !m_videoReady && item.mediaType != QLatin1String("Audio")) {
      m_waitingOpen = [this, request, item, source, open = std::move(open)]() mutable {
        beforeOpen(request, item, source, std::move(open));
      };
      return;
    }
    if (m_player && item.mediaType != QLatin1String("Audio")) {
      if (m_fonts && playback::AttachmentFonts::needed(source)) {
        m_fonts->fetch(source, [this, item, source, open = std::move(open)](const QString& folder) mutable {
          useFontsFolder(folder);
          openOnDisplay(item, source, std::move(open));
        });
        return;
      }
      useFontsFolder({});
    }
    openOnDisplay(item, source, std::move(open));
  }

  void PlayerModel::useFontsFolder(const QString& folder) {
    if (!m_player) return;
    if (!m_defaultFontsFolder) m_defaultFontsFolder = m_player->property("sub-fonts-dir").toString().toUtf8();
    const QByteArray value = folder.isEmpty() ? *m_defaultFontsFolder : QDir::toNativeSeparators(folder).toUtf8();
    m_player->setStringProperty("sub-fonts-dir", value);
  }

  void PlayerModel::openOnDisplay(const api::Item& item, const api::MediaSource& source, std::function<void()> open) {
    const std::optional<double> frameRate = videoFrameRate(source);
    const std::optional<QString> screen = fullscreenScreen();
    if (!m_displayModes || !m_refreshRateSwitch || item.mediaType == QLatin1String("Audio") || !frameRate ||
        !screen || m_pip) {
      open();
      return;
    }
    setWaitingDisplay(true);
    // Runs at once when nothing changes; dropped (by restoreDisplay or a
    // newer file) when the viewer stops or picks another file meanwhile.
    m_displayModes->prepare(*screen, *frameRate, [this, open = std::move(open)] {
      setWaitingDisplay(false);
      open();
    });
  }

  void PlayerModel::checkFrameRate() {
    if (!m_player || !m_current || !m_epoch || m_frameRateChecked == m_epoch) return;
    m_frameRateChecked = m_epoch;
    const std::optional<double> server = videoFrameRate(m_current->source);
    const double file = m_player->property("container-fps").toDouble();
    if (server && platform::frameRatesDisagree(*server, file))
      qCInfo(lcPlayer) << "frame rate: the server says" << *server << "fps, the file" << file
                       << "(interlaced or variable); the display mode is not changed again";
  }

  void PlayerModel::checkTracks() {
    if (!m_player || !m_epoch || m_tracksChecked == m_epoch) return;
    m_tracksChecked = m_epoch;
    // Embedded tracks are matched by order; mpv's demuxer can list them
    // differently from the server's probe. One read per file.
    QList<playback::PlayerTrack> tracks;
    for (const QVariant& value : m_player->property("track-list").toList()) {
      const QVariantMap track = value.toMap();
      const QString type = track.value(QStringLiteral("type")).toString();
      if ((type != QLatin1String("audio") && type != QLatin1String("sub")) ||
          track.value(QStringLiteral("external")).toBool())
        continue;
      playback::PlayerTrack entry;
      entry.id = track.value(QStringLiteral("id")).toInt();
      entry.kind = type == QLatin1String("audio") ? TrackKind::Audio : TrackKind::Subtitle;
      if (track.contains(QStringLiteral("ff-index")))
        entry.fileIndex = track.value(QStringLiteral("ff-index")).toInt();
      entry.language = track.value(QStringLiteral("lang")).toString();
      tracks.append(entry);
    }
    m_tracks.verifyEmbedded(*m_epoch, tracks);
  }

  void PlayerModel::setPip(bool on) {
    if (m_pip == on) return;
    // Playback leaving picture in picture any way (back, stop, another
    // file) closes mpv's own window first.
    if (!on && m_pipInMpvWindow) closeMpvPipWindow();
    m_pip = on;
    Q_EMIT pipChanged();
  }

  void PlayerModel::setSimplePip(bool on) {
    if (on == m_simplePip) return;
    m_simplePip = on;
    Q_EMIT simplePipChanged();
  }

  void PlayerModel::enterPip() {
    if (m_pip || !m_current) return;
    // The small window plays on the desktop's own rate.
    restoreDisplay();
    suspendVideo();
    if (m_simplePip && m_player) openMpvPipWindow();
    setPip(true);
  }

  void PlayerModel::leavePip() {
    if (!m_pip) return;
    if (!m_pipInMpvWindow) suspendVideo();
    setPip(false);
    Q_EMIT leftPip();
  }

  namespace {
    // The title a compositor rule matches, the same as the application's
    // picture-in-picture window.
    constexpr const char* PipTitle = "Jellyfin Desktop Next - Picture in picture";
  } // namespace

  void PlayerModel::openMpvPipWindow() {
    // The video item went away (suspendVideo, vid=no). The window options
    // first; mpv's own output once the render API one has ended.
    m_videoSuspended = false;
    if (!m_mpvPipBound) {
      m_mpvPipBound = true;
      // mpv's own keys stay off (input-default-bindings=no); only these work
      // in its window. Everything goes through this model, so in a room a
      // pause or a seek reaches the room as from the player page.
      const QList<QPair<QByteArray, QByteArray>> keys{
          {"SPACE", "script-message jfd-pip pause"},
          {"k", "script-message jfd-pip pause"},
          {"MBTN_LEFT", "script-message jfd-pip pause"},
          {"LEFT", "script-message jfd-pip seek -1"},
          {"RIGHT", "script-message jfd-pip seek 1"},
          {"ESC", "script-message jfd-pip back"},
          {"ENTER", "script-message jfd-pip back"},
          {"MBTN_LEFT_DBL", "script-message jfd-pip back"},
          // Closing the window from the desktop: back to the player, as with
          // the application's window (without a binding mpv would quit).
          {"CLOSE_WIN", "script-message jfd-pip back"},
          {"q", "script-message jfd-pip stop"},
          {"WHEEL_UP", "add current-window-scale 0.1"},
          {"WHEEL_DOWN", "add current-window-scale -0.1"},
      };
      for (const auto& [key, command] : keys) m_player->commandAsync({"keybind", key, command});
    }
    m_player->setProperties({
        {"input-vo-keyboard", "yes"},
        {"title", PipTitle},
        {"ontop", "yes"},
        {"border", "no"},
        {"autofit", "480x270"},
        {"geometry", "-24-24"},
        {"keepaspect-window", "yes"},
        {"snap-window", "yes"},
        {"wayland-app-id", "io.github.devln737.JellyfinDesktopNext"},
        {"force-window", "no"},
    });
    m_pipInMpvWindow = true;
    qCInfo(lcPlayer) << "picture in picture: mpv's own window";
    // The render API output must be gone before mpv's own starts: a render
    // context freed while its output still runs makes mpv kill the video
    // output in use a moment later (mpv_render_context_free), which would
    // be the new window's. vid=no (suspendVideo) ends it; current-vo says
    // when.
    m_mpvPipWaiting = true;
    if (m_player->currentVo().isEmpty()) startMpvPipOutput();
  }

  void PlayerModel::startMpvPipOutput() {
    m_mpvPipWaiting = false;
    if (!m_pipInMpvWindow) return;
    m_player->setStringProperty("vo", "gpu-next,gpu");
    m_player->setStringProperty("vid", "auto");
    // A video output that cannot start (no GPU context) switches the video
    // off; the application's window takes over then.
    QTimer::singleShot(3000, this, &PlayerModel::checkMpvPipWindow);
  }

  void PlayerModel::checkMpvPipWindow() {
    if (!m_pip || !m_pipInMpvWindow || !m_player) return;
    if (m_mpvPipWaiting || !m_player->currentVo().isEmpty()) return;
    qCWarning(lcPlayer) << "mpv could not open its own window; picture in picture uses the application's";
    closeMpvPipWindow();
    Q_EMIT pipChanged();
  }

  void PlayerModel::closeMpvPipWindow() {
    // Video off first, so the render API output waits for the next item's
    // render context (videoReady turns it on again).
    m_player->setStringProperty("vid", "no");
    m_player->setStringProperty("vo", "libmpv");
    m_player->setStringProperty("input-vo-keyboard", "no");
    m_videoSuspended = true;
    m_pipInMpvWindow = false;
    m_mpvPipWaiting = false;
  }

  void PlayerModel::onClientMessage(const QStringList& arguments) {
    if (arguments.value(0) != QLatin1String("jfd-pip") || !m_pip) return;
    const QString what = arguments.value(1);
    if (what == QLatin1String("pause"))
      togglePause();
    else if (what == QLatin1String("back"))
      leavePip();
    else if (what == QLatin1String("stop"))
      stop();
    else if (what == QLatin1String("seek"))
      seekBy(arguments.value(2).toDouble() * m_seekStep);
  }

  void PlayerModel::suspendVideo() {
    if (!m_player || !m_video) return;
    m_player->setStringProperty("vid", "no");
    m_videoSuspended = true;
    delete m_video.data();
  }

  void PlayerModel::attachVideo(QQuickItem* host, QQuickItem* owner) {
    if (!host || !host->window()) return;
    setVideoWindow(host->window());
    // Only one item at a time can hold mpv's render context.
    if (m_video) suspendVideo();
    const auto ready = [this] { videoReady(); };
    const auto failed = [this] { videoFailed(); };
    QQuickItem* video = nullptr;
#ifdef JFD_HAVE_D3D11_VIDEO
    if (host->window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Direct3D11) {
      auto* item = makeVideo<media::MpvD3D11VideoItem>(host, m_player);
      watchVideo(item, this, ready, failed);
      video = item;
    }
#endif
    if (!video) {
      auto* item = makeVideo<media::MpvVideoItem>(host, m_player);
      watchVideo(item, this, ready, failed);
      video = item;
    }
    m_video = video;
    if (owner && owner != host) connect(owner, &QObject::destroyed, video, &QObject::deleteLater);
  }

  void PlayerModel::videoReady() {
    m_videoReady = true;
    if (m_videoSuspended && m_player) {
      m_videoSuspended = false;
      m_player->setStringProperty("vid", "auto");
    }
    if (auto waiting = std::exchange(m_waitingOpen, nullptr)) waiting();
    if (auto waiting = std::exchange(m_waitingPlay, std::nullopt))
      m_runtime.play(waiting->itemId, waiting->startTicks, waiting->mediaSourceId);
  }

  void PlayerModel::videoFailed() {
    // Without this a failed item would leave the global vid=no of the
    // suspension behind, and every later file would play without a picture.
    if (m_videoSuspended && m_player) {
      m_videoSuspended = false;
      m_player->setStringProperty("vid", "auto");
    }
    // Files waiting for the render context open anyway (sound, and the
    // error above), instead of waiting for ever.
    m_videoReady = true;
    if (auto waiting = std::exchange(m_waitingOpen, nullptr)) waiting();
    if (auto waiting = std::exchange(m_waitingPlay, std::nullopt))
      m_runtime.play(waiting->itemId, waiting->startTicks, waiting->mediaSourceId);
  }

  void PlayerModel::onResolved(const session::PlaybackLauncher::Request& request, const api::Item& item,
                               const api::MediaSource& source, const api::PlaybackStream& stream) {
    // Music has its own player: the session opens it, the video player
    // neither shows nor reports it. The launcher drops an older request in
    // its favour, so a video still waiting will not open.
    if (item.mediaType == QLatin1String("Audio")) {
      m_pending.reset();
      return;
    }
    m_pending = Pending{request, source, stream};
    // Why the server transcodes, for the diagnostic report.
    if (stream.method == api::PlayMethod::Transcode)
      qCInfo(lcPlayer) << "the server transcodes" << request.itemId << "reasons:"
                       << transcodeReasons(source);
    loadEpisodes(item);
    loadTrickplay(request.itemId);
    if (m_segmentsItem != request.itemId) {
      m_segmentsItem = request.itemId;
      m_segments.clear();
      Q_EMIT segmentsChanged();
      const QString itemId = request.itemId;
      // A downloaded copy keeps its segments: skipping works without the
      // server.
      if (const session::LocalSource* local = m_runtime.launcher().localSource();
          local && stream.url.isLocalFile()) {
        if (const auto copy = local->find(itemId)) {
          m_segments = copy->segments;
          Q_EMIT segmentsChanged();
        }
        return;
      }
      m_client.mediaSegments(itemId, this, [this, itemId](api::Result<QList<api::MediaSegment>> result) {
        if (itemId != m_segmentsItem) return;
        if (!result) {
          qCInfo(lcPlayer) << "no media segments:" << result.error().message;
          return;
        }
        m_segments = *result;
        Q_EMIT segmentsChanged();
        if (m_epoch && m_current && m_current->request.itemId == itemId)
          m_skipper.begin(*m_epoch, m_segments);
      });
    }
  }

  void PlayerModel::loadEpisodes(const api::Item& item) {
    if (item.id == m_queueItem) return;
    m_queueItem = item.id;
    const bool had = hasNext() || hasPrevious() || !m_episodes.isEmpty();
    m_nextId.clear();
    m_previousId.clear();
    m_episodes.clear();
    if (had) Q_EMIT queueChanged();
    // Part of a list played as a whole (a collection's Play): its
    // neighbours there. Anything else ends the list.
    if (const qsizetype at = m_playList.indexOf(item.id); at >= 0) {
      if (at > 0) m_previousId = m_playList[at - 1];
      if (at + 1 < m_playList.size()) m_nextId = m_playList[at + 1];
      Q_EMIT queueChanged();
      return;
    }
    m_playList.clear();
    if (item.type != QStringLiteral("Episode") || item.seriesId.isEmpty()) return;
    const QString itemId = item.id;
    // All of the series' episodes, in season and episode order.
    m_client.episodes(item.seriesId, QString(), this, [this, itemId](api::Result<api::ItemPage> page) {
      if (itemId != m_queueItem) return;
      if (!page) {
        qCInfo(lcPlayer) << "no episode list:" << page.error().message;
        return;
      }
      const QList<api::Item>& episodes = page->items;
      // The still on a row of the panel (its widest, in the TV mode),
      // sharp on a high-density screen.
      const QSize pixels = library::cardImageSize(library::CardShape::Thumb, 200, 2.0);
      for (const api::Item& episode : episodes) {
        // The episode's own still; without one the series' thumb or backdrop.
        const QUrl image = library::cardImageUrl(m_client, episode, library::CardShape::Thumb, pixels);
        m_episodes.append(QVariantMap{
            {QStringLiteral("id"), episode.id},
            {QStringLiteral("name"), episode.name},
            {QStringLiteral("overview"), episode.overview},
            {QStringLiteral("season"), episode.parentIndexNumber.value_or(0)},
            {QStringLiteral("number"), episode.indexNumber.value_or(0)},
            {QStringLiteral("played"), episode.userData.played},
            {QStringLiteral("progress"), library::progressOf(episode)},
            {QStringLiteral("runTimeTicks"), QVariant::fromValue<qint64>(episode.runTimeTicks.value_or(0))},
            {QStringLiteral("imageSource"), LibraryImageProvider::sourceFor(image)},
            {QStringLiteral("current"), episode.id == itemId}});
      }
      for (qsizetype i = 0; i < episodes.size(); ++i) {
        if (episodes[i].id != itemId) continue;
        if (i > 0) m_previousId = episodes[i - 1].id;
        if (i + 1 < episodes.size()) m_nextId = episodes[i + 1].id;
        break;
      }
      Q_EMIT queueChanged();
    });
  }

  void PlayerModel::loadTrickplay(const QString& itemId) {
    if (itemId == m_trickplayItem) return;
    m_trickplayItem = itemId;
    m_trickplay.clear();
    clearChapterFrames();
    if (!m_chapters.isEmpty()) {
      m_chapters.clear();
      Q_EMIT chaptersChanged();
    }
    // The launcher's item has no trickplay field; the detail request has.
    m_client.itemDetails(itemId, this, [this, itemId](api::Result<api::Item> item) {
      if (itemId != m_trickplayItem) return;
      if (!item) {
        qCInfo(lcPlayer) << "no trickplay info:" << item.error().message;
        return;
      }
      m_trickplay = item->trickplay;
      chooseTrickplay();
      // Chapters come with the same answer, in order of their start.
      m_chapters = item->chapters;
      std::sort(m_chapters.begin(), m_chapters.end(),
                [](const api::ItemChapter& a, const api::ItemChapter& b) { return a.startTicks < b.startTicks; });
      if (!m_chapters.isEmpty()) Q_EMIT chaptersChanged();
    });
  }

  void PlayerModel::chooseTrickplay() {
    std::optional<api::TrickplayInfo> chosen;
    if (m_current && m_current->request.itemId == m_trickplayItem) {
      // Sorted by width: the smallest that is still sharp at its size on
      // the seek bar, else the largest there is.
      const QList<api::TrickplayInfo> resolutions = m_trickplay.value(m_current->source.id);
      for (const api::TrickplayInfo& info : resolutions) {
        chosen = info;
        if (info.width >= 240) break;
      }
    }
    const bool had = m_trickplayInfo.has_value();
    m_trickplayInfo = chosen;
    if (had || chosen) Q_EMIT trickplayChanged();
  }

  QVariantMap PlayerModel::trickplayFrame(double seconds) const {
    if (!m_trickplayInfo || !m_current) return {};
    const api::TrickplayInfo& info = *m_trickplayInfo;
    const auto frame = api::trickplayFrame(info, static_cast<std::int64_t>(std::llround(seconds * 1000)));
    if (!frame) return {};
    const QUrl tile =
        m_client.trickplayTileUrl(m_current->request.itemId, m_current->source.id, info.width, frame->tileIndex);
    return {
        {QStringLiteral("source"), LibraryImageProvider::sourceFor(tile)},
        {QStringLiteral("x"), frame->x},
        {QStringLiteral("y"), frame->y},
        {QStringLiteral("width"), frame->width},
        {QStringLiteral("height"), frame->height},
        {QStringLiteral("tileWidth"), info.width * info.tileWidth},
        {QStringLiteral("tileHeight"), info.height * info.tileHeight},
    };
  }

  QDateTime PlayerModel::now() const {
    return m_clock ? m_clock().toUTC() : QDateTime::currentDateTimeUtc();
  }

  const api::LiveTvChannel* PlayerModel::liveChannel() const {
    for (const api::LiveTvChannel& c : m_channels)
      if (c.id == m_liveChannel) return &c;
    return nullptr;
  }

  QString PlayerModel::channelName() const {
    if (const api::LiveTvChannel* c = liveChannel()) return c->name;
    return m_liveChannel.isEmpty() ? QString() : title();
  }

  QString PlayerModel::channelNumber() const {
    const api::LiveTvChannel* c = liveChannel();
    return c ? c->number : QString();
  }

  double PlayerModel::programProgress() const { return m_program ? m_program->progressAt(now()) : 0.0; }

  void PlayerModel::beginLive(const QString& channelId) {
    const bool sameChannel = channelId == m_liveChannel;
    m_liveChannel = channelId;
    if (!sameChannel) {
      m_livePrograms.clear();
      m_programsTriedAt = {};
      m_program.reset();
    }
    m_liveTick.start();
    // The list is read again when it is old or does not have this channel.
    const bool stale = !m_channelsAge.isValid() || m_channelsAge.elapsed() > 10 * 60 * 1000;
    if ((stale || !liveChannel()) && !m_channelsLoading) {
      m_channelsLoading = true;
      api::LiveTvChannelQuery query;
      query.addCurrentProgram = true;
      m_liveTv.allChannels(query, this, [this, generation = m_channelsGeneration](
                                            api::Result<QList<api::LiveTvChannel>> channels) {
        if (generation != m_channelsGeneration) return;
        m_channelsLoading = false;
        if (!channels) {
          qCInfo(lcPlayer) << "no channel list:" << channels.error().message;
          return;
        }
        m_channels = *channels;
        m_channelsAge.start();
        updateProgram();
      });
    }
    if (!sameChannel || m_livePrograms.isEmpty()) loadLivePrograms();
    updateProgram();
  }

  void PlayerModel::endLive() {
    m_liveTick.stop();
    if (m_liveChannel.isEmpty() && !m_program) return;
    m_liveChannel.clear();
    m_livePrograms.clear();
    m_program.reset();
    Q_EMIT liveInfoChanged();
  }

  void PlayerModel::loadLivePrograms() {
    if (m_liveChannel.isEmpty() || m_programsLoading) return;
    m_programsLoading = true;
    const QString channelId = m_liveChannel;
    const QDateTime from = now();
    api::LiveTvProgramQuery query;
    query.channelIds = {channelId};
    query.from = from;
    query.to = from.addSecs(4 * 3600);
    query.limit = 100;
    m_liveTv.allPrograms(query, this, [this, channelId](api::Result<QList<api::LiveTvProgram>> programs) {
      m_programsLoading = false;
      m_programsTriedAt = now();
      if (channelId != m_liveChannel) {
        // Switched while it loaded: the new channel's guide.
        loadLivePrograms();
        return;
      }
      if (!programs) {
        qCInfo(lcPlayer) << "no guide for the channel:" << programs.error().message;
        return;
      }
      m_livePrograms = *programs;
      updateProgram();
    });
  }

  void PlayerModel::updateProgram() {
    if (m_liveChannel.isEmpty()) return;
    const QDateTime at = now();
    std::optional<api::LiveTvProgram> on;
    for (const api::LiveTvProgram& p : std::as_const(m_livePrograms))
      if (p.isOnAt(at)) on = p;
    if (!on) {
      if (const api::LiveTvChannel* c = liveChannel(); c && c->currentProgram && c->currentProgram->isOnAt(at))
        on = c->currentProgram;
    }
    // The guide ran out: the next hours.
    const bool ranOut = std::none_of(m_livePrograms.cbegin(), m_livePrograms.cend(),
                                     [&](const api::LiveTvProgram& p) { return p.end > at; });
    // The guide ran out, or the last request failed or came back empty: ask
    // again, at most once a minute.
    if (ranOut && (!m_programsTriedAt.isValid() || m_programsTriedAt.secsTo(at) >= 60)) loadLivePrograms();
    m_program = on;
    Q_EMIT liveInfoChanged();
  }

  void PlayerModel::changeChannel(int step) {
    if (step == 0 || !canChangeChannel()) return;
    qsizetype at = -1;
    for (qsizetype i = 0; i < m_channels.size(); ++i)
      if (m_channels[i].id == m_liveChannel) at = i;
    if (at < 0) return;
    const qsizetype n = m_channels.size();
    const qsizetype next = ((at + step) % n + n) % n;
    const QString target = m_channels[next].id;
    // The header shows the new channel at once, while it tunes in.
    m_liveChannel = target;
    m_livePrograms.clear();
    m_programsTriedAt = {};
    m_program.reset();
    updateProgram();
    loadLivePrograms();
    play(target, 0);
  }

  void PlayerModel::setPlayList(const QStringList& itemIds) {
    m_playList = itemIds;
    // Read again for the next item that opens.
    m_queueItem.clear();
  }

  void PlayerModel::playEpisode(const QString& itemId) {
    if (itemId.isEmpty() || inGroup()) return;
    play(itemId, 0);
  }

  void PlayerModel::step(bool forward) {
    if (!m_current) return;
    const QString target = forward ? m_nextId : m_previousId;
    if (!target.isEmpty()) play(target, 0);
  }

  void PlayerModel::beginFile(core::MediaEpoch epoch) {
    m_epoch = epoch;
    m_current = std::exchange(m_pending, std::nullopt);
    const api::MediaSource& source = m_current->source;
    const auto& request = m_current->request;
    const std::optional<int> audio =
        request.audioStreamIndex ? request.audioStreamIndex : source.defaultAudioStreamIndex;
    const std::optional<int> subtitle = request.subtitleStreamIndex
                                            ? request.subtitleStreamIndex
                                            : source.defaultSubtitleStreamIndex;
    m_reporter.begin(epoch, m_current->stream, audio, subtitle);
    m_tracks.begin(epoch, source, m_current->stream, audio, subtitle);
    m_skipper.begin(epoch, m_segmentsItem == request.itemId ? m_segments
                                                            : QList<api::MediaSegment>{});
    // Delays belong to the file: a new one starts in sync.
    setSubtitleDelay(0);
    setAudioDelay(0);
    // The music may have left the player without the filters.
    if (m_player) applyAudioFilters();
    chooseTrickplay();
    if (m_current->stream.isLive) beginLive(request.itemId);
    else endLive();
    Q_EMIT tracksChanged();
  }

  void PlayerModel::reopen(const playback::command::Reopen& command) {
    if (!m_current) return;
    session::PlaybackLauncher::Request request = m_current->request;
    request.startTicks = m_snapshot.position.ticks();
    request.mediaSourceId = m_current->source.id;
    request.audioStreamIndex = command.audioStreamIndex;
    request.subtitleStreamIndex = command.subtitleStreamIndex;
    request.startPaused = paused();
    m_runtime.launcher().open(request);
  }

  bool PlayerModel::belongsToPlayer(const core::SessionSnapshot& snapshot) const {
    // Idle: nothing is open. An ended session no longer names its file; it
    // is ours only if we were showing one.
    if (!snapshot.media.isValid()) return snapshot.phase == PlaybackPhase::Idle || m_current.has_value();
    if (m_epoch && snapshot.media == *m_epoch) return true;
    // A file this player asked for, opening now.
    return m_pending && snapshot.media != m_snapshot.media &&
           snapshot.item.value() == m_pending->request.itemId.toStdString();
  }

  void PlayerModel::releaseFile(const core::SessionSnapshot& snapshot) {
    // The reporter ends the replaced file's report (Stopped, at its last
    // position) when it sees another file.
    m_reporter.snapshotChanged(snapshot);
    m_epoch.reset();
    m_current.reset();
    // Switching channels keeps the list; the next channel begins its own.
    if (!m_pending || !m_pending->stream.isLive) endLive();
    const bool hadQueue = hasNext() || hasPrevious() || !m_episodes.isEmpty();
    m_nextId.clear();
    m_previousId.clear();
    m_episodes.clear();
    if (hadQueue) Q_EMIT queueChanged();
    // What stays true while someone else plays: the group, the personal rate.
    core::SessionSnapshot idle;
    idle.revision = snapshot.revision;
    idle.group = snapshot.group;
    idle.personalRate = snapshot.personalRate;
    core::SessionSnapshot before = m_snapshot;
    before.revision = idle.revision;
    if (before == idle) return;
    m_snapshot = idle;
    if (!m_segment.isEmpty()) {
      m_segment.clear();
      Q_EMIT segmentChanged();
    }
    Q_EMIT positionChanged();
    Q_EMIT stateChanged();
  }

  void PlayerModel::onSnapshot(const core::SessionSnapshot& snapshot) {
    if (!belongsToPlayer(snapshot)) {
      releaseFile(snapshot);
      return;
    }
    // Stopped from elsewhere (a group, a remote, an error): the desktop's
    // rate comes back, unless the next file is waiting for the display.
    if ((snapshot.phase == PlaybackPhase::Idle || snapshot.phase == PlaybackPhase::Failed) && !m_waitingDisplay)
      restoreDisplay();
    const bool positionOnly = [&] {
      core::SessionSnapshot copy = snapshot;
      copy.position = m_snapshot.position;
      copy.revision = m_snapshot.revision;
      return copy == m_snapshot;
    }();
    const bool newFile = snapshot.media != m_snapshot.media;
    const bool justEnded = snapshot.phase == PlaybackPhase::Ended &&
                           (newFile || m_snapshot.phase != PlaybackPhase::Ended);
    m_snapshot = snapshot;
    // The room's seek arrived (the position is where we asked), or it is
    // not coming: the position is the player's again.
    if (m_groupSeek && (newFile || !inGroup() || m_groupSeekAge.elapsed() >= GroupSeekPatienceMs ||
                        std::abs(snapshot.position.seconds() - *m_groupSeek) < 1.0))
      m_groupSeek.reset();

    // Stopped or ended: no more guide polling, unless a channel is opening.
    const bool terminal = snapshot.phase == PlaybackPhase::Idle || snapshot.phase == PlaybackPhase::Ended;
    if (terminal && !(m_pending && m_pending->stream.isLive)) endLive();

    if (newFile && m_pending &&
        snapshot.item.value() == m_pending->request.itemId.toStdString())
      beginFile(snapshot.media);
    if (snapshot.phase == PlaybackPhase::Playing || snapshot.phase == PlaybackPhase::Paused) {
      checkFrameRate();
      checkTracks();
    }

    m_reporter.snapshotChanged(snapshot);
    m_tracks.snapshotChanged(snapshot);
    m_skipper.snapshotChanged(snapshot);

    const auto current = m_skipper.current();
    const QString segment = current ? current->type : QString();
    if (segment != m_segment) {
      m_segment = segment;
      Q_EMIT segmentChanged();
    }
    Q_EMIT positionChanged();
    if (!positionOnly) Q_EMIT stateChanged();

    // The next episode follows; a group's server moves its own queue. The
    // ended session no longer names its file: the one begun last ended.
    if (justEnded && m_autoNext && !inGroup()) step(true);
  }

  QVariantList PlayerModel::tracks(TrackKind kind) const {
    QVariantList list;
    for (const playback::TrackInfo& track : m_tracks.table().tracks(kind)) {
      QVariantMap entry;
      entry.insert(QStringLiteral("index"), track.streamIndex);
      entry.insert(QStringLiteral("title"), track.title);
      entry.insert(QStringLiteral("name"), trackName(track.name));
      entry.insert(QStringLiteral("language"), track.language);
      entry.insert(QStringLiteral("languageName"), languageName(track.language));
      entry.insert(QStringLiteral("channels"), channelLayout(track.channels));
      entry.insert(QStringLiteral("codec"), track.codec);
      entry.insert(QStringLiteral("isDefault"), track.isDefault);
      entry.insert(QStringLiteral("isForced"), track.isForced);
      entry.insert(QStringLiteral("isExternal"), track.isExternal);
      entry.insert(QStringLiteral("isHearingImpaired"), track.isHearingImpaired);
      list.append(entry);
    }
    return list;
  }

} // namespace jfd::ui
