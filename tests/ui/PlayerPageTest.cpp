#include "../support/DoctestQt.h"
#include "../support/FakeServer.h"
#include "../support/VirtualBackend.h"

#include <jfd/api/DeviceProfile.h>
#include <jfd/api/JellyfinClient.h>
#include <jfd/api/SessionSocket.h>
#include <jfd/playback/StreamPlan.h>
#include <jfd/session/GroupModel.h>
#include <jfd/session/SessionRuntime.h>
#include <jfd/ui/GroupSession.h>
#include <jfd/ui/InputMode.h>
#include <jfd/ui/InputRouter.h>
#include <jfd/ui/Navigator.h>
#include <jfd/ui/PlayerModel.h>
#include <jfd/ui/PlayerSession.h>

#include <ChapterFrames.h>

#include <QDateTime>
#include <QFont>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QQmlComponent>
#include <QStyleHints>
#include <QTest>
#include <QSignalSpy>
#include <QQmlEngine>
#include <QQuickItem>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>

#include <cmath>
#include <algorithm>
#include <functional>
#include <memory>

Q_IMPORT_QML_PLUGIN(Jfd_Ui_ThemePlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ControlsPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ShellPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_GroupPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_PlayerPlugin)

// The player page on the session runtime with a virtual backend: no server
// and no mpv. The stream a server would resolve is handed in directly.

using namespace jfd;
using jfd::test::waitFor;

namespace {

  QQuickItem* find(QQuickItem* root, const char* name) {
    if (root->objectName() == QLatin1String(name)) return root;
    for (QQuickItem* child : root->childItems())
      if (QQuickItem* found = find(child, name)) return found;
    return nullptr;
  }

  api::MediaStream stream(int index, const char* type, bool external = false) {
    api::MediaStream s;
    s.index = index;
    s.type = QString::fromLatin1(type);
    s.title = QStringLiteral("%1 %2").arg(s.type).arg(index);
    s.deliveryMethod = external ? QStringLiteral("External") : QString();
    s.isExternal = external;
    return s;
  }

  struct Fixture {
    api::JellyfinClient client{api::ClientIdentity{QStringLiteral("Tests"), QStringLiteral("0.0.1"),
                                                    QStringLiteral("CI"), QStringLiteral("jfd-player-page")}};
    api::SessionSocket socket{client};
    testing::VirtualBackend* backend = nullptr;
    std::unique_ptr<session::SessionRuntime> runtime;
    std::unique_ptr<session::GroupModel> group;
    std::unique_ptr<ui::PlayerModel> player;
    QQmlEngine engine;
    std::unique_ptr<QObject> object;
    QQuickWindow window;
    QQuickItem* page = nullptr;

    Fixture() {
      session::SessionRuntime::Settings settings;
      settings.deviceProfile = api::buildDeviceProfile({});
      runtime = std::make_unique<session::SessionRuntime>(
          client, socket,
          [this](const core::Clock& clock, session::SessionRuntime::Post post) {
            auto made = std::make_unique<testing::VirtualBackend>(clock, std::move(post));
            backend = made.get();
            return made;
          },
          settings);
      group = std::make_unique<session::GroupModel>(*runtime, client, socket);
      ui::GroupSession::setInstance(group.get());
      player = std::make_unique<ui::PlayerModel>(*runtime, client, nullptr);
      ui::PlayerSession::setInstance(player.get());

      QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Player/PlayerPage.qml")));
      object.reset(component.create());
      REQUIRE_MESSAGE(object != nullptr, component.errorString().toStdString());
      page = qobject_cast<QQuickItem*>(object.get());
      REQUIRE(page != nullptr);
      window.resize(1280, 720);
      page->setParentItem(window.contentItem());
      page->setSize(QSizeF(1280, 720));
      window.show();
    }

    // What the launcher emits once the server resolved the item, then the
    // intent it posts.
    void open(bool live = false, const QString& itemId = QStringLiteral("episode"),
              api::PlayMethod method = api::PlayMethod::DirectPlay, const QString& seriesId = {}) {
      session::PlaybackLauncher::Request request;
      request.itemId = itemId;
      api::MediaSource source;
      source.id = QStringLiteral("source");
      source.defaultAudioStreamIndex = 2;
      source.mediaStreams = {stream(0, "Subtitle", true), stream(1, "Video"), stream(2, "Audio"),
                             stream(3, "Audio"), stream(4, "Subtitle")};
      // Names as rips give them: a long dub list after a separator, and the
      // server's display title with the language and codec once more.
      api::MediaStream& dub = source.mediaStreams[3];
      dub.title = QStringLiteral("|Студия «Полный дубляж» / Александр Головчанский, Иван Петров, "
                                 "Мария Сидорова");
      dub.displayTitle = dub.title + QStringLiteral(" - Rus - AC3 - 5.1");
      dub.language = QStringLiteral("rus");
      dub.codec = QStringLiteral("ac3");
      dub.channels = 6;
      api::MediaStream& subs = source.mediaStreams[4];
      subs.title = QStringLiteral("full_old");
      subs.displayTitle = QStringLiteral("full_old - English - SUBRIP");
      subs.language = QStringLiteral("eng");
      subs.codec = QStringLiteral("subrip");
      api::PlaybackStream played;
      played.url = QUrl(QStringLiteral("https://srv/Videos/episode/stream"));
      played.method = method;
      if (method == api::PlayMethod::Transcode)
        source.transcodingUrl = QStringLiteral(
            "/videos/episode/master.m3u8?MediaSourceId=source&TranscodeReasons=VideoCodecNotSupported%2CSubtitleCodecNotSupported");
      played.itemId = request.itemId;
      played.mediaSourceId = source.id;
      if (live) {
        // A Live TV channel (PlaybackLauncher marks it from the source).
        played.isLive = true;
        played.liveStreamId = QStringLiteral("live-1");
        source.liveStreamId = played.liveStreamId;
        source.isInfiniteStream = true;
      }
      api::ExternalTrack subtitle;
      subtitle.streamIndex = 0;
      subtitle.url = QUrl(QStringLiteral("https://srv/Subtitles/0/Stream.srt"));
      played.externalSubtitles = {subtitle};
      api::Item item;
      item.id = request.itemId;
      if (!seriesId.isEmpty()) {
        item.type = QStringLiteral("Episode");
        item.seriesId = seriesId;
      }
      Q_EMIT runtime->launcher().resolved(request, item, source, played);
      core::MediaRequest media = playback::mediaRequest(played, false, core::MediaTicks(), std::nullopt, false);
      media.title = "Episode";
      runtime->post(core::intent::Open{media});
    }
  };

} // namespace

TEST_CASE("The player page plays, pauses, seeks and lists the file's tracks") {
  Fixture f;
  REQUIRE(find(f.page, "timeline") != nullptr);
  REQUIRE(find(f.page, "playPause") != nullptr);
  CHECK_FALSE(f.player->active());

  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  CHECK(f.player->title() == QStringLiteral("Episode"));
  CHECK(f.player->duration() == doctest::Approx(600.0));
  CHECK(f.player->audioTracks().size() == 2);
  CHECK(f.player->subtitleTracks().size() == 2);
  CHECK(f.player->audioIndex() == 2);
  CHECK(f.player->subtitleIndex() == -1);

  f.player->togglePause();
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));
  f.player->seek(300);
  REQUIRE(waitFor([&] { return f.player->position() > 299 && f.player->position() < 301; }, 2000));
  f.player->togglePause();
  REQUIRE(waitFor([&] { return !f.player->paused(); }, 2000));

  // The external subtitle is added on first selection, then selected.
  f.player->selectSubtitle(0);
  CHECK(f.player->subtitleIndex() == 0);
  REQUIRE(waitFor([&] { return f.backend->addedTracks.size() == 1; }, 2000));
  CHECK(f.backend->addedTracks.front().url == "https://srv/Subtitles/0/Stream.srt");
  f.player->selectSubtitle(-1);
  CHECK(f.player->subtitleIndex() == -1);

  f.player->stop();
  REQUIRE(waitFor([&] { return !f.player->active() || f.player->ended(); }, 2000));
}

