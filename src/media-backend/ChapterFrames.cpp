#include "ChapterFrames.h"

#include "MpvHandle.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QRunnable>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>

namespace jfd::media {

namespace {
QString seconds3(double seconds)
{
  return QString::number(std::max(0.0, seconds), 'f', 3);
}

QString frameName(double start)
{
  return QString::number(std::llround(std::max(0.0, start) * 1000)) + QStringLiteral(".jpg");
}
}

bool grabFrame(const FrameGrab& grab, const std::atomic<bool>& cancelled, QString* error)
{
  const auto fail = [error](const QString& message) {
    if (error)
      *error = message;
    return false;
  };
  QTemporaryDir out;
  if (!out.isValid())
    return fail(QStringLiteral("no temporary folder"));

  MpvHandle mpv = createMpv();
  if (!mpv)
    return fail(QStringLiteral("mpv_create failed"));
  mpv_handle* handle = mpv.get();
  const QByteArray dir = QDir::toNativeSeparators(out.path()).toUtf8();
  const QByteArray start = seconds3(grab.seconds).toUtf8();
  const QByteArray scale = QStringLiteral("scale=%1:-2").arg(std::max(16, grab.width)).toUtf8();
  // A frame, not playback: no audio, no subtitles, no window, the nearest
  // keyframe (an exact seek would read the whole GOP), no read-ahead.
  const std::pair<const char*, const char*> options[] = {
      {"config", "no"},
      {"terminal", "no"},
      {"msg-level", "all=error"},
      {"load-scripts", "no"},
      {"ytdl", "no"},
      {"idle", "yes"},
      {"vo", "image"},
      {"vo-image-format", "jpg"},
      {"vo-image-jpeg-quality", "85"},
      {"vo-image-outdir", dir.constData()},
      {"ao", "null"},
      {"aid", "no"},
      {"sid", "no"},
      {"hwdec", "no"},
      {"untimed", "yes"},
      {"frames", "1"},
      {"hr-seek", "no"},
      {"start", start.constData()},
      {"vf", scale.constData()},
      {"cache", "no"},
      {"demuxer-readahead-secs", "0"},
      {"demuxer-max-bytes", "4MiB"},
      {"network-timeout", "20"},
  };
  for (const auto& [name, value] : options)
    mpv_set_option_string(handle, name, value);
  if (mpv_initialize(handle) < 0)
    return fail(QStringLiteral("mpv_initialize failed"));

  const QByteArray source = grab.source.toUtf8();
  const char* command[] = {"loadfile", source.constData(), nullptr};
  if (mpv_command(handle, command) < 0)
    return fail(QStringLiteral("loadfile failed"));

  QDeadlineTimer deadline(grab.timeoutMs);
  bool ended = false;
  int reason = MPV_END_FILE_REASON_ERROR;
  while (!ended)
  {
    if (cancelled.load())
      return fail(QStringLiteral("cancelled"));
    if (deadline.hasExpired())
      return fail(QStringLiteral("timed out"));
    mpv_event* event = mpv_wait_event(handle, 0.1);
    if (event->event_id == MPV_EVENT_END_FILE)
    {
      ended = true;
      const auto* end = static_cast<mpv_event_end_file*>(event->data);
      reason = end->reason;
      if (end->reason == MPV_END_FILE_REASON_ERROR)
        return fail(QString::fromUtf8(mpv_error_string(end->error)));
    }
    else if (event->event_id == MPV_EVENT_SHUTDOWN)
    {
      ended = true;
    }
  }
  // The VO writes its frame before the file ends; stopping the core makes
  // sure it is flushed and closed.
  mpv.reset();

  const QStringList written = QDir(out.path()).entryList({QStringLiteral("*.jpg")}, QDir::Files, QDir::Name);
  if (written.isEmpty())
    return fail(QStringLiteral("no frame (end reason %1)").arg(reason));
  QDir().mkpath(QFileInfo(grab.outFile).absolutePath());
  const QString part = grab.outFile + QStringLiteral(".part");
  QFile::remove(part);
  if (!QFile::copy(QDir(out.path()).filePath(written.first()), part))
    return fail(QStringLiteral("cannot write %1").arg(part));
  QFile::remove(grab.outFile);
  if (!QFile::rename(part, grab.outFile))
  {
    QFile::remove(part);
    return fail(QStringLiteral("cannot write %1").arg(grab.outFile));
  }
  return true;
}

ChapterFrames::ChapterFrames(QString cacheDir, QObject* parent)
  : QObject(parent), m_cacheDir(std::move(cacheDir))
{
  m_pool.setMaxThreadCount(1);
}

ChapterFrames::~ChapterFrames()
{
  cancel();
  m_pool.waitForDone();
}

QString ChapterFrames::folder(const QString& key) const
{
  const QByteArray hash = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1).toHex().left(20);
  return m_cacheDir + QLatin1Char('/') + QString::fromLatin1(hash);
}

