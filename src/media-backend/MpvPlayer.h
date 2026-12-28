#pragma once

#include "MpvHandle.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QPair>
#include <QStringList>
#include <QObject>
#include <QString>
#include <QVariant>

#include <cstdint>
#include <functional>

namespace jfd::media {

// Owns the mpv core and is its only client-event consumer. Lives on the GUI
// thread; mpv wakes it through a queued call.
class MpvPlayer : public QObject
{
  Q_OBJECT
  Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged)
  Q_PROPERTY(double position READ position NOTIFY positionChanged)
  Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
  Q_PROPERTY(QString hwdecCurrent READ hwdecCurrent NOTIFY hwdecCurrentChanged)
  Q_PROPERTY(QString title READ title NOTIFY titleChanged)
  Q_PROPERTY(double cachedSeconds READ cachedSeconds NOTIFY cachedSecondsChanged)

public:
  struct Options
  {
    QString hwdec = QStringLiteral("auto-safe");
    QString audioOutput; // empty: mpv default
    bool loopFile = false;
    // Any other mpv options (name, value), applied last so they win.
    QList<QPair<QByteArray, QByteArray>> extra;
  };

  explicit MpvPlayer(const Options& options, QObject* parent = nullptr);
  ~MpvPlayer() override;

  bool isValid() const { return static_cast<bool>(m_mpv); }
  const MpvHandle& handle() const { return m_mpv; }

  Q_INVOKABLE void load(const QString& url);
  Q_INVOKABLE void seek(double seconds);
  Q_INVOKABLE void seekRelative(double seconds);
  Q_INVOKABLE void togglePause() { setPaused(!m_paused); }
  void setPaused(bool paused);
  // Sets a numeric mpv property without waiting (sub-delay, audio-delay).
  void setDoubleProperty(const char* name, double value);
  // Sets an mpv property from its string form without waiting (hwdec).
  void setStringProperty(const char* name, const QByteArray& value);
  // Sets each property from its string form, skipping ones this libmpv
  // does not have (newer options on an older system libmpv).
  void setProperties(const QList<QPair<QByteArray, QByteArray>>& properties);
  // Runs an mpv command without waiting (keybind for mpv's own window).
  void commandAsync(const QList<QByteArray>& arguments);
  // Stops playback; the core stays alive until destruction.
  void stop();
  // The frame on screen with its subtitles, as a PNG or JPEG by the
  // file's extension (asynchronous; a failure only reaches the log).
  void screenshotToFile(const QString& path);

  struct AudioDevice
  {
    QString name;        // mpv's audio-device value
    QString description; // for people
  };
  // The outputs mpv can play on, "auto" (the system's default) first. Starts
  // a short-lived core of its own, so it works before any player exists.
  static QList<AudioDevice> listAudioDevices();

  bool paused() const { return m_paused; }
  double position() const { return m_position; }
  double duration() const { return m_duration; }
  QString hwdecCurrent() const { return m_hwdecCurrent; }
  QString title() const { return m_title; }
  double avsync() const { return m_avsync; }
  // How far ahead of the position the file is already read, in seconds
  // (mpv's demuxer-cache-duration); 0 when mpv does not say. Changes of
  // less than a quarter second are not announced.
  double cachedSeconds() const { return m_cachedSeconds; }
  // The video output in use ("libmpv", "gpu-next"), empty while there is
  // none (no video, or between two outputs).
  QString currentVo() const { return m_currentVo; }

  // Reads any mpv property synchronously (diagnostics only).
  QVariant property(const char* name) const;

  // Diagnostics values kept up by mpv instead of read on demand: watch()
  // observes the named properties (each read once now, so the first view
  // is complete) and watched() answers from the last values mpv sent, so a
  // view that polls them (the stats overlay, once a second) never waits
  // for the core. unwatchAll() stops observing when the view closes.
  void watch(const QList<QByteArray>& names);
  void unwatchAll();
  bool watching() const { return !m_watched.isEmpty(); }
  // Invalid for a property not watched or that mpv does not have now.
  QVariant watched(const char* name) const;

  // Sees every mpv event after this object has handled it, then an
  // MPV_EVENT_NONE once the queue is drained. For the core::MediaBackend
  // adapter, which owns the command replies, hooks and properties it
  // registered with a nonzero reply_userdata.
  using EventListener = std::function<void(const mpv_event&)>;
  void setEventListener(EventListener listener) { m_listener = std::move(listener); }
  // Registers an mpv hook for the listener, once per core: libmpv cannot
  // remove a hook, so a second adapter on this player reuses the first
  // registration instead of holding every file twice. The listener must
  // continue each hook event; without a listener the player continues it,
  // so a file is never held by a hook nobody handles.
  void addHook(const char* name, std::uint64_t userdata, int priority = 0);

Q_SIGNALS:
  void pausedChanged();
  void positionChanged();
  void durationChanged();
  void hwdecCurrentChanged();
  void titleChanged();
  void cachedSecondsChanged();
  void currentVoChanged();
  // Time from loadfile to the first playback-restart (first frame ready).
  void firstFrame(double milliseconds);
  // Time from a seek command to its playback-restart.
  void seekCompleted(double milliseconds);
  void endOfFile(QString reason);
  // A "script-message" sent to all mpv clients, for example over mpv's IPC
  // server (input-ipc-server) by the measurement harness.
  void clientMessage(QStringList arguments);
  void error(QString message);

private:
  void drainEvents();
  void handleProperty(std::uint64_t id, const mpv_event_property& property);
  void command(std::initializer_list<const char*> arguments);

  MpvHandle m_mpv;
  EventListener m_listener;
  // Watched properties by name, in observation order (their reply ids).
  QList<QByteArray> m_watchedNames;
  QHash<QByteArray, QVariant> m_watched;
  QList<QPair<QByteArray, std::uint64_t>> m_hooks;
  bool m_paused = false;
  double m_position = 0;
  double m_duration = 0;
  double m_avsync = 0;
  double m_cachedSeconds = 0;
  QString m_hwdecCurrent;
  QString m_currentVo;
  QString m_title;
  QElapsedTimer m_loadTimer;
  QElapsedTimer m_seekTimer;
  bool m_awaitingFirstFrame = false;
  bool m_awaitingSeek = false;
};

}