TEST_CASE("Chapters mark the seek bar and name the part; one menu holds audio and subtitles") {
  // The item's chapters and an intro from 0 to 60 s.
  test::FakeServer server([](const test::HttpRequest& r) {
    const auto json = [](const char* body) { return test::HttpResponse{200, QByteArray(body), "application/json", 0}; };
    if (r.path == QStringLiteral("/Items/episode"))
      return json(R"({"Id": "episode", "Name": "Episode", "Chapters": [
        {"StartPositionTicks": 0, "Name": "Opening"},
        {"StartPositionTicks": 3000000000, "Name": "Part 1"},
        {"StartPositionTicks": 1800000000, "Name": "Middle", "ImageTag": "middle-tag"}]})");
    if (r.path == QStringLiteral("/MediaSegments/episode"))
      return json(R"({"Items": [{"Id": "s1", "ItemId": "episode", "Type": "Intro",
        "StartTicks": 0, "EndTicks": 600000000}]})");
    return test::HttpResponse{404, {}, {}, 0};
  });
  Fixture f;
  f.client.setServerUrl(server.url());
  f.client.setSession(QStringLiteral("token"), QStringLiteral("user"));
  // Frames of the first and last chapter, already on disk.
  QTemporaryDir frameCache;
  media::ChapterFrames frames(frameCache.path());
  {
    QSignalSpy taken(&frames, &media::ChapterFrames::frameReady);
    frames.request(QStringLiteral("episode/source"),
                   QStringLiteral("av://lavfi:testsrc=size=320x180:rate=25:duration=600"),
                   {{0, 0, 180}, {2, 300, 0}});
    REQUIRE(waitFor([&] { return taken.size() == 2; }, 30000));
  }
  f.player->setChapterFrames(&frames);
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading(); }, 5000));
  REQUIRE(waitFor([&] { return f.player->chapters().size() == 3; }, 5000));
  // In order of their start, whatever the server's order.
  CHECK(f.player->chapters()[1].toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Middle"));
  // The server's picture where it has one (its index in the server's list).
  CHECK(f.player->chapters()[1].toMap().value(QStringLiteral("imageSource")).toString().contains(QStringLiteral("Chapter")));
  CHECK(f.player->chapters()[0].toMap().value(QStringLiteral("imageSource")).toString().isEmpty());
  CHECK(f.player->chapterAt(200) == QStringLiteral("Middle"));
  CHECK(f.player->chapterAt(400) == QStringLiteral("Part 1"));
  CHECK(f.player->chapterAt(10) == QStringLiteral("Opening"));

  // The marks: one per chapter after the first.
  int marks = 0;
  const std::function<void(QQuickItem*)> count = [&](QQuickItem* item) {
    if (item->objectName() == QLatin1String("chapterMark") && item->isVisible()) ++marks;
    for (QQuickItem* child : item->childItems()) count(child);
  };
  f.page->setProperty("osdVisible", true);
  REQUIRE(waitFor([&] { marks = 0; count(f.page); return marks == 2; }, 3000));

  // In the intro Skip shows.
  REQUIRE(waitFor([&] { return f.player->segment() == QStringLiteral("Intro"); }, 5000));
  CHECK(find(f.page, "skipSegment")->isVisible());
  // JFD_UI_SCREENSHOTS=<dir> keeps a picture of the controls for review.
  const QString shots = qEnvironmentVariable("JFD_UI_SCREENSHOTS");
  const auto shoot = [&](const char* name) {
    if (shots.isEmpty()) return;
    QTest::qWait(300);
    f.window.grabWindow().save(shots + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
  };
  shoot("player-1280-intro");
  // No chapter name in the bar: faint arrows either side of one button
  // that opens the strip.
  CHECK(find(f.page, "partText") == nullptr);
  QQuickItem* chaptersButton = find(f.page, "chaptersButton");
  REQUIRE(chaptersButton != nullptr);
  CHECK(chaptersButton->isVisible());
  QQuickItem* chapterPrevious = find(f.page, "chapterPrevious");
  QQuickItem* chapterNext = find(f.page, "chapterNext");
  REQUIRE(chapterPrevious != nullptr);
  REQUIRE(chapterNext != nullptr);
  const auto click = [&](QQuickItem* item) {
    const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    QTest::mouseMove(&f.window, at);
    QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, at);
  };
  f.player->seek(400);
  REQUIRE(waitFor([&] { return f.player->position() > 399; }, 3000));
  // Back from well into a chapter: its start; again: the one before.
  click(chapterPrevious);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - 300) < 2; }, 3000));
  click(chapterPrevious);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - 180) < 2; }, 3000));
  click(chapterNext);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - 300) < 2; }, 3000));
  f.player->seek(400);
  REQUIRE(waitFor([&] { return f.player->position() > 399; }, 3000));
  const QPoint onButton =
      chaptersButton->mapToScene(QPointF(chaptersButton->width() / 2, chaptersButton->height() / 2)).toPoint();
  QTest::mouseMove(&f.window, onButton);
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, onButton);
  CHECK(f.page->property("openMenu").toString() == QStringLiteral("chapters"));
  // Without server pictures and trickplay, frames from the video (here
  // taken before, so they come from the cache; the fake server's file
  // cannot be read): not for the chapter the server has a picture of.
  REQUIRE(waitFor([&] {
    const QVariantList grabbed = f.player->chapterFrames();
    return grabbed.size() == 3 && !grabbed[0].toString().isEmpty() && !grabbed[2].toString().isEmpty();
  }, 5000));
  CHECK(f.player->chapterFrames()[0].toString().startsWith(QStringLiteral("file:")));
  CHECK(f.player->chapterFrames()[1].toString().isEmpty());
  // A card per chapter, in order, the playing one marked, all above the bar.
  QList<QQuickItem*> cards;
  REQUIRE(waitFor([&] {
    cards.clear();
    const std::function<void(QQuickItem*)> collect = [&](QQuickItem* item) {
      if (item->objectName() == QLatin1String("chapterCard")) cards.append(item);
      for (QQuickItem* child : item->childItems()) collect(child);
    };
    collect(f.page);
    return cards.size() == 3;
  }, 3000));
  std::sort(cards.begin(), cards.end(), [](QQuickItem* a, QQuickItem* b) { return a->property("index").toInt() < b->property("index").toInt(); });
  CHECK(find(cards[1], "chapterName")->property("text").toString() == QStringLiteral("Middle"));
  CHECK(cards[2]->property("current").toBool());
  CHECK_FALSE(cards[0]->property("current").toBool());
  QQuickItem* bar = find(f.page, "timeline");
  CHECK(cards[0]->mapToScene(QPointF(0, cards[0]->height())).y() < bar->mapToScene(QPointF(0, 0)).y());
  shoot("player-1280-chapters");
  // A picture that does not load leaves the chapter's number, not a blank.
  CHECK(waitFor([&] { return find(cards[1], "chapterNumber")->isVisible(); }, 2000));
  // A card jumps to its chapter and closes the strip, without pausing.
  const QPoint onMiddle = cards[1]->mapToScene(QPointF(cards[1]->width() / 2, 20)).toPoint();
  QTest::mouseMove(&f.window, onMiddle);
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, onMiddle);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - 180) < 1; }, 3000));
  CHECK(f.page->property("openMenu").toString().isEmpty());
  CHECK_FALSE(f.player->paused());
  // The keys' chapter steps: back from well into it goes to its start, then
  // to the one before.
  f.player->seek(400);
  REQUIRE(waitFor([&] { return f.player->position() > 399; }, 3000));
  QMetaObject::invokeMethod(f.page, "stepChapter", Q_ARG(QVariant, -1));
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - 300) < 1; }, 3000));
  QMetaObject::invokeMethod(f.page, "stepChapter", Q_ARG(QVariant, -1));
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - 180) < 1; }, 3000));
  // The speed shows on the speed button: the plain dial at 1x, as narrow
  // as the icons beside it; any other speed written beside the dial in the
  // bar's type size, the button wider.
  QQuickItem* speed = find(f.page, "speedButton");
  REQUIRE(speed != nullptr);
  const auto dial = [&] { return find(speed, "speedIcon")->property("source").toUrl().toString(); };
  CHECK(speed->property("text").toString().isEmpty());
  CHECK_FALSE(find(speed, "speedValue")->isVisible());
  CHECK(dial().endsWith(QStringLiteral("/icons/speed.svg")));
  CHECK(speed->width() == doctest::Approx(speed->height()));
  f.player->setRate(1.5);
  REQUIRE(waitFor([&] { return speed->property("text").toString() == QStringLiteral("1.5×"); }, 3000));
  CHECK(dial().endsWith(QStringLiteral("/icons/speed.svg")));
  CHECK(find(speed, "speedValue")->isVisible());
  CHECK(waitFor([&] { return speed->width() > speed->height() + 10; }, 1000));
  shoot("player-1280-chapter");
  f.player->setRate(1.25);
  REQUIRE(waitFor([&] { return speed->property("text").toString() == QStringLiteral("1.25×"); }, 3000));
  shoot("player-1280-speed-125");
  // A speed a room set (not in the menu) the same way.
  f.player->setRate(1.1);
  REQUIRE(waitFor([&] { return speed->property("text").toString() == QStringLiteral("1.1×"); }, 3000));
  {
    QQuickItem* value = find(speed, "speedValue");
    CHECK(value->isVisible());
    CHECK(value->property("text").toString() == QStringLiteral("1.1×"));
    CHECK(value->property("font").value<QFont>().pixelSize() >= 14);
    CHECK(dial().endsWith(QStringLiteral("/icons/speed.svg")));
  }
  f.player->setRate(1);
  REQUIRE(waitFor([&] { return speed->property("text").toString().isEmpty(); }, 3000));

  // Audio and subtitles in one menu: two audio tracks, Off and two subtitles.
  QMetaObject::invokeMethod(f.page, "toggleMenu", Q_ARG(QVariant, QStringLiteral("subtitles")));
  QQuickItem* menu = nullptr;
  REQUIRE(waitFor([&] { return (menu = find(f.page, "tracksMenu")) != nullptr; }, 2000));
  CHECK(find(menu, "audioTrack_1") != nullptr);
  CHECK(find(menu, "audioTrack_2") == nullptr);
  CHECK(find(menu, "subtitleTrack_2") != nullptr);
  CHECK(find(menu, "subtitleTune") != nullptr);
  {
    // The whole name, without the separator in front, over as many lines as
    // it needs; language and channels under it, not the codec twice.
    QQuickItem* dub = find(menu, "audioTrack_1");
    CHECK(dub->property("text").toString() ==
          QStringLiteral("Студия «Полный дубляж» / Александр Головчанский, Иван Петров, Мария Сидорова"));
    CHECK(dub->property("subtitle").toString() == QStringLiteral("Russian · 5.1"));
    QQuickItem* first = find(menu, "audioTrack_0");
    CHECK(waitFor([&] { return dub->height() > first->height() + 20; }, 2000));
    QQuickItem* subs = find(menu, "subtitleTrack_2");
    CHECK(subs->property("text").toString() == QStringLiteral("full_old"));
    CHECK(subs->property("subtitle").toString() == QStringLiteral("English"));
    // The codec only where two tracks would read the same.
    CHECK(subs->property("trailingText").toString().isEmpty());
  }
  shoot("player-1280-tracks");

  // "Subtitle style" opens the player settings at the subtitles, over the
  // same button, and a size there is the player's (the application keeps
  // it). No note under the choices.
  QMetaObject::invokeMethod(find(menu, "subtitleTune"), "clicked");
  QQuickItem* tune = nullptr;
  REQUIRE(waitFor([&] { return (tune = find(f.page, "tuneMenu")) != nullptr; }, 2000));
  CHECK(tune->property("section").toString() == QStringLiteral("subtitles"));
  QQuickItem* large = find(tune, "subtitleSize48");
  REQUIRE(large != nullptr);
  CHECK(large->isVisible());
  CHECK(large->isEnabled());
  QMetaObject::invokeMethod(large, "clicked");
  CHECK(f.player->subtitleSize() == 48);
  CHECK(large->property("selected").toBool());
  shoot("player-1280-subtitles");
  // Back: to the tracks it came from.
  QMetaObject::invokeMethod(find(tune, "tuneBack"), "clicked");
  REQUIRE(waitFor([&] { return f.page->property("openMenu").toString() == QStringLiteral("subtitles"); }, 2000));
  REQUIRE(waitFor([&] { return (menu = find(f.page, "tracksMenu")) != nullptr; }, 2000));
  // The settings from their own button: back from a page goes to the list.
  QMetaObject::invokeMethod(f.page, "toggleMenu", Q_ARG(QVariant, QStringLiteral("tune")));
  REQUIRE(waitFor([&] { return (tune = find(f.page, "tuneMenu")) != nullptr; }, 2000));
  CHECK(tune->property("section").toString().isEmpty());
  QMetaObject::invokeMethod(find(tune, "tuneSubtitles"), "clicked");
  CHECK(tune->property("section").toString() == QStringLiteral("subtitles"));
  QMetaObject::invokeMethod(find(tune, "tuneBack"), "clicked");
  CHECK(tune->property("section").toString().isEmpty());
  QQuickItem* subtitlesRow = find(tune, "tuneSubtitles");
  REQUIRE(subtitlesRow != nullptr);
  CHECK(subtitlesRow->isVisible());
  CHECK(subtitlesRow->property("value").toString() == QStringLiteral("Large"));
  CHECK(find(tune, "tuneQuality")->isVisible());
  // Stable volume: a switch, the player's (the application keeps it).
  QQuickItem* stable = find(tune, "tuneStableVolume");
  REQUIRE(stable != nullptr);
  CHECK(stable->isVisible());
  CHECK_FALSE(stable->property("checked").toBool());
  QMetaObject::invokeMethod(stable, "clicked");
  CHECK(f.player->stableVolume());
  CHECK(stable->property("checked").toBool());
  // Clear dialogue: a switch beside it.
  QQuickItem* dialogue = find(tune, "tuneClearDialogue");
  REQUIRE(dialogue != nullptr);
  CHECK(dialogue->isVisible());
  CHECK_FALSE(dialogue->property("checked").toBool());
  QMetaObject::invokeMethod(dialogue, "clicked");
  CHECK(f.player->clearDialogue());
  CHECK(dialogue->property("checked").toBool());
  shoot("player-1280-settings");
  QMetaObject::invokeMethod(stable, "clicked");
  CHECK_FALSE(f.player->stableVolume());
  QMetaObject::invokeMethod(dialogue, "clicked");
  CHECK_FALSE(f.player->clearDialogue());
  f.player->setSubtitleSize(-1);
}

