#include "MpvPlayer.h"
#include "MpvVideoItem.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGRendererInterface>

#include <cstdio>
#include <functional>
#include <memory>

using jfd::media::MpvPlayer;
using jfd::media::MpvVideoItem;

namespace {

int failures = 0;

void check(bool condition, const char* what)
{
  std::printf("%s %s\n", condition ? "ok  " : "FAIL", what);
  if (!condition)
    ++failures;
}

bool waitFor(const std::function<bool()>& condition, int timeoutMs)
{
  QElapsedTimer timer;
  timer.start();
  while (!condition())
  {
    if (timer.elapsed() > timeoutMs)
      return false;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  }
  return true;
}

void pause(int ms)
{
  waitFor([] { return false; }, ms);
}

}

// The simple picture in picture: the video leaves the Qt window for mpv's
// own window on the same core (vo libmpv -> gpu-next) and comes back (vo
// gpu-next -> libmpv, a new render context), the steps of
// PlayerModel::openMpvPipWindow and closeMpvPipWindow. The file keeps
// playing throughout and the Qt window shows the video again afterwards.
int main(int argc, char* argv[])
{
  QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
  QGuiApplication app(argc, argv);

  MpvPlayer::Options options;
  options.hwdec = QStringLiteral("no");
  options.audioOutput = QStringLiteral("null");
  options.loopFile = true;
  // Xvfb has only Mesa's software OpenGL, which mpv's own window refuses
  // without this.
  options.extra.append({QByteArrayLiteral("gpu-sw"), QByteArrayLiteral("yes")});
  auto player = std::make_unique<MpvPlayer>(options);
  check(player->isValid(), "mpv core starts");
  if (!player->isValid())
    return 1;

  QQuickWindow window;
  window.resize(320, 180);
  window.setColor(Qt::black);
  window.show();
  QPointer<MpvVideoItem> video;
  bool ready = false;
  QString error;
  const auto attach = [&] {
    ready = false;
    error.clear();
    auto* item = new MpvVideoItem(window.contentItem());
    item->setSize(window.size());
    item->setPlayer(player.get());
    QObject::connect(item, &MpvVideoItem::renderContextReady, &window, [&] { ready = true; }, Qt::QueuedConnection);
    QObject::connect(item, &MpvVideoItem::renderError, &window, [&](const QString& e) { error = e; },
                     Qt::QueuedConnection);
    video = item;
  };
  const auto isBlue = [&] {
    const QImage image = window.grabWindow().convertToFormat(QImage::Format_RGB32);
    const QColor c = image.pixelColor(image.width() / 2, image.height() / 4);
    return c.blueF() > 0.7 && c.redF() < 0.3 && c.greenF() < 0.3;
  };
  QStringList messages;
  QObject::connect(player.get(), &MpvPlayer::clientMessage, &app,
                   [&](const QStringList& arguments) { messages.append(arguments.join(QLatin1Char(' '))); });

  attach();
  check(waitFor([&] { return ready || !error.isEmpty(); }, 20000) && error.isEmpty(), "render context");
  bool firstFrame = false;
  QObject::connect(player.get(), &MpvPlayer::firstFrame, &app, [&] { firstFrame = true; });
  player->load(QStringLiteral("av://lavfi:color=c=0x0000ff:s=320x180:r=30"));
  check(waitFor([&] { return firstFrame; }, 20000), "first frame");
  pause(500);
  check(isBlue(), "video shows in the Qt window");

  // The keys PlayerModel binds in mpv's window reach the application.
  player->commandAsync({"keybind", "SPACE", "script-message jfd-pip pause"});
  player->commandAsync({"keybind", "CLOSE_WIN", "script-message jfd-pip back"});
  const int holdMs = qEnvironmentVariableIntValue("JFD_PIP_TEST_HOLD_MS");
  for (int round = 1; round <= 3; ++round)
  {
    std::printf("     round %d\n", round);
    // Into mpv's window.
    player->setStringProperty("vid", "no");
    delete video.data();
    player->setProperties({{"title", "pip-mpv-window-test"}, {"ontop", "yes"}, {"border", "no"},
                           {"autofit", "480x270"}, {"geometry", "-24-24"}, {"input-vo-keyboard", "yes"}});
    // mpv's own output only once the render API one has ended: the render
    // context freed while that still ran would make mpv kill the next output.
    check(waitFor([&] { return player->currentVo().isEmpty(); }, 5000), "the render API output ends");
    player->setStringProperty("vo", "gpu-next,gpu");
    player->setStringProperty("vid", "auto");
    const bool opened = waitFor([&] { return player->currentVo().startsWith(QLatin1String("gpu")); }, 5000);
    std::printf("     current-vo %s\n", qPrintable(player->currentVo()));
    check(opened, "mpv opens its own window on the same core");
    const double before = player->position();
    pause(1500);
    check(player->position() > before, "playback goes on in mpv's window");
    pause(holdMs);
    messages.clear();
    player->commandAsync({"keypress", "SPACE"});
    player->commandAsync({"keypress", "CLOSE_WIN"});
    check(waitFor([&] { return messages.size() >= 2; }, 3000) &&
              messages == QStringList{QStringLiteral("jfd-pip pause"), QStringLiteral("jfd-pip back")},
          "space and closing the window reach the application");
    messages.clear();

    // Back to the Qt window.
    player->setStringProperty("vid", "no");
    player->setStringProperty("vo", "libmpv");
    player->setStringProperty("input-vo-keyboard", "no");
    check(waitFor([&] { return player->currentVo().isEmpty(); }, 5000), "mpv's window closes");
    attach();
    const bool created = waitFor([&] { return ready || !error.isEmpty(); }, 10000);
    player->setStringProperty("vid", "auto");
    check(created && error.isEmpty(), "render context again in the Qt window");
    const double back = player->position();
    pause(1500);
    check(isBlue(), "video shows in the Qt window again");
    check(player->position() > back, "playback goes on after coming back");
  }
  check(messages.isEmpty(), "no stray messages from mpv's window");
  check(player->property("core-idle").isValid(), "the core is still alive");
  return failures ? 1 : 0;
}
