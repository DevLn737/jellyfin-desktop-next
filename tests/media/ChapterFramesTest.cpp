#include <doctest/doctest.h>

#include "ChapterFrames.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QImageReader>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <atomic>
#include <functional>

using jfd::media::ChapterFrames;
using jfd::media::FrameGrab;
using jfd::media::grabFrame;

namespace {

  // A generated clip: no files and no network. lavfi cannot seek, so every
  // frame is its first one; seeking is mpv's own.
  constexpr const char* Clip = "av://lavfi:testsrc=size=640x360:rate=25:duration=30";

  bool waitFor(const std::function<bool()>& done, int ms = 30000)
  {
    QDeadlineTimer deadline(ms);
    while (!done() && !deadline.hasExpired())
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
  }

}

TEST_CASE("A frame of the video is written as a JPEG of the asked width")
{
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  FrameGrab grab;
  grab.source = QString::fromLatin1(Clip);
  grab.seconds = 2;
  grab.width = 320;
  grab.outFile = dir.filePath(QStringLiteral("frame.jpg"));
  std::atomic<bool> cancelled {false};
  QString error;
  REQUIRE_MESSAGE(grabFrame(grab, cancelled, &error), error.toStdString());
  QImageReader reader(grab.outFile);
  CHECK(reader.format() == QByteArray("jpeg"));
  CHECK(reader.size() == QSize(320, 180));
}

TEST_CASE("A source that cannot be read writes nothing")
{
  QTemporaryDir dir;
  FrameGrab grab;
  grab.source = dir.filePath(QStringLiteral("missing.mkv"));
  grab.outFile = dir.filePath(QStringLiteral("frame.jpg"));
  std::atomic<bool> cancelled {false};
  QString error;
  CHECK_FALSE(grabFrame(grab, cancelled, &error));
  CHECK_FALSE(error.isEmpty());
  CHECK_FALSE(QFileInfo::exists(grab.outFile));

  std::atomic<bool> stop {true};
  grab.source = QString::fromLatin1(Clip);
  CHECK_FALSE(grabFrame(grab, stop, &error));
  CHECK(error == QStringLiteral("cancelled"));
}

TEST_CASE("Chapter frames are taken one by one, then come from the cache")
{
  QTemporaryDir dir;
  const QList<ChapterFrames::Chapter> chapters {{1, 0, 10}, {2, 10, 20}};
  {
    ChapterFrames frames(dir.path());
    frames.setWidth(160);
    QSignalSpy ready(&frames, &ChapterFrames::frameReady);
    frames.request(QStringLiteral("item/src"), QString::fromLatin1(Clip), chapters);
    REQUIRE(waitFor([&] { return ready.size() == 2; }));
    CHECK(ready[0][1].toInt() == 1);
    CHECK(ready[1][1].toInt() == 2);
    CHECK(QFileInfo(ready[1][2].toString()).size() > 0);
    CHECK(frames.cachedFile(QStringLiteral("item/src"), 10) == ready[1][2].toString());
  }
  // Another run: at once, from the disk, without mpv.
  ChapterFrames again(dir.path());
  QSignalSpy ready(&again, &ChapterFrames::frameReady);
  again.request(QStringLiteral("item/src"), QStringLiteral("/nonexistent/never-read.mkv"), chapters);
  CHECK(ready.size() == 2);
}

TEST_CASE("A source that fails is reported once and not tried again")
{
  QTemporaryDir dir;
  ChapterFrames frames(dir.path());
  QSignalSpy failed(&frames, &ChapterFrames::failed);
  QSignalSpy ready(&frames, &ChapterFrames::frameReady);
  const QList<ChapterFrames::Chapter> chapters {{0, 0, 10}, {1, 10, 20}};
  frames.request(QStringLiteral("bad"), dir.filePath(QStringLiteral("missing.mkv")), chapters);
  REQUIRE(waitFor([&] { return failed.size() == 1; }));
  frames.request(QStringLiteral("bad"), dir.filePath(QStringLiteral("missing.mkv")), chapters);
  QCoreApplication::processEvents();
  CHECK(failed.size() == 1);
  CHECK(ready.isEmpty());
}

TEST_CASE("The frame is taken a little into the chapter")
{
  CHECK(ChapterFrames::pickTime({0, 100, 400}) == doctest::Approx(105));
  CHECK(ChapterFrames::pickTime({0, 100, 110}) == doctest::Approx(102));
  CHECK(ChapterFrames::pickTime({0, 100, 0}) == doctest::Approx(105));
}