TEST_CASE("The episodes panel shows each episode's still, the watched check and the progress, by season") {
  // Two seasons: 1x1 watched, 1x2 plays, 2x1 half seen (by position),
  // 2x2 without a still of its own (the series' backdrop).
  test::FakeServer server([](const test::HttpRequest& r) {
    const auto json = [](const char* body) { return test::HttpResponse{200, QByteArray(body), "application/json", 0}; };
    if (r.path == QStringLiteral("/Shows/series/Episodes"))
      return json(R"({"TotalRecordCount": 4, "Items": [
        {"Id": "e11", "Name": "Log", "Type": "Episode", "ParentIndexNumber": 1, "IndexNumber": 1,
         "RunTimeTicks": 28800000000, "ImageTags": {"Primary": "p11"}, "UserData": {"Played": true}},
        {"Id": "episode", "Name": "First storm", "Type": "Episode", "ParentIndexNumber": 1, "IndexNumber": 2,
         "RunTimeTicks": 28800000000, "ImageTags": {"Primary": "p12"}, "UserData": {"Played": false}},
        {"Id": "e21", "Name": "New tenant", "Type": "Episode", "ParentIndexNumber": 2, "IndexNumber": 1,
         "RunTimeTicks": 28800000000, "ImageTags": {"Primary": "p21"},
         "UserData": {"Played": false, "PlaybackPositionTicks": 14400000000}},
        {"Id": "e22", "Name": "Fog", "Type": "Episode", "ParentIndexNumber": 2, "IndexNumber": 2,
         "RunTimeTicks": 28800000000, "ParentBackdropItemId": "series", "ParentBackdropImageTags": ["b"],
         "UserData": {"Played": false}}]})");
    return test::HttpResponse{404, {}, {}, 0};
  });
  Fixture f;
  f.client.setServerUrl(server.url());
  f.client.setSession(QStringLiteral("token"), QStringLiteral("user"));
  f.open(false, QStringLiteral("episode"), api::PlayMethod::DirectPlay, QStringLiteral("series"));
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading(); }, 5000));
  REQUIRE(waitFor([&] { return f.player->episodes().size() == 4; }, 5000));

  const QVariantList list = f.player->episodes();
  const auto entry = [&](int i) { return list[i].toMap(); };
  CHECK(entry(0).value(QStringLiteral("played")).toBool());
  CHECK(entry(1).value(QStringLiteral("current")).toBool());
  // Under the title: the season, the number and the episode's own name.
  CHECK(f.page->property("episodeLine").toString() == QStringLiteral("Season 1 · Episode 2 «First storm»"));
  // A name the server made from the number is left out.
  const auto placeholder = [&](const QString& name, int number) {
    QVariant result;
    QMetaObject::invokeMethod(f.page, "placeholderName", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, name),
                              Q_ARG(QVariant, number));
    return result.toBool();
  };
  CHECK(placeholder(QStringLiteral("Episode 3"), 3));
  CHECK(placeholder(QString::fromUtf8("Эпизод 3"), 3));
  CHECK(placeholder(QString::fromUtf8("Серия 03"), 3));
  CHECK(placeholder(QStringLiteral("Ep. 12"), 12));
  CHECK_FALSE(placeholder(QStringLiteral("Episode 4"), 3));
  CHECK_FALSE(placeholder(QStringLiteral("First storm"), 2));
  CHECK_FALSE(placeholder(QStringLiteral("Chapter 3 begins"), 3));
  CHECK_FALSE(placeholder(QStringLiteral("1984"), 3));
  CHECK(entry(2).value(QStringLiteral("progress")).toDouble() == doctest::Approx(0.5));
  CHECK(entry(0).value(QStringLiteral("progress")).toDouble() == doctest::Approx(0.0));
  CHECK(entry(0).value(QStringLiteral("runTimeTicks")).toLongLong() == 28800000000LL);
  // The episode's own still; the series' backdrop for the one without.
  const QString still = entry(0).value(QStringLiteral("imageSource")).toString();
  CHECK(still.startsWith(QStringLiteral("image://jfd/")));
  CHECK(still.contains(QStringLiteral("e11")));
  CHECK(still.contains(QStringLiteral("Primary")));
  const QString backdrop = entry(3).value(QStringLiteral("imageSource")).toString();
  CHECK(backdrop.contains(QStringLiteral("series")));
  CHECK(backdrop.contains(QStringLiteral("Backdrop")));

  const auto visible = [&](QQuickItem* root, const char* name) {
    int n = 0;
    const std::function<void(QQuickItem*)> walk = [&](QQuickItem* item) {
      if (item->objectName() == QLatin1String(name) && item->isVisible()) ++n;
      for (QQuickItem* child : item->childItems()) walk(child);
    };
    walk(root);
    return n;
  };

  f.page->setProperty("osdVisible", true);
  QMetaObject::invokeMethod(f.page, "toggleMenu", Q_ARG(QVariant, QStringLiteral("episodes")));
  QQuickItem* tabs = nullptr;
  REQUIRE(waitFor([&] { return (tabs = find(f.page, "episodeSeasonTabs")) != nullptr; }, 2000));
  CHECK(tabs->isVisible());
  QQuickItem* watched = find(f.page, "episodesWatched");
  REQUIRE(watched != nullptr);
  // Counted in the season shown.
  CHECK(watched->property("text").toString() == QStringLiteral("1 of 2 watched"));
  // The playing episode's season opens: its two episodes, one with a check.
  REQUIRE(waitFor([&] { return visible(f.page, "episodeRow") == 2; }, 2000));
  CHECK(visible(f.page, "episodeStill") == 2);
  CHECK(visible(f.page, "episodeWatched") == 1);
  CHECK(visible(f.page, "episodeProgress") == 0);
  const QString shots = qEnvironmentVariable("JFD_UI_SCREENSHOTS");
  if (!shots.isEmpty()) {
    QTest::qWait(300);
    f.window.grabWindow().save(shots + QStringLiteral("/player-1280-episodes.png"));
  }

  // The second season's tab: its episodes, the first half seen.
  QQuickItem* second = nullptr;
  REQUIRE(waitFor([&] { return (second = find(f.page, "seasonTab_2")) != nullptr; }, 2000));
  QMetaObject::invokeMethod(second, "clicked");
  REQUIRE(waitFor([&] { return visible(f.page, "episodeProgress") == 1; }, 2000));
  CHECK(visible(f.page, "episodeRow") == 2);
  CHECK(visible(f.page, "episodeWatched") == 0);
  CHECK(watched->property("text").toString() == QStringLiteral("0 of 2 watched"));
}

TEST_CASE("The bar: the episodes beside the next episode, the subtitles named, everything fits a narrow window") {
  test::FakeServer server([](const test::HttpRequest& r) {
    const auto json = [](const char* body) { return test::HttpResponse{200, QByteArray(body), "application/json", 0}; };
    if (r.path == QStringLiteral("/Shows/series/Episodes"))
      return json(R"({"TotalRecordCount": 3, "Items": [
        {"Id": "e1", "Name": "Log", "Type": "Episode", "ParentIndexNumber": 1, "IndexNumber": 1},
        {"Id": "episode", "Name": "First storm", "Type": "Episode", "ParentIndexNumber": 1, "IndexNumber": 2},
        {"Id": "e3", "Name": "Fog", "Type": "Episode", "ParentIndexNumber": 1, "IndexNumber": 3}]})");
    return test::HttpResponse{404, {}, {}, 0};
  });
  Fixture f;
  f.client.setServerUrl(server.url());
  f.client.setSession(QStringLiteral("token"), QStringLiteral("user"));
  f.open(false, QStringLiteral("episode"), api::PlayMethod::DirectPlay, QStringLiteral("series"));
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading(); }, 5000));
  REQUIRE(waitFor([&] { return f.player->episodes().size() == 3; }, 5000));
  f.player->selectSubtitle(4);
  // A speed written out (one with no drawing), the widest speed button.
  f.player->setRate(1.1);
  f.page->setProperty("osdVisible", true);

  QQuickItem* tracks = find(f.page, "tracksButton");
  QQuickItem* episodes = find(f.page, "episodes");
  QQuickItem* next = find(f.page, "next");
  QQuickItem* play = find(f.page, "playPause");
  QQuickItem* back = find(f.page, "stepBack");
  QQuickItem* fullscreen = find(f.page, "fullscreenButton");
  REQUIRE(tracks != nullptr);
  REQUIRE(episodes != nullptr);
  REQUIRE(fullscreen != nullptr);
  REQUIRE(waitFor([&] { return episodes->isVisible() && next->isVisible(); }, 2000));
  // The subtitles in use beside their icon.
  CHECK(tracks->property("label").toString() == QStringLiteral("Eng"));
  const auto left = [](QQuickItem* item) { return item->mapToScene(QPointF(0, 0)).x(); };
  const auto right = [](QQuickItem* item) { return item->mapToScene(QPointF(item->width(), 0)).x(); };
  const QString shots = qEnvironmentVariable("JFD_UI_SCREENSHOTS");
  for (const QSize size : {QSize(1920, 1080), QSize(1280, 720), QSize(960, 600), QSize(900, 600), QSize(899, 600),
                           QSize(800, 600), QSize(720, 480), QSize(719, 480), QSize(640, 480)}) {
    CAPTURE(size.width());
    f.window.resize(size);
    f.page->setSize(QSizeF(size));
    QTest::qWait(100);
    // ⏮ −15 ▶ +15 ⏭; the episodes on the right.
    CHECK(left(play) < left(next));
    CHECK(left(find(f.page, "rightControls")) <= left(episodes));
    CHECK(right(episodes) <= left(fullscreen));
    // The window's width sets the least that is left out; wider fonts
    // (Windows) may leave out more, never less.
    if (back->isVisible()) {
      CHECK(right(back) <= left(play));
      CHECK(right(play) <= left(find(f.page, "stepForward")));
      CHECK(right(find(f.page, "stepForward")) <= left(next));
    }
    if (size.width() < 720) CHECK_FALSE(back->isVisible());
    // The halves of the row never meet; the last button stays in the window.
    // The row fits itself on the next turn of the event loop.
    CHECK(waitFor([&] { return right(find(f.page, "leftControls")) < left(find(f.page, "rightControls")); }, 2000));
    CHECK(right(fullscreen) <= size.width());
    CHECK(find(f.page, "speedButton")->isVisible());
    if (!shots.isEmpty()) {
      QTest::qWait(200);
      if (size.width() % 10 == 0)
        f.window.grabWindow().save(shots + QStringLiteral("/player-bar-%1.png").arg(size.width()));
    }
  }
  // Wider text than the width rules expect (another font, as on Windows):
  // the row leaves out more, and its halves still never meet.
  f.window.resize(QSize(960, 600));
  f.page->setSize(QSizeF(960, 600));
  QQuickItem* time = find(f.page, "timeText");
  REQUIRE(time != nullptr);
  QFont wide = time->property("font").value<QFont>();
  wide.setPixelSize(48);
  time->setProperty("font", wide);
  CHECK(waitFor([&] { return f.page->property("barLevel").toInt() > 0; }, 2000));
  CHECK(waitFor([&] { return right(find(f.page, "leftControls")) < left(find(f.page, "rightControls")); }, 2000));
  CHECK(find(f.page, "speedButton")->isVisible());
  f.player->setRate(1);
}

