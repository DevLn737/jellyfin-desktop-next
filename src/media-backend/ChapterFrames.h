#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <memory>

namespace jfd::media {

// One frame of a video as a JPEG: `source` is what mpv opens (a file, a
// static stream URL), `seconds` where to look. mpv seeks to the nearest
// keyframe there (no exact seek), so over the network it reads about one
// keyframe's worth of the file, never the whole. Blocks; meant for a worker
// thread. `cancelled` is polled while mpv works. Writes `outFile` only on
// success.
struct FrameGrab
{
  QString source;
  double seconds = 0;
  int width = 480;
  QString outFile;
  // How long one frame may take before it is given up.
  int timeoutMs = 30000;
};
bool grabFrame(const FrameGrab& grab, const std::atomic<bool>& cancelled, QString* error = nullptr);

// Chapter pictures made from the video itself, for files whose server has
// neither chapter images nor trickplay. One frame per chapter, a little after
// its start, taken by a headless mpv on a worker thread one at a time, and
// kept on disk under `cacheDir` (by item key, so the next time is instant).
// Frames arrive one by one through frameReady.
class ChapterFrames : public QObject
{
  Q_OBJECT

public:
  explicit ChapterFrames(QString cacheDir, QObject* parent = nullptr);
  ~ChapterFrames() override;

  struct Chapter
  {
    int index = 0;
    double start = 0;
    // Where the next chapter starts, or the file's end; 0 when unknown.
    double end = 0;
  };

  // Frames for `chapters` of the file `key` names (stable for the same
  // file), read from `source`. Cached frames come first, at once; the rest
  // follow in the order given; with no `source`, only the cached ones. A
  // request for another key cancels the one
  // before it; the same key again does nothing while it runs.
  void request(const QString& key, const QString& source, const QList<Chapter>& chapters);
  void cancel();
  // The cached frame of a chapter, or "" when it has none yet.
  QString cachedFile(const QString& key, double start) const;
  // Where in the chapter the frame is taken: past an opening fade, well
  // inside short chapters.
  static double pickTime(const Chapter& chapter);
  // Removes item folders unused for `maxAgeDays`, then the oldest beyond
  // `maxItems`.
  void prune(int maxAgeDays = 30, int maxItems = 400);

  void setWidth(int width) { m_width = width; }
  void setTimeoutMs(int ms) { m_timeoutMs = ms; }

Q_SIGNALS:
  // `file` is a local path to a JPEG.
  void frameReady(const QString& key, int index, const QString& file);
  // The source could not be read: no more frames for this key.
  void failed(const QString& key, const QString& error);

private:
  QString folder(const QString& key) const;

  QString m_cacheDir;
  int m_width = 480;
  int m_timeoutMs = 30000;
  QThreadPool m_pool;
  QString m_runningKey;
  std::shared_ptr<std::atomic<bool>> m_cancel;
  // Keys whose source failed this run: not tried again.
  QList<QString> m_failedKeys;
};

}