QString ChapterFrames::cachedFile(const QString& key, double start) const
{
  const QString path = folder(key) + QLatin1Char('/') + frameName(start);
  return QFileInfo(path).size() > 0 ? path : QString();
}

double ChapterFrames::pickTime(const Chapter& chapter)
{
  // A few seconds in: chapters often open on black or a fade. In a short
  // chapter, a fifth of the way in.
  double offset = 5.0;
  if (chapter.end > chapter.start)
    offset = std::min(offset, (chapter.end - chapter.start) / 5.0);
  return chapter.start + offset;
}

void ChapterFrames::cancel()
{
  if (m_cancel)
    m_cancel->store(true);
  m_cancel.reset();
  m_runningKey.clear();
}

void ChapterFrames::request(const QString& key, const QString& source, const QList<Chapter>& chapters)
{
  if (key.isEmpty() || chapters.isEmpty())
    return;
  if (key == m_runningKey)
    return;
  cancel();

  QList<Chapter> missing;
  for (const Chapter& chapter : chapters)
  {
    const QString cached = cachedFile(key, chapter.start);
    if (!cached.isEmpty())
      Q_EMIT frameReady(key, chapter.index, cached);
    else
      missing.append(chapter);
  }
  // Without a source only what is cached shows.
  if (missing.isEmpty() || source.isEmpty() || m_failedKeys.contains(key))
    return;
  // Marks the folder as used, for prune.
  const QString dir = folder(key);
  QDir().mkpath(dir);
  {
    // Rewriting a file in it updates the folder's time.
    const QString used = dir + QStringLiteral("/used");
    QFile::remove(used);
    QFile mark(used);
    if (mark.open(QIODevice::WriteOnly))
      mark.close();
  }

  auto cancelled = std::make_shared<std::atomic<bool>>(false);
  m_cancel = cancelled;
  m_runningKey = key;
  // The pool is drained before this object goes, so it outlives the job;
  // replies queued to it after that are dropped by Qt.
  ChapterFrames* self = this;
  const int width = m_width;
  const int timeoutMs = m_timeoutMs;
  m_pool.start([self, cancelled, key, source, missing, dir, width, timeoutMs] {
    int done = 0;
    for (const Chapter& chapter : missing)
    {
      if (cancelled->load())
        return;
      FrameGrab grab;
      grab.source = source;
      grab.seconds = pickTime(chapter);
      grab.width = width;
      grab.timeoutMs = timeoutMs;
      grab.outFile = dir + QLatin1Char('/') + frameName(chapter.start);
      QString error;
      if (grabFrame(grab, *cancelled, &error))
      {
        ++done;
        const QString file = grab.outFile;
        const int index = chapter.index;
        QMetaObject::invokeMethod(
            self, [self, key, index, file] { Q_EMIT self->frameReady(key, index, file); }, Qt::QueuedConnection);
        continue;
      }
      if (cancelled->load())
        return;
      // The first frame fails: the source cannot be read (refused, not a
      // video, unreachable). Later ones may fail past the end; go on.
      if (done == 0)
      {
        QMetaObject::invokeMethod(self, [self, key, error, cancelled] {
          self->m_failedKeys.append(key);
          if (self->m_cancel == cancelled)
          {
            self->m_cancel.reset();
            self->m_runningKey.clear();
          }
          Q_EMIT self->failed(key, error);
        }, Qt::QueuedConnection);
        return;
      }
    }
    QMetaObject::invokeMethod(self, [self, cancelled] {
      if (self->m_cancel == cancelled)
      {
        self->m_cancel.reset();
        self->m_runningKey.clear();
      }
    }, Qt::QueuedConnection);
  });
}

void ChapterFrames::prune(int maxAgeDays, int maxItems)
{
  QDir root(m_cacheDir);
  if (!root.exists())
    return;
  QFileInfoList items = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Time);
  const QDateTime oldest = QDateTime::currentDateTime().addDays(-maxAgeDays);
  for (qsizetype i = 0; i < items.size(); ++i)
  {
    if (i >= maxItems || items[i].lastModified() < oldest)
      QDir(items[i].absoluteFilePath()).removeRecursively();
  }
}

}