TEST_CASE("Delays are rounded to tenths and reset for the next file") {
  Fixture f;
  f.player->setSubtitleDelay(0.34);
  CHECK(f.player->subtitleDelay() == doctest::Approx(0.3));
  f.player->setAudioDelay(-0.25);
  CHECK(f.player->audioDelay() == doctest::Approx(-0.3));
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading(); }, 5000));
  CHECK(f.player->subtitleDelay() == 0);
  CHECK(f.player->audioDelay() == 0);
}

TEST_CASE("Keys seek, change the volume and the delays, and the speed applies alone") {
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  f.page->forceActiveFocus();
  const auto press = [&](int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QKeyEvent pressEvent(QEvent::KeyPress, key, modifiers);
    QCoreApplication::sendEvent(&f.window, &pressEvent);
    QKeyEvent releaseEvent(QEvent::KeyRelease, key, modifiers);
    QCoreApplication::sendEvent(&f.window, &releaseEvent);
  };

  f.player->togglePause();
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));
  const double before = f.player->position();
  // One step: 15 s by default (Settings, Playback, Seek step).
  press(Qt::Key_Right);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - (before + 15)) < 0.5; }, 2000));
  press(Qt::Key_Left);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - before) < 0.5; }, 2000));

  CHECK(f.player->volume() == 100);
  press(Qt::Key_Down);
  press(Qt::Key_Down);
  CHECK(f.player->volume() == 90);
  press(Qt::Key_Up);
  CHECK(f.player->volume() == 95);
  press(Qt::Key_M);
  CHECK(f.player->muted());
  press(Qt::Key_Up);
  CHECK_FALSE(f.player->muted());
  CHECK(f.player->volume() == 100);

  press(Qt::Key_L);
  press(Qt::Key_L);
  press(Qt::Key_J);
  CHECK(f.player->subtitleDelay() == doctest::Approx(0.1));
  CHECK(f.player->audioDelay() == doctest::Approx(0));
  press(Qt::Key_J, Qt::ShiftModifier);
  CHECK(f.player->audioDelay() == doctest::Approx(-0.1));
  CHECK(f.player->subtitleDelay() == doctest::Approx(0.1));

  f.player->setRate(1.5);
  REQUIRE(waitFor([&] { return f.player->baseRate() == doctest::Approx(1.5); }, 2000));
}

TEST_CASE("Clicks on the bar leave the keys to the page; a double-click or a click on a hidden bar does not pause") {
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  f.page->forceActiveFocus();
  const auto press = [&](int key) {
    QKeyEvent pressEvent(QEvent::KeyPress, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&f.window, &pressEvent);
    QKeyEvent releaseEvent(QEvent::KeyRelease, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&f.window, &releaseEvent);
  };
  const int doubleClick = QGuiApplication::styleHints()->mouseDoubleClickInterval();

  // A click on the mute button mutes, and Space is still play/pause, not
  // that button again.
  QQuickItem* mute = find(f.page, "mute");
  REQUIRE(mute != nullptr);
  const QPoint onMute = mute->mapToScene(QPointF(mute->width() / 2, mute->height() / 2)).toPoint();
  QTest::mouseMove(&f.window, onMute);
  REQUIRE(waitFor([&] { return mute->isVisible() && mute->opacity() > 0.99; }, 2000));
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, onMute);
  CHECK(f.player->muted());
  press(Qt::Key_Space);
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));
  CHECK(f.player->muted());
  press(Qt::Key_Space);
  REQUIRE(waitFor([&] { return !f.player->paused(); }, 2000));

  // A double-click on the video toggles fullscreen and nothing else.
  const QPoint middle(640, 300);
  QTest::mouseDClick(&f.window, Qt::LeftButton, Qt::NoModifier, middle);
  CHECK_FALSE(waitFor([&] { return f.player->paused(); }, doubleClick + 300));
  const bool fullscreen = f.window.visibility() == QWindow::FullScreen;
  if (fullscreen) f.window.showNormal();

  // With the bar faded out, a click brings it back without pausing (the
  // pointer is already there: no move shows the bar first).
  QTest::mouseMove(&f.window, middle);
  f.page->setProperty("osdVisible", false);
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, middle);
  CHECK(f.page->property("osdVisible").toBool());
  CHECK_FALSE(waitFor([&] { return f.player->paused(); }, doubleClick + 300));

  // With the bar shown, a single click pauses at once, as Space does: it
  // does not wait out the double-click time.
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, middle);
  CHECK(f.player->paused());
  QTest::qWait(doubleClick + 50);
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, middle);
  CHECK_FALSE(f.player->paused());

  // Paused, a double-click toggles fullscreen and stays paused.
  QTest::qWait(doubleClick + 50);
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, middle);
  REQUIRE(f.player->paused());
  QTest::qWait(doubleClick + 50);
  QTest::mouseDClick(&f.window, Qt::LeftButton, Qt::NoModifier, middle);
  CHECK(f.player->paused());
  CHECK_FALSE(waitFor([&] { return !f.player->paused(); }, doubleClick + 300));
}

TEST_CASE("Clicks on the bars, around the buttons and in the menus never pause; the setting can stop video clicks") {
  // The offscreen platform turns hover off; buttons need it here, and read
  // it when they are made.
  QStyleHints* hints = QGuiApplication::styleHints();
  const bool hoverEffects = hints->useHoverEffects();
  hints->setUseHoverEffects(true);
  struct RestoreHover {
    QStyleHints* hints;
    bool value;
    ~RestoreHover() { hints->setUseHoverEffects(value); }
  } restoreHover{hints, hoverEffects};
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  const int doubleClick = QGuiApplication::styleHints()->mouseDoubleClickInterval();
  CHECK(f.player->clickToPause() == QStringLiteral("solo"));

  QQuickItem* volume = find(f.page, "volume");
  QQuickItem* timeline = find(f.page, "timeline");
  QQuickItem* back = find(f.page, "playerBack");
  REQUIRE(volume != nullptr);
  REQUIRE(timeline != nullptr);
  REQUIRE(back != nullptr);
  const QPoint nearVolume = volume->mapToScene(QPointF(volume->width() + 12, volume->height() / 2)).toPoint();
  const QPoint aboveTimeline = timeline->mapToScene(QPointF(timeline->width() / 2, -8)).toPoint();
  const QPoint besideBack = back->mapToScene(QPointF(back->width() + 40, back->height() / 2)).toPoint();
  const QPoint barMiddle(640, nearVolume.y());
  for (const QPoint& at : {nearVolume, aboveTimeline, besideBack, barMiddle}) {
    QTest::mouseMove(&f.window, at);
    REQUIRE(waitFor([&] { return f.page->property("osdShown").toBool(); }, 2000));
    QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, at);
    CHECK_FALSE(waitFor([&] { return f.player->paused(); }, doubleClick + 300));
  }

  // While the pointer rests on a control, the display stays; on a bar's
  // empty space it fades as over the video, and a move brings it back.
  QQuickItem* mute = find(f.page, "mute");
  REQUIRE(mute != nullptr);
  const QPoint onMute = mute->mapToScene(QPointF(mute->width() / 2, mute->height() / 2)).toPoint();
  // The bar may have faded during the clicks above: the first move brings
  // it back, a second one reaches the now visible button.
  QTest::mouseMove(&f.window, onMute + QPoint(0, 2));
  REQUIRE(waitFor([&] { return f.page->property("osdShown").toBool() && mute->isVisible(); }, 2000));
  QTest::mouseMove(&f.window, onMute);
  REQUIRE(waitFor([&] { return mute->property("hovered").toBool(); }, 2000));
  CHECK_FALSE(waitFor([&] { return !f.page->property("osdVisible").toBool(); }, 3600));
  QTest::mouseMove(&f.window, barMiddle);
  CHECK(waitFor([&] { return !f.page->property("osdShown").toBool(); }, 4000));
  QTest::mouseMove(&f.window, barMiddle + QPoint(0, 4));
  CHECK(waitFor([&] { return f.page->property("osdShown").toBool(); }, 1000));

  // A click in an open menu's padding keeps the menu and the video going.
  QMetaObject::invokeMethod(f.page, "toggleMenu", Q_ARG(QVariant, QStringLiteral("tune")));
  QQuickItem* tune = nullptr;
  REQUIRE(waitFor([&] { return (tune = find(f.page, "tuneMenu")) != nullptr && tune->isVisible(); }, 2000));
  const QPoint inPadding = tune->mapToScene(QPointF(3, 3)).toPoint();
  QTest::mouseMove(&f.window, inPadding);
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, inPadding);
  CHECK(f.page->property("openMenu").toString() == QStringLiteral("tune"));
  CHECK_FALSE(waitFor([&] { return f.player->paused(); }, doubleClick + 300));

  // "Never": a click on the video only shows the display.
  f.player->setClickToPause(QStringLiteral("never"));
  f.page->setProperty("openMenu", QString());
  const QPoint middle(640, 300);
  QTest::mouseMove(&f.window, middle);
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, middle);
  CHECK_FALSE(waitFor([&] { return f.player->paused(); }, doubleClick + 300));
  CHECK(f.page->property("osdVisible").toBool());

  // "Always" (and alone, "except in a room"): the click pauses.
  f.player->setClickToPause(QStringLiteral("always"));
  QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, middle);
  CHECK(waitFor([&] { return f.player->paused(); }, doubleClick + 2000));
}

TEST_CASE("The header shows the clock and when the file ends; the episodes button waits for a list") {
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  QQuickItem* info = find(f.page, "timeInfo");
  REQUIRE(info != nullptr);
  REQUIRE(waitFor([&] { return info->isVisible() && info->childItems().size() == 2; }, 2000));
  const auto text = [](QQuickItem* item) { return item->property("text").toString(); };
  const QList<QQuickItem*> lines = info->childItems();
  CHECK_FALSE(text(lines[0]).isEmpty());
  CHECK(text(lines[1]).startsWith(QStringLiteral("Ends at ")));
  // Hours and minutes only: nothing that changes every second.
  const QRegularExpression seconds(QStringLiteral("\\d\\d?[:.]\\d\\d[:.]\\d\\d"));
  CHECK_FALSE(text(lines[0]).contains(seconds));
  CHECK_FALSE(text(lines[1]).contains(seconds));
  // No segments button: the seek bar marks them and Skip shows on its own.
  CHECK(find(f.page, "segmentsButton") == nullptr);
  // No series list for this file: no button.
  QQuickItem* episodes = find(f.page, "episodes");
  REQUIRE(episodes != nullptr);
  CHECK_FALSE(episodes->isVisible());
  // E does nothing then.
  QKeyEvent press(QEvent::KeyPress, Qt::Key_E, Qt::NoModifier);
  QCoreApplication::sendEvent(&f.window, &press);
  CHECK(f.page->property("openMenu").toString().isEmpty());

  if (const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS"); !dir.isEmpty())
    f.window.grabWindow().save(dir + QStringLiteral("/player-header.png"));
}

TEST_CASE("Picture in picture keeps the file playing; its window is small, frameless and on top, and goes back") {
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  CHECK_FALSE(f.player->pip());
  QQuickItem* button = find(f.page, "pip");
  REQUIRE(button != nullptr);
  CHECK(button->isVisible());

  QQmlComponent component(&f.engine, QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Player/PipWindow.qml")));
  std::unique_ptr<QObject> made(component.create());
  REQUIRE_MESSAGE(made != nullptr, component.errorString().toStdString());
  auto* pip = qobject_cast<QQuickWindow*>(made.get());
  REQUIRE(pip != nullptr);
  CHECK_FALSE(pip->isVisible());
  CHECK(pip->flags().testFlag(Qt::WindowStaysOnTopHint));
  CHECK(pip->flags().testFlag(Qt::FramelessWindowHint));
  CHECK(pip->width() < 800);

  QSignalSpy left(f.player.get(), &ui::PlayerModel::leftPip);
  QKeyEvent press(QEvent::KeyPress, Qt::Key_P, Qt::NoModifier);
  QCoreApplication::sendEvent(&f.window, &press);
  CHECK(f.player->pip());
  REQUIRE(waitFor([&] { return pip->isVisible(); }, 2000));
  CHECK(pip->title().startsWith(QStringLiteral("Jellyfin Desktop Next")));
  // Frameless, yet it resizes from every edge and corner, not only one.
  for (const char* grip : {"pipResizeLeft", "pipResizeRight", "pipResizeTop", "pipResizeBottom", "pipResizeTopLeft",
                           "pipResizeTopRight", "pipResizeBottomLeft", "pipResizeBottomRight"}) {
    QQuickItem* item = find(pip->contentItem(), grip);
    REQUIRE_MESSAGE(item != nullptr, grip);
    CHECK_MESSAGE(item->isVisible(), grip);
    // Each grip has a size and touches the window's border on its sides
    // (once the window's first resize has reached the content).
    const QString name = QString::fromLatin1(grip);
    const auto placed = [&] {
      const QRectF area = item->mapRectToScene(item->boundingRect());
      return area.width() > 0 && area.height() > 0
          && (!name.contains(QLatin1String("Left")) || area.left() == 0)
          && (!name.contains(QLatin1String("Right")) || area.right() == pip->width())
          && (!name.contains(QLatin1String("Top")) || area.top() == 0)
          && (!name.contains(QLatin1String("Bottom")) || area.bottom() == pip->height());
    };
    CHECK_MESSAGE(waitFor(placed, 2000), grip);
  }
  // Playback goes on in the small window, and its controls work.
  const double before = f.player->position();
  REQUIRE(waitFor([&] { return f.player->position() > before + 0.2; }, 3000));
  CHECK(f.player->active());
  QQuickItem* playPause = find(pip->contentItem(), "pipPlayPause");
  REQUIRE(playPause != nullptr);
  f.player->togglePause();
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));
  f.player->togglePause();
  REQUIRE(waitFor([&] { return !f.player->paused(); }, 2000));

  // Esc goes back to the player page, and the file still plays.
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(pip, &escape);
  CHECK_FALSE(f.player->pip());
  CHECK(left.count() == 1);
  REQUIRE(waitFor([&] { return !pip->isVisible(); }, 2000));
  CHECK(f.player->active());

  // Stopping from the small window clears it.
  f.player->enterPip();
  CHECK(f.player->pip());
  f.player->stop();
  CHECK_FALSE(f.player->pip());
}

TEST_CASE("A live channel shows no timeline, no end time and cannot be sought") {
  Fixture f;
  f.open(true);
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  CHECK(f.player->live());
  // The backend's duration (what mpv buffered) is not shown as the end.
  CHECK(f.player->duration() == doctest::Approx(0.0));
  CHECK_FALSE(f.page->property("hasEnd").toBool());
  QQuickItem* timeline = find(f.page, "timeline");
  REQUIRE(timeline != nullptr);
  CHECK_FALSE(timeline->isVisible());
  QQuickItem* time = find(f.page, "timeText");
  REQUIRE(time != nullptr);
  CHECK(time->property("text").toString() == QStringLiteral("Live"));
  const double before = f.player->position();
  f.player->seek(before + 120);
  QTest::qWait(200);
  CHECK(f.player->position() < before + 60);
  f.player->stop();
  REQUIRE(waitFor([&] { return !f.player->active() || f.player->ended(); }, 2000));
}

TEST_CASE("A live channel names its programme, and Page Up and Down change the channel") {
  // Three channels; the guide has the second one's programmes.
  test::FakeServer server([](const test::HttpRequest& r) {
    const auto json = [](const char* body) { return test::HttpResponse{200, QByteArray(body), "application/json", 0}; };
    if (r.path == QStringLiteral("/LiveTv/Channels"))
      return json(R"({"Items": [
        {"Id": "ch1", "Name": "Test Channel 1", "ChannelNumber": "1"},
        {"Id": "ch2", "Name": "Test Channel 2", "ChannelNumber": "2",
         "CurrentProgram": {"Id": "p0", "Name": "From the list", "StartDate": "2026-11-10T16:00:00Z",
                            "EndDate": "2026-11-10T16:30:00Z"}},
        {"Id": "ch3", "Name": "Test Channel 3", "ChannelNumber": "3"}], "TotalRecordCount": 3, "StartIndex": 0})");
    if (r.path == QStringLiteral("/LiveTv/Programs") &&
        r.query.queryItemValue(QStringLiteral("channelIds")) == QStringLiteral("ch2"))
      return json(R"({"Items": [
        {"Id": "p1", "ChannelId": "ch2", "Name": "Evening news", "StartDate": "2026-11-10T16:00:00Z",
         "EndDate": "2026-11-10T16:30:00Z"},
        {"Id": "p2", "ChannelId": "ch2", "Name": "Weather", "StartDate": "2026-11-10T16:30:00Z",
         "EndDate": "2026-11-10T16:40:00Z"}], "TotalRecordCount": 2, "StartIndex": 0})");
    if (r.path == QStringLiteral("/LiveTv/Programs")) return json(R"({"Items": [], "TotalRecordCount": 0})");
    // The channel the player tunes to: the lookup stays open, so the switch
    // is still under way when the test looks (a failed one goes back).
    if (r.path.startsWith(QStringLiteral("/Items/ch"))) return test::HttpResponse{200, "{}", "application/json", 60000};
    return test::HttpResponse{404, {}, {}, 0};
  });
  Fixture f;
  f.client.setServerUrl(server.url());
  f.client.setSession(QStringLiteral("token"), QStringLiteral("user"));
  QDateTime clock = QDateTime::fromString(QStringLiteral("2026-11-10T16:15:00Z"), Qt::ISODate);
  f.player->setClock([&clock] { return clock; });

  f.open(true, QStringLiteral("ch2"));
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading(); }, 5000));
  REQUIRE(waitFor([&] { return f.player->programTitle() == QStringLiteral("Evening news"); }, 5000));
  REQUIRE(waitFor([&] { return f.player->canChangeChannel(); }, 5000));
  CHECK(f.player->channelName() == QStringLiteral("Test Channel 2"));
  CHECK(f.player->channelNumber() == QStringLiteral("2"));
  CHECK(f.player->programProgress() == doctest::Approx(0.5));
  CHECK(f.player->programEnd() == QDateTime::fromString(QStringLiteral("2026-11-10T16:30:00Z"), Qt::ISODate));

  QQuickItem* program = find(f.page, "programTitle");
  REQUIRE(program != nullptr);
  REQUIRE(waitFor([&] { return program->isVisible(); }, 2000));
  CHECK(program->property("text").toString().endsWith(QStringLiteral("Evening news")));
  QQuickItem* up = find(f.page, "channelUp");
  QQuickItem* down = find(f.page, "channelDown");
  REQUIRE(up != nullptr);
  REQUIRE(down != nullptr);
  CHECK(up->isVisible());
  CHECK(down->isVisible());
  CHECK_FALSE(find(f.page, "next")->isVisible());

  // The programme moves on with the clock, from the guide already loaded.
  clock = clock.addSecs(20 * 60);
  f.player->updateProgram();
  CHECK(f.player->programTitle() == QStringLiteral("Weather"));

  f.page->forceActiveFocus();
  const auto press = [&](int key) {
    QKeyEvent pressEvent(QEvent::KeyPress, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&f.window, &pressEvent);
    QKeyEvent releaseEvent(QEvent::KeyRelease, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&f.window, &releaseEvent);
  };
  const auto asked = [&](const char* id) {
    for (const test::HttpRequest& r : server.requests())
      if (r.path == QStringLiteral("/Items/%1").arg(QLatin1String(id))) return true;
    return false;
  };
  // Channel up: the next in the list, named at once while it tunes in.
  press(Qt::Key_PageUp);
  CHECK(f.player->channelName() == QStringLiteral("Test Channel 3"));
  CHECK(f.player->programTitle().isEmpty());
  REQUIRE(waitFor([&] { return asked("ch3"); }, 5000));
  // Channel down twice: round the list back past the first.
  press(Qt::Key_PageDown);
  CHECK(f.player->channelName() == QStringLiteral("Test Channel 2"));
  press(Qt::Key_ChannelDown);
  CHECK(f.player->channelName() == QStringLiteral("Test Channel 1"));
  REQUIRE(waitFor([&] { return asked("ch1"); }, 5000));
  press(Qt::Key_ChannelDown);
  CHECK(f.player->channelName() == QStringLiteral("Test Channel 3"));
}

TEST_CASE("Page Up and Down do nothing to a file that is not live") {
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  CHECK_FALSE(f.player->canChangeChannel());
  CHECK(f.player->channelName().isEmpty());
  CHECK(f.player->programTitle().isEmpty());
  f.page->forceActiveFocus();
  QKeyEvent press(QEvent::KeyPress, Qt::Key_PageUp, Qt::NoModifier);
  QCoreApplication::sendEvent(&f.window, &press);
  CHECK(f.player->active());
  CHECK_FALSE(find(f.page, "channelUp")->isVisible());
}

namespace {

  // A key as the gamepad sends it (InputRouter): press and release, both
  // marked when held.
  void tap(QQuickWindow& window, int key, bool repeat = false) {
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, QString(), repeat);
    QCoreApplication::sendEvent(&window, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier, QString(), repeat);
    QCoreApplication::sendEvent(&window, &release);
  }

  // Inside `ancestor`, or it.
  bool within(const QQuickItem* item, const QQuickItem* ancestor) {
    for (; item; item = item->parentItem())
      if (item == ancestor) return true;
    return false;
  }

  // The player in TV mode, under the shell's arrow navigation, with two
  // pages on the navigator for Back to leave.
  struct TvFixture : Fixture {
    TvFixture() {
      QQmlComponent component(&engine);
      component.setData(R"(
import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Shell
Item {
  SpatialNavigation.enabled: true
  Component.onCompleted: Theme.tvMode = true
  Component.onDestruction: Theme.tvMode = false
}
)",
                        QUrl(QStringLiteral("qrc:/tv-player.qml")));
      shell.reset(qobject_cast<QQuickItem*>(component.create()));
      REQUIRE_MESSAGE(shell != nullptr, component.errorString().toStdString());
      shell->setParentItem(window.contentItem());
      shell->setSize(QSizeF(1280, 720));
      page->setParentItem(shell.get());
      navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
      REQUIRE(navigator != nullptr);
      const QUrl placeholder(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml"));
      navigator->setPlaceholderPage(placeholder);
      navigator->registerPage(QStringLiteral("home"), placeholder);
      navigator->registerPage(QStringLiteral("player"), placeholder);
      navigator->reset(QStringLiteral("home"));
      navigator->navigate(QStringLiteral("player"));
    }
    ~TvFixture() {
      page->setParentItem(window.contentItem());
      shell.reset();
    }

    std::unique_ptr<QQuickItem> shell;
    ui::Navigator* navigator = nullptr;
  };

} // namespace

TEST_CASE("TV mode: a held arrow seeks faster with one seek, Up shows the display, Back closes menu, display, player") {
  TvFixture f;
  QQuickWindow& window = f.window;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  f.player->togglePause();
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));
  REQUIRE(f.navigator->depth() == 2);
  f.page->forceActiveFocus();

  // Nothing focused on the display: Right seeks one step (15 s) at once.
  const double start = f.player->position();
  tap(window, Qt::Key_Right);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - (start + 15)) < 0.5; }, 2000));

  // Held: 15 s steps, then 30 s; the timeline shows the target, and the one
  // seek comes when the key is let go.
  const double held = f.player->position();
  QQuickItem* timeline = find(f.page, "timeline");
  REQUIRE(timeline != nullptr);
  tap(window, Qt::Key_Right);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - (held + 15)) < 0.5; }, 2000));
  for (int i = 0; i < 12; ++i) tap(window, Qt::Key_Right, true);
  CHECK(timeline->property("value").toDouble() == doctest::Approx(held + 15 + 9 * 15 + 3 * 30).epsilon(0.01));
  CHECK(f.player->position() == doctest::Approx(held + 15).epsilon(0.01));
  QKeyEvent letGo(QEvent::KeyRelease, Qt::Key_Right, Qt::NoModifier);
  QCoreApplication::sendEvent(&window, &letGo);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - (held + 240)) < 0.5; }, 2000));

  // A gamepad's hold sends no release of its own: the seek comes once the
  // repeats stop.
  const double back = f.player->position();
  tap(window, Qt::Key_Left);
  for (int i = 0; i < 3; ++i) tap(window, Qt::Key_Left, true);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - (back - 60)) < 0.5; }, 3000));

  // Up: the display with the timeline focused; its Left and Right seek too.
  f.page->setProperty("osdVisible", false);
  tap(window, Qt::Key_Up);
  CHECK(f.page->property("osdVisible").toBool());
  CHECK(window.activeFocusItem() == timeline);
  const double onTimeline = f.player->position();
  tap(window, Qt::Key_Left);
  REQUIRE(waitFor([&] { return std::abs(f.player->position() - (onTimeline - 15)) < 0.5; }, 2000));
  CHECK(window.activeFocusItem() == timeline);

  // Down: the arrows now move between the display's controls.
  tap(window, Qt::Key_Down);
  QQuickItem* focused = window.activeFocusItem();
  CHECK(focused != timeline);
  CHECK(focused != f.page);
  CHECK(within(focused, f.page));
  CHECK(f.player->volume() == 100);

  // The menus are one row of named buttons; the icon buttons are gone.
  QQuickItem* row = find(f.page, "tvMenus");
  REQUIRE(row != nullptr);
  CHECK(row->isVisible());
  QQuickItem* subtitles = find(f.page, "tvSubtitles");
  QQuickItem* audio = find(f.page, "tvAudio");
  QQuickItem* settings = find(f.page, "tvSettings");
  REQUIRE(subtitles != nullptr);
  REQUIRE(audio != nullptr);
  REQUIRE(settings != nullptr);
  CHECK(subtitles->isVisible());
  CHECK(audio->isVisible());
  CHECK(settings->isVisible());
  CHECK_FALSE(find(f.page, "tvEpisodes")->isVisible());
  CHECK(subtitles->mapToScene(QPointF()).y() == doctest::Approx(settings->mapToScene(QPointF()).y()));
  CHECK_FALSE(find(f.page, "episodes")->isVisible());
  // Every control of the display inside the safe area, reachable.
  const QRectF safe(64, 36, 1280 - 2 * 64, 720 - 2 * 36);
  for (QQuickItem* item : {subtitles, audio, settings, timeline, find(f.page, "playPause")}) {
    CAPTURE(item->objectName());
    CHECK(safe.contains(item->mapRectToScene(QRectF(0, 0, item->width(), item->height()))));
    CHECK(item->activeFocusOnTab());
  }
  // From the timeline every button of the row is reached by arrows.
  QSet<QQuickItem*> reached;
  for (QQuickItem* from : {timeline, find(f.page, "playPause"), subtitles, audio, settings}) {
    for (int key : {Qt::Key_Left, Qt::Key_Right, Qt::Key_Up, Qt::Key_Down}) {
      from->forceActiveFocus(Qt::TabFocusReason);
      tap(window, key);
      reached.insert(window.activeFocusItem());
    }
  }
  CHECK(reached.contains(subtitles));
  CHECK(reached.contains(audio));
  CHECK(reached.contains(settings));
  CHECK(reached.contains(timeline));

  // Select on Subtitles: its menu, focused inside; Back closes it and goes
  // back to the button.
  subtitles->forceActiveFocus(Qt::TabFocusReason);
  tap(window, Qt::Key_Return);
  CHECK(f.page->property("openMenu").toString() == QLatin1String("subtitles"));
  CHECK(window.activeFocusItem() != subtitles);
  CHECK(within(window.activeFocusItem(), f.page));
  tap(window, Qt::Key_Escape);
  CHECK(f.page->property("openMenu").toString().isEmpty());
  CHECK(window.activeFocusItem() == subtitles);
  CHECK(f.navigator->depth() == 2);

  // Back: the display; Back again: the player.
  tap(window, Qt::Key_Escape);
  CHECK_FALSE(f.page->property("osdVisible").toBool());
  CHECK(window.activeFocusItem() == f.page);
  CHECK(f.navigator->depth() == 2);
  tap(window, Qt::Key_Escape);
  CHECK(f.navigator->depth() == 1);
}

TEST_CASE("TV mode: Select plays and pauses; on a channel the display focuses play and Page Up still changes the channel") {
  test::FakeServer server([](const test::HttpRequest& r) {
    if (r.path == QStringLiteral("/LiveTv/Channels"))
      return test::HttpResponse{200, QByteArray(R"({"Items": [
        {"Id": "ch1", "Name": "Test Channel 1", "ChannelNumber": "1"},
        {"Id": "ch2", "Name": "Test Channel 2", "ChannelNumber": "2"},
        {"Id": "ch3", "Name": "Test Channel 3", "ChannelNumber": "3"}], "TotalRecordCount": 3, "StartIndex": 0})"),
                                "application/json", 0};
    if (r.path == QStringLiteral("/LiveTv/Programs"))
      return test::HttpResponse{200, QByteArray(R"({"Items": [], "TotalRecordCount": 0})"), "application/json", 0};
    if (r.path.startsWith(QStringLiteral("/Items/ch"))) return test::HttpResponse{200, "{}", "application/json", 60000};
    return test::HttpResponse{404, {}, {}, 0};
  });
  TvFixture f;
  QQuickWindow& window = f.window;
  f.client.setServerUrl(server.url());
  f.client.setSession(QStringLiteral("token"), QStringLiteral("user"));
  f.open(true, QStringLiteral("ch2"));
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading(); }, 5000));
  REQUIRE(waitFor([&] { return f.player->canChangeChannel(); }, 5000));
  f.page->forceActiveFocus();

  tap(window, Qt::Key_Return);
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));
  tap(window, Qt::Key_Return);
  REQUIRE(waitFor([&] { return !f.player->paused(); }, 2000));

  // No timeline on a channel: Up focuses play/pause.
  tap(window, Qt::Key_Up);
  CHECK(window.activeFocusItem() == find(f.page, "playPause"));
  // The gamepad's shoulders (Page Up and Down) change the channel from the
  // display too.
  tap(window, Qt::Key_PageUp);
  CHECK(f.player->channelName() == QStringLiteral("Test Channel 3"));
  tap(window, Qt::Key_PageDown);
  CHECK(f.player->channelName() == QStringLiteral("Test Channel 2"));
}

namespace {

  // The player as in the application without TV mode: under the shell's
  // arrow navigation, Theme.gamepadInput following InputMode (as AppShell
  // binds it), two pages for Back to leave, and a gamepad through the
  // InputRouter.
  struct GamepadFixture : Fixture {
    GamepadFixture() {
      ui::InputMode::instance()->setGamepad(false);
      QQmlComponent component(&engine);
      component.setData(R"(
import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Shell
Item {
  SpatialNavigation.enabled: true
  Binding { target: Theme; property: "gamepadInput"; value: InputMode.gamepad }
}
)",
                        QUrl(QStringLiteral("qrc:/gamepad-player.qml")));
      shell.reset(qobject_cast<QQuickItem*>(component.create()));
      REQUIRE_MESSAGE(shell != nullptr, component.errorString().toStdString());
      shell->setParentItem(window.contentItem());
      shell->setSize(QSizeF(1280, 720));
      page->setParentItem(shell.get());
      navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
      REQUIRE(navigator != nullptr);
      const QUrl placeholder(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml"));
      navigator->setPlaceholderPage(placeholder);
      navigator->registerPage(QStringLiteral("home"), placeholder);
      navigator->registerPage(QStringLiteral("player"), placeholder);
      navigator->reset(QStringLiteral("home"));
      navigator->navigate(QStringLiteral("player"));
      router.setWindow(&window);
    }
    ~GamepadFixture() {
      ui::InputMode::instance()->setGamepad(false);
      page->setParentItem(window.contentItem());
      shell.reset();
    }

    void press(platform::InputAction action) { router.route(action, false); }
    QString focused() const {
      const QQuickItem* item = window.activeFocusItem();
      return item ? item->objectName() : QString();
    }
    // Presses the arrow until the control named has the focus; false after
    // `most` presses.
    bool walkTo(platform::InputAction arrow, const char* name, int most = 20) {
      for (int i = 0; i < most; ++i) {
        if (focused() == QLatin1String(name)) return true;
        press(arrow);
      }
      return focused() == QLatin1String(name);
    }

    std::unique_ptr<QQuickItem> shell;
    ui::Navigator* navigator = nullptr;
    ui::InputRouter router;
  };

} // namespace

TEST_CASE("A gamepad without TV mode reaches every control and menu of the player; the keyboard keeps its keys") {
  test::FakeServer server([](const test::HttpRequest& r) {
    const auto json = [](const char* body) { return test::HttpResponse{200, QByteArray(body), "application/json", 0}; };
    if (r.path == QStringLiteral("/Shows/series/Episodes"))
      return json(R"({"TotalRecordCount": 2, "Items": [
        {"Id": "episode", "Name": "First storm", "Type": "Episode", "ParentIndexNumber": 1, "IndexNumber": 1,
         "RunTimeTicks": 28800000000, "UserData": {"Played": false}},
        {"Id": "e12", "Name": "Fog", "Type": "Episode", "ParentIndexNumber": 1, "IndexNumber": 2,
         "RunTimeTicks": 28800000000, "UserData": {"Played": false}}]})");
    return test::HttpResponse{404, {}, {}, 0};
  });
  using platform::InputAction;
  GamepadFixture f;
  QQuickWindow& window = f.window;
  f.client.setServerUrl(server.url());
  f.client.setSession(QStringLiteral("token"), QStringLiteral("user"));
  f.open(false, QStringLiteral("episode"), api::PlayMethod::DirectPlay, QStringLiteral("series"));
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  REQUIRE(waitFor([&] { return f.player->episodes().size() == 2; }, 5000));
  window.requestActivate();
  REQUIRE(QTest::qWaitForWindowActive(&window));
  f.page->forceActiveFocus();
  ui::InputMode* mode = ui::InputMode::instance();

  // A keyboard: Down is the volume, as before.
  CHECK(f.page->property("tvMode").toBool() == false);
  QTest::keyClick(&window, Qt::Key_Down);
  CHECK(f.player->volume() == 95);
  CHECK_FALSE(mode->gamepad());
  CHECK(window.activeFocusItem() == f.page);

  // The gamepad: A plays and pauses.
  f.press(InputAction::Select);
  CHECK(mode->gamepad());
  CHECK(f.page->property("focusDriven").toBool());
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));
  f.press(InputAction::Select);
  REQUIRE(waitFor([&] { return !f.player->paused(); }, 2000));
  f.press(InputAction::Select);
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));

  // Down: the display, the timeline focused; the volume stays.
  f.page->setProperty("osdVisible", false);
  f.press(InputAction::Down);
  CHECK(f.page->property("osdVisible").toBool());
  CHECK(f.focused() == QStringLiteral("timeline"));
  CHECK(f.player->volume() == 95);
  // Down again: the row of buttons; along it every control, the volume
  // slider not a trap.
  f.press(InputAction::Down);
  QQuickItem* focused = window.activeFocusItem();
  REQUIRE(focused != nullptr);
  CHECK(focused != f.page);
  CHECK(within(focused, f.page));
  CHECK(f.walkTo(InputAction::Left, "playPause"));
  // From the first control of the row (before play: the step back).
  for (int i = 0; i < 5; ++i) f.press(InputAction::Left);
  QSet<QString> reached;
  for (int i = 0; i < 20; ++i) {
    reached.insert(f.focused());
    f.press(InputAction::Right);
  }
  CAPTURE(QStringList(reached.begin(), reached.end()).join(QLatin1Char(' ')).toStdString());
  for (const char* name : {"playPause", "stepBack", "stepForward", "mute", "volume", "tracksButton", "speedButton",
                           "episodes", "tuneButton"})
    CHECK(reached.contains(QLatin1String(name)));
  // Up and Down on the volume slider are the volume.
  REQUIRE(f.walkTo(InputAction::Left, "volume"));
  f.press(InputAction::Up);
  CHECK(f.player->volume() == 100);
  f.press(InputAction::Down);
  CHECK(f.player->volume() == 95);
  CHECK(f.focused() == QStringLiteral("volume"));

  // Audio and subtitles: A opens the menu with its first row focused;
  // Down moves inside it; B closes it, back on the button.
  REQUIRE(f.walkTo(InputAction::Right, "tracksButton"));
  QQuickItem* tracks = window.activeFocusItem();
  f.press(InputAction::Select);
  CHECK(f.page->property("openMenu").toString() == QLatin1String("subtitles"));
  CHECK(window.activeFocusItem() != tracks);
  CHECK(within(window.activeFocusItem(), f.page));
  f.press(InputAction::Down);
  CHECK(f.page->property("openMenu").toString() == QLatin1String("subtitles"));
  CHECK(window.activeFocusItem() != tracks);
  CHECK(within(window.activeFocusItem(), f.page));
  // A on a subtitle chooses it and closes the menu.
  f.press(InputAction::Select);
  CHECK(f.page->property("openMenu").toString().isEmpty());
  CHECK(window.activeFocusItem() == tracks);
  f.press(InputAction::Select);
  CHECK(f.page->property("openMenu").toString() == QLatin1String("subtitles"));
  f.press(InputAction::Back);
  CHECK(f.page->property("openMenu").toString().isEmpty());
  CHECK(window.activeFocusItem() == tracks);
  CHECK(f.navigator->depth() == 2);

  // The speed: its own menu over its button, the speed in use focused; A
  // chooses and closes it, back on the button.
  REQUIRE(f.walkTo(InputAction::Right, "speedButton"));
  f.press(InputAction::Select);
  CHECK(f.page->property("openMenu").toString() == QLatin1String("speed"));
  CHECK(f.focused() == QStringLiteral("speed1"));
  f.press(InputAction::Down);
  CHECK(f.focused() == QStringLiteral("speed1.25"));
  f.press(InputAction::Select);
  CHECK(f.page->property("openMenu").toString().isEmpty());
  CHECK(f.focused() == QStringLiteral("speedButton"));
  REQUIRE(waitFor([&] { return std::abs(f.player->baseRate() - 1.25) < 0.001; }, 2000));
  f.player->setRate(1);

  // Episodes, on the right after the speed: the sheet, focused, with the
  // gamepad's hints.
  REQUIRE(f.walkTo(InputAction::Right, "episodes"));
  f.press(InputAction::Select);
  CHECK(f.page->property("openMenu").toString() == QLatin1String("episodes"));
  CHECK(within(window.activeFocusItem(), f.page));
  CHECK(f.focused() != QStringLiteral("episodes"));
  QQuickItem* hints = find(f.page, "episodesHints");
  REQUIRE(hints != nullptr);
  CHECK(hints->isVisible());
  f.press(InputAction::Back);
  CHECK(f.page->property("openMenu").toString().isEmpty());
  CHECK(f.focused() == QStringLiteral("episodes"));

  // Player settings, from its button and from View (Menu).
  REQUIRE(f.walkTo(InputAction::Right, "tuneButton"));
  f.press(InputAction::Select);
  CHECK(f.page->property("openMenu").toString() == QLatin1String("tune"));
  CHECK(f.focused() != QStringLiteral("tuneButton"));
  CHECK(within(window.activeFocusItem(), f.page));
  f.press(InputAction::Back);
  CHECK(f.focused() == QStringLiteral("tuneButton"));
  f.press(InputAction::Menu);
  CHECK(f.page->property("openMenu").toString() == QLatin1String("tune"));
  CHECK(within(window.activeFocusItem(), find(f.page, "tuneMenu")));
  // A gamepad has no right click: the statistics stay in the menu.
  CHECK(find(find(f.page, "tuneMenu"), "tuneStats")->isVisible());
  f.press(InputAction::Back);
  CHECK(f.page->property("openMenu").toString().isEmpty());

  // B: off the display, the page has the keys; A plays.
  f.press(InputAction::Back);
  CHECK(window.activeFocusItem() == f.page);
  CHECK(f.navigator->depth() == 2);
  f.press(InputAction::Select);
  REQUIRE(waitFor([&] { return !f.player->paused(); }, 2000));

  // A keyboard key hands back: Up is the volume again.
  QTest::keyClick(&window, Qt::Key_Up);
  CHECK_FALSE(mode->gamepad());
  CHECK_FALSE(f.page->property("focusDriven").toBool());
  CHECK(f.player->volume() == 100);

  // B with the display hidden leaves the player.
  f.page->setProperty("osdVisible", false);
  f.press(InputAction::Back);
  CHECK(f.navigator->depth() == 1);
}

TEST_CASE("Right-click on the video shows the statistics; I hides them; a transcode names its reasons") {
  Fixture f;
  f.open(false, QStringLiteral("episode"), api::PlayMethod::Transcode);
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  // Without mpv only what the server said.
  const QVariantMap stats = f.player->stats();
  CHECK(stats.value(QStringLiteral("method")).toString() == QStringLiteral("Transcode"));
  CHECK(stats.value(QStringLiteral("transcodeReasons")).toString() ==
        QStringLiteral("VideoCodecNotSupported,SubtitleCodecNotSupported"));

  QQuickItem* overlay = find(f.page, "statsOverlay");
  REQUIRE(overlay != nullptr);
  CHECK_FALSE(f.page->property("statsShown").toBool());
  QObject* menu = f.page->findChild<QObject*>(QStringLiteral("videoContextMenu"));
  REQUIRE(menu != nullptr);

  // A right click opens the video's menu and does not pause.
  const QPoint middle(640, 300);
  QTest::mouseMove(&f.window, middle);
  QTest::mouseClick(&f.window, Qt::RightButton, Qt::NoModifier, middle);
  REQUIRE(waitFor([&] { return menu->property("visible").toBool(); }, 2000));
  CHECK(menu->property("entries").toStringList() == QStringList{QStringLiteral("Stats")});
  QMetaObject::invokeMethod(menu, "close");
  QMetaObject::invokeMethod(menu, "activated", Q_ARG(int, 0));
  REQUIRE(waitFor([&] { return f.page->property("statsShown").toBool() && find(f.page, "statsGrid") != nullptr; }, 2000));
  CHECK_FALSE(f.player->paused());

  // The lines name the play method and its reasons.
  QStringList values;
  const std::function<void(QQuickItem*)> collect = [&](QQuickItem* item) {
    if (item->objectName() == QLatin1String("statValue")) values << item->property("text").toString();
    for (QQuickItem* child : item->childItems()) collect(child);
  };
  REQUIRE(waitFor([&] {
    values.clear();
    collect(overlay);
    return !values.isEmpty();
  }, 2000));
  CHECK(values.contains(QStringLiteral("Transcoding on the server")));
  CHECK(values.contains(QStringLiteral("Video codec, Subtitle format")));
  if (const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS"); !dir.isEmpty()) {
    QTest::qWait(300);
    f.window.grabWindow().save(dir + QStringLiteral("/player-stats.png"));
  }

  // I hides them and shows them again.
  f.page->forceActiveFocus();
  const auto press = [&](int key) {
    QKeyEvent pressEvent(QEvent::KeyPress, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&f.window, &pressEvent);
    QKeyEvent releaseEvent(QEvent::KeyRelease, key, Qt::NoModifier);
    QCoreApplication::sendEvent(&f.window, &releaseEvent);
  };
  press(Qt::Key_I);
  CHECK_FALSE(f.page->property("statsShown").toBool());
  CHECK(find(f.page, "statsGrid") == nullptr);
  press(Qt::Key_I);
  CHECK(f.page->property("statsShown").toBool());
  CHECK(menu->property("entries").toStringList() == QStringList{QStringLiteral("Hide stats")});
}

TEST_CASE("The player settings show the focus frame only after keys, not after the mouse") {
  // A page of the settings opened with the mouse, then the way back with
  // the mouse: no row shows the focus frame (it showed on Quality). Escape,
  // a key, brings the frame back to the list.
  ui::InputMode::instance()->setGamepad(false);
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading(); }, 5000));

  const auto click = [&](QQuickItem* item) {
    const auto centre = [item] { return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint(); };
    // The bar may fade on a slow machine: the first move brings it back,
    // the second reaches the button once it is shown. The row may still
    // be fitting itself (the duration arrives late): wait until the
    // button stays put.
    QTest::mouseMove(&f.window, centre() + QPoint(0, 2));
    REQUIRE(waitFor([&] { return f.page->property("osdShown").toBool() && item->isVisible(); }, 2000));
    QPoint at = centre();
    REQUIRE(waitFor([&] {
      QTest::qWait(100);
      const QPoint now = centre();
      const bool still = now == at;
      at = now;
      return still;
    }, 3000));
    QTest::mouseMove(&f.window, at);
    QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, at);
  };
  // Whether a visible row or button of the menu shows the focus frame.
  const std::function<QString(QQuickItem*)> framed = [&](QQuickItem* item) -> QString {
    if (item->isVisible() && item->property("visualFocus").toBool())
      return item->objectName().isEmpty() ? QStringLiteral("(unnamed)") : item->objectName();
    for (QQuickItem* child : item->childItems())
      if (const QString name = framed(child); !name.isEmpty()) return name;
    return {};
  };

  QQuickItem* tuneButton = find(f.page, "tuneButton");
  REQUIRE(tuneButton != nullptr);
  QTest::mouseMove(&f.window, QPoint(640, 300));
  REQUIRE(waitFor([&] { return tuneButton->isVisible() && tuneButton->opacity() > 0.99; }, 2000));
  click(tuneButton);
  QQuickItem* tune = nullptr;
  REQUIRE(waitFor([&] { return (tune = find(f.page, "tuneMenu")) != nullptr; }, 2000));
  CHECK(framed(tune).isEmpty());
  // JFD_UI_SCREENSHOTS=<dir> keeps a picture of the menu for review.
  if (const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS"); !dir.isEmpty()) {
    QTest::qWait(300);
    f.window.grabWindow().save(dir + QStringLiteral("/player-tune.png"));
  }
  // Discord's switch lives in the main settings; the statistics show for
  // the mouse too. The speed has its own button, not a row here.
  CHECK(find(tune, "tuneDiscordHidden") == nullptr);
  REQUIRE(find(tune, "tuneStats") != nullptr);
  CHECK(find(tune, "tuneStats")->isVisible());
  CHECK(find(tune, "tuneSpeed") == nullptr);

  // Quality, then back, both with the mouse.
  QQuickItem* qualityRow = find(tune, "tuneQuality");
  REQUIRE(qualityRow != nullptr);
  click(qualityRow);
  CHECK(tune->property("section").toString() == QStringLiteral("quality"));
  QTest::qWait(50);
  CHECK(framed(tune).isEmpty());
  click(find(tune, "tuneBack"));
  CHECK(tune->property("section").toString().isEmpty());
  QTest::qWait(50);
  CHECK(framed(tune).isEmpty());

  // The keys still reach the menu, and a key shows the frame.
  click(qualityRow);
  QTest::qWait(50);
  CHECK(tune->property("section").toString() == QStringLiteral("quality"));
  REQUIRE(f.window.activeFocusItem() != nullptr);
  QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(&f.window, &escape);
  QKeyEvent escapeUp(QEvent::KeyRelease, Qt::Key_Escape, Qt::NoModifier);
  QCoreApplication::sendEvent(&f.window, &escapeUp);
  CHECK(tune->property("section").toString().isEmpty());
  CHECK(waitFor([&] { return framed(tune) == QStringLiteral("tuneQuality"); }, 1000));
}

TEST_CASE("The speed button opens its own menu over itself; each menu stands over its own button") {
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  const auto click = [&](QQuickItem* item) {
    const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
    QTest::mouseMove(&f.window, at);
    QTest::mouseClick(&f.window, Qt::LeftButton, Qt::NoModifier, at);
  };
  const auto centreX = [](QQuickItem* item) { return item->mapToScene(QPointF(item->width() / 2, 0)).x(); };
  QQuickItem* speed = find(f.page, "speedButton");
  QQuickItem* tuneButton = find(f.page, "tuneButton");
  REQUIRE(speed != nullptr);
  REQUIRE(tuneButton != nullptr);
  QTest::mouseMove(&f.window, QPoint(640, 300));
  REQUIRE(waitFor([&] { return speed->isVisible() && speed->opacity() > 0.99; }, 2000));

  // The speed button: the speeds, the one in use checked, over the button.
  click(speed);
  CHECK(f.page->property("openMenu").toString() == QStringLiteral("speed"));
  QQuickItem* menu = nullptr;
  REQUIRE(waitFor([&] { return (menu = find(f.page, "speedMenu")) != nullptr; }, 2000));
  CHECK(find(f.page, "tuneMenu") == nullptr);
  for (const char* name : {"speed0.5", "speed0.75", "speed1", "speed1.25", "speed1.5", "speed1.75", "speed2"})
    CHECK(find(menu, name) != nullptr);
  CHECK(find(menu, "speed1")->property("selected").toBool());
  QTest::qWait(50);
  CHECK(centreX(menu) == doctest::Approx(centreX(speed)).epsilon(0.01));
  CHECK(menu->mapToScene(QPointF(0, menu->height())).y() <= speed->mapToScene(QPointF(0, 0)).y());
  if (const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS"); !dir.isEmpty()) {
    QTest::qWait(300);
    f.window.grabWindow().save(dir + QStringLiteral("/player-speed-menu.png"));
  }
  // A choice applies and closes the menu; the button shows the speed.
  click(find(menu, "speed1.5"));
  REQUIRE(waitFor([&] { return std::abs(f.player->baseRate() - 1.5) < 0.001; }, 2000));
  CHECK(f.page->property("openMenu").toString().isEmpty());
  REQUIRE(waitFor([&] { return speed->property("text").toString() == QStringLiteral("1.5×"); }, 2000));

  // The gear: the settings alone, over the gear. The speed button then
  // switches to its own menu instead of closing the settings.
  click(tuneButton);
  CHECK(f.page->property("openMenu").toString() == QStringLiteral("tune"));
  QQuickItem* tune = nullptr;
  REQUIRE(waitFor([&] { return (tune = find(f.page, "tuneMenu")) != nullptr; }, 2000));
  QTest::qWait(50);
  // Centred over the gear unless the window's edge is nearer.
  const double right = f.page->width() - tune->width() - 12;
  CHECK(tune->mapToScene(QPointF(0, 0)).x() ==
        doctest::Approx(std::min(right, centreX(tuneButton) - tune->width() / 2)).epsilon(0.01));
  click(speed);
  CHECK(f.page->property("openMenu").toString() == QStringLiteral("speed"));
  click(speed);
  CHECK(f.page->property("openMenu").toString().isEmpty());
  f.player->setRate(1);
}

TEST_CASE("The wheel on the speed button steps the speed, on the volume the volume; nothing seeks") {
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  f.player->togglePause();
  REQUIRE(waitFor([&] { return f.player->paused(); }, 2000));
  const double position = f.player->position();
  const auto wheel = [&](QQuickItem* item, QPoint angle, QPoint pixels = {}) {
    // The speed button widens with a speed written beside the dial: let
    // the bar lay itself out before aiming at it again.
    QTest::qWait(50);
    const QPointF at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    QTest::mouseMove(&f.window, at.toPoint());
    QWheelEvent event(at, f.window.mapToGlobal(at), pixels, angle, Qt::NoButton, Qt::NoModifier,
                      pixels.isNull() ? Qt::NoScrollPhase : Qt::ScrollUpdate, false);
    QCoreApplication::sendEvent(&f.window, &event);
  };
  QQuickItem* speed = find(f.page, "speedButton");
  QQuickItem* volume = find(f.page, "volume");
  QQuickItem* mute = find(f.page, "mute");
  REQUIRE(speed != nullptr);
  REQUIRE(volume != nullptr);
  REQUIRE(mute != nullptr);
  REQUIRE(waitFor([&] { return speed->isVisible() && speed->opacity() > 0.99; }, 2000));

  // Up: faster, one step of the menu's list per notch; down: slower; held
  // at the ends.
  wheel(speed, QPoint(0, 120));
  REQUIRE(waitFor([&] { return f.player->baseRate() == doctest::Approx(1.25); }, 2000));
  wheel(speed, QPoint(0, 240));
  REQUIRE(waitFor([&] { return f.player->baseRate() == doctest::Approx(1.75); }, 2000));
  wheel(speed, QPoint(0, 360));
  REQUIRE(waitFor([&] { return f.player->baseRate() == doctest::Approx(2); }, 2000));
  wheel(speed, QPoint(0, -120));
  REQUIRE(waitFor([&] { return f.player->baseRate() == doctest::Approx(1.75); }, 2000));
  for (int i = 0; i < 8; ++i)
    wheel(speed, QPoint(0, -120));
  REQUIRE(waitFor([&] { return f.player->baseRate() == doctest::Approx(0.5); }, 2000));
  // A high-resolution wheel: half notches add up to a step.
  wheel(speed, QPoint(0, 60));
  QTest::qWait(100);
  CHECK(f.player->baseRate() == doctest::Approx(0.5));
  wheel(speed, QPoint(0, 60));
  REQUIRE(waitFor([&] { return f.player->baseRate() == doctest::Approx(0.75); }, 2000));
  f.player->setRate(1);
  REQUIRE(waitFor([&] { return f.player->baseRate() == doctest::Approx(1); }, 2000));

  // The volume, on its slider or the mute button: 5 per notch.
  REQUIRE(f.player->volume() == 100);
  wheel(volume, QPoint(0, -120));
  CHECK(f.player->volume() == 95);
  wheel(mute, QPoint(0, -240));
  CHECK(f.player->volume() == 85);
  wheel(volume, QPoint(0, 120));
  CHECK(f.player->volume() == 90);
  // A touchpad: 40 px a step.
  wheel(volume, QPoint(0, -20), QPoint(0, -20));
  CHECK(f.player->volume() == 90);
  wheel(volume, QPoint(0, -20), QPoint(0, -20));
  CHECK(f.player->volume() == 85);
  // Over the video too, as in most desktop players.
  wheel(find(f.page, "videoArea"), QPoint(0, 120));
  CHECK(f.player->volume() == 90);

  QTest::qWait(200);
  CHECK(std::abs(f.player->position() - position) < 0.5);
  CHECK(f.player->paused());
}

TEST_CASE("The timeline shows what is buffered as a fainter band behind the played part") {
  Fixture f;
  f.open();
  REQUIRE(waitFor([&] { return f.player->active() && !f.player->loading() && f.player->position() > 0.2; }, 5000));
  QQuickItem* timeline = find(f.page, "timeline");
  QQuickItem* band = find(timeline, "loadedBand");
  REQUIRE(band != nullptr);
  // The virtual backend has no mpv: nothing is said to be buffered.
  CHECK(f.player->bufferedSeconds() == 0);
  CHECK_FALSE(band->isVisible());
  // Loaded up to 450 s of 600: three quarters of the line, behind the
  // played part.
  timeline->setProperty("loadedValue", 450.0);
  QQuickItem* track = band->parentItem();
  CHECK(band->isVisible());
  CHECK(band->width() == doctest::Approx(track->width() * 0.75).epsilon(0.01));
  CHECK(track->childItems().indexOf(band) < track->childItems().size() - 1);
  // JFD_UI_SCREENSHOTS=<dir> keeps a picture of it for review.
  const QString shots = qEnvironmentVariable("JFD_UI_SCREENSHOTS");
  if (!shots.isEmpty()) {
    f.player->seek(200);
    REQUIRE(waitFor([&] { return f.player->position() > 199; }, 3000));
    f.page->setProperty("osdVisible", true);
    // The model's binding came back with the position: set it again.
    timeline->setProperty("loadedValue", 450.0);
    QTest::qWait(300);
    f.window.grabWindow().save(shots + QStringLiteral("/player-1280-buffered.png"));
  }
}
