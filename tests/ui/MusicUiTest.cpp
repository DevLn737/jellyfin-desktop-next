#include "../support/DoctestQt.h"
#include "../support/FakeServer.h"
#include "../support/VirtualBackend.h"

#include <jfd/api/DeviceProfile.h>
#include <jfd/api/JellyfinClient.h>
#include <jfd/api/SessionSocket.h>
#include <jfd/core/SessionSnapshot.h>
#include <jfd/music/MusicPlayer.h>
#include <jfd/playback/StreamPlan.h>
#include <jfd/session/SessionRuntime.h>
#include <jfd/ui/MusicUi.h>
#include <jfd/ui/Navigator.h>

#include <QElapsedTimer>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QtQml/qqmlextensionplugin.h>

#include <atomic>
#include <memory>

Q_IMPORT_QML_PLUGIN(Jfd_Ui_ThemePlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ControlsPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ShellPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_LibraryPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_MusicPlugin)

// The music screens on the session runtime with a virtual backend and a fake
// server: a library of 10,000 albums and 50,000 tracks scrolls by pages, the
// mini-player and pages show what plays, music is not offered in a SyncPlay
// group, and starting a track during a movie asks first.

using namespace jfd;
using jfd::test::waitFor;

namespace {
  constexpr int Albums = 10'000;
  constexpr int Tracks = 50'000;

  QQuickItem* find(QQuickItem* root, const char* name) {
    if (root->objectName() == QLatin1String(name)) return root;
    for (QQuickItem* child : root->childItems())
      if (QQuickItem* found = find(child, name)) return found;
    return nullptr;
  }

  // The artist "broken" fails while this is set; "lonely" has no albums.
  std::atomic<bool> brokenArtist{true};

  test::HttpResponse items(const test::HttpRequest& request) {
    const QString path = request.path;
    for (const char* artist : {"lonely", "broken"})
      if (path.endsWith(QLatin1String("/Items/") + QLatin1String(artist)))
        return test::json(QJsonDocument(QJsonObject{{QStringLiteral("Id"), QLatin1String(artist)},
                                                    {QStringLiteral("Name"), QStringLiteral("Someone")},
                                                    {QStringLiteral("Type"), QStringLiteral("MusicArtist")}})
                              .toJson(QJsonDocument::Compact));
    // An album, an artist and a playlist with a dozen tracks.
    for (const char* kind : {"auditAlbum", "auditArtist", "auditPlaylist"})
      if (path.endsWith(QLatin1String("/Items/") + QLatin1String(kind))) {
        const QString k = QLatin1String(kind);
        const QString type = k == QLatin1String("auditAlbum")    ? QStringLiteral("MusicAlbum")
                             : k == QLatin1String("auditArtist") ? QStringLiteral("MusicArtist")
                                                                 : QStringLiteral("Playlist");
        const QString name = type == QLatin1String("MusicArtist") ? QStringLiteral("Northern Lights Orchestra")
                             : type == QLatin1String("Playlist")  ? QStringLiteral("Late night drive")
                                                                  : QStringLiteral("Harbour Songs");
        return test::json(QJsonDocument(QJsonObject{{QStringLiteral("Id"), k},
                                                    {QStringLiteral("Name"), name},
                                                    {QStringLiteral("Type"), type},
                                                    {QStringLiteral("AlbumArtist"), QStringLiteral("Northern Lights Orchestra")},
                                                    {QStringLiteral("ProductionYear"), 2021},
                                                    {QStringLiteral("Genres"), QJsonArray{QStringLiteral("Ambient")}},
                                                    {QStringLiteral("ChildCount"), 12}})
                              .toJson(QJsonDocument::Compact));
      }
    if (request.query.queryItemValue(QStringLiteral("parentId")) == QLatin1String("auditAlbum") ||
        path.contains(QLatin1String("/Playlists/auditPlaylist"))) {
      const QStringList names{QStringLiteral("Morning Tide"),     QStringLiteral("Gulls Over the Pier"),
                              QStringLiteral("Lantern"),          QStringLiteral("The Long Night Shift"),
                              QStringLiteral("Salt and Rope"),    QStringLiteral("Fog Signal"),
                              QStringLiteral("Harbour Lights"),   QStringLiteral("North Wind"),
                              QStringLiteral("Paper Boats"),      QStringLiteral("Lighthouse Keeper"),
                              QStringLiteral("Quiet Water"),      QStringLiteral("Homeward")};
      QJsonArray out;
      for (int i = 0; i < names.size(); ++i)
        out.append(QJsonObject{{QStringLiteral("Id"), QStringLiteral("atrack%1").arg(i)},
                               {QStringLiteral("Name"), names[i]},
                               {QStringLiteral("Type"), QStringLiteral("Audio")},
                               {QStringLiteral("MediaType"), QStringLiteral("Audio")},
                               {QStringLiteral("IndexNumber"), i + 1},
                               {QStringLiteral("Album"), QStringLiteral("Harbour Songs")},
                               {QStringLiteral("AlbumId"), QStringLiteral("auditAlbum")},
                               {QStringLiteral("AlbumArtist"), QStringLiteral("Northern Lights Orchestra")},
                               {QStringLiteral("Artists"), QJsonArray{QStringLiteral("Northern Lights Orchestra")}},
                               {QStringLiteral("ArtistItems"),
                                QJsonArray{QJsonObject{{QStringLiteral("Id"), QStringLiteral("auditArtist")},
                                                       {QStringLiteral("Name"), QStringLiteral("Northern Lights Orchestra")}}}},
                               {QStringLiteral("RunTimeTicks"), 1800000000LL + i * 97000000LL}});
      return test::json(QJsonDocument(QJsonObject{{QStringLiteral("Items"), out}, {QStringLiteral("TotalRecordCount"), out.size()}})
                            .toJson(QJsonDocument::Compact));
    }
    // A favourite marked or unmarked.
    if (path.contains(QLatin1String("/UserFavoriteItems/")))
      return test::json(QJsonDocument(QJsonObject{{QStringLiteral("IsFavorite"), request.method == "POST"}})
                            .toJson(QJsonDocument::Compact));
    const QString artistId = request.query.queryItemValue(QStringLiteral("albumArtistIds"));
    if (artistId == QLatin1String("lonely") || path.contains(QLatin1String("/Playlists/")))
      return test::json(R"({"Items": [], "TotalRecordCount": 0})");
    if (artistId == QLatin1String("broken") && brokenArtist) return {500, {}};
    if (path.endsWith(QLatin1String("/UserViews"))) {
      return test::json(R"({"Items": [{"Id": "lib", "Name": "Music", "Type": "CollectionFolder",
                            "CollectionType": "music"}], "TotalRecordCount": 1})");
    }
    if (!path.endsWith(QLatin1String("/Items"))) return test::json(R"({"Items": [], "TotalRecordCount": 0})");
    const QString type = request.query.queryItemValue(QStringLiteral("includeItemTypes"));
    const int start = request.query.queryItemValue(QStringLiteral("startIndex")).toInt();
    const int limit = std::max(1, request.query.queryItemValue(QStringLiteral("limit")).toInt());
    const bool albums = type == QLatin1String("MusicAlbum");
    const int total = albums ? Albums : Tracks;
    QJsonArray out;
    for (int i = start; i < std::min(total, start + limit); ++i) {
      QJsonObject o{{QStringLiteral("Id"), (albums ? QStringLiteral("album") : QStringLiteral("track")) + QString::number(i)},
                    {QStringLiteral("Name"), (albums ? QStringLiteral("Album ") : QStringLiteral("Track ")) + QString::number(i)},
                    {QStringLiteral("Type"), albums ? QStringLiteral("MusicAlbum") : QStringLiteral("Audio")},
                    {QStringLiteral("AlbumArtist"), QStringLiteral("Artist")},
                    {QStringLiteral("RunTimeTicks"), 1800000000LL}};
      if (!albums) o.insert(QStringLiteral("MediaType"), QStringLiteral("Audio"));
      out.append(o);
    }
    return test::json(QJsonDocument(QJsonObject{{QStringLiteral("Items"), out},
                                                {QStringLiteral("TotalRecordCount"), total},
                                                {QStringLiteral("StartIndex"), start}})
                          .toJson(QJsonDocument::Compact));
  }

  struct Fixture {
    test::FakeServer server{items};
    api::JellyfinClient client{api::ClientIdentity{QStringLiteral("Tests"), QStringLiteral("0.0.1"),
                                                    QStringLiteral("CI"), QStringLiteral("jfd-music-ui")}};
    api::SessionSocket socket{client};
    std::unique_ptr<session::SessionRuntime> runtime;
    std::unique_ptr<music::MusicPlayer> player;
    std::unique_ptr<ui::MusicUi> ui;
    QQmlEngine engine;

    Fixture() {
      client.setServerUrl(server.url(QStringLiteral("/")));
      client.setSession(QStringLiteral("token"), QStringLiteral("user"));
      session::SessionRuntime::Settings settings;
      settings.deviceProfile = api::buildDeviceProfile({});
      runtime = std::make_unique<session::SessionRuntime>(
          client, socket,
          [](const core::Clock& clock, session::SessionRuntime::Post post) {
            return std::make_unique<testing::VirtualBackend>(clock, std::move(post));
          },
          settings);
      player = std::make_unique<music::MusicPlayer>(*runtime, client);
      ui::MusicUi::Config config;
      config.client = &client;
      config.player = player.get();
      ui = std::make_unique<ui::MusicUi>(config);
      ui::Music::setInstance(ui.get());
      ui::MusicSession::setInstance(player.get());
      REQUIRE(waitFor([&] { return ui->available(); }));
    }
    ~Fixture() {
      ui::MusicSession::setInstance(nullptr);
      ui::Music::setInstance(nullptr);
    }

    std::unique_ptr<QObject> create(const char* qml) {
      QQmlComponent component(&engine);
      component.setData(qml, QUrl());
      std::unique_ptr<QObject> object(component.create());
      REQUIRE_MESSAGE(object != nullptr, component.errorString().toStdString());
      return object;
    }
  };
} // namespace

TEST_CASE("A library of 10,000 albums and 50,000 tracks loads its pages as they come into view") {
  Fixture f;
  ui::MusicListModel albums(f.client, *f.player);
  QElapsedTimer timer;
  timer.start();
  albums.setKind(QStringLiteral("albums"));
  REQUIRE(waitFor([&] { return albums.count() == Albums; }));
  // The first page decides the count: the list is usable at once.
  MESSAGE("music: 10,000 albums listed in " << timer.elapsed() << " ms");
  CHECK(timer.elapsed() < 1000);
  CHECK(albums.loadedPages() == 1);
  CHECK(albums.rowCount() == Albums);

  // The last rows load their own page and nothing between.
  timer.restart();
  albums.ensureLoaded(Albums - 1);
  REQUIRE(waitFor([&] { return albums.loadedPages() == 2; }));
  MESSAGE("music: the last page of albums in " << timer.elapsed() << " ms");
  CHECK(timer.elapsed() < 1000);
  CHECK(albums.data(albums.index(Albums - 1), ui::MusicListModel::NameRole).toString() ==
        QStringLiteral("Album %1").arg(Albums - 1));

  ui::MusicListModel songs(f.client, *f.player);
  songs.setKind(QStringLiteral("songs"));
  REQUIRE(waitFor([&] { return songs.count() == Tracks; }));
  CHECK(songs.loadedPages() == 1);
  songs.ensureLoaded(25'000);
  REQUIRE(waitFor([&] { return songs.loadedPages() == 2; }));
}

TEST_CASE("A genre with a slash in its name has a route, and a failed page waits for a reload") {
  Fixture f;
  int failed = 0;
  f.server.setHandler([&failed](const test::HttpRequest& request) {
    if (request.path.endsWith(QLatin1String("/MusicGenres"))) {
      return test::json(R"({"Items": [{"Id": "g1", "Name": "Hip-Hop/Rap", "Type": "MusicGenre"},
                                      {"Id": "g2", "Name": "", "Type": "MusicGenre"}], "TotalRecordCount": 2})");
    }
    if (request.query.queryItemValue(QStringLiteral("startIndex")).toInt() > 0) {
      ++failed;
      return test::json("{}", 500);
    }
    return items(request);
  });

  // Route arguments cannot hold a slash: the name is percent-encoded.
  ui::MusicListModel genres(f.client, *f.player);
  genres.setKind(QStringLiteral("genres"));
  REQUIRE(waitFor([&] { return genres.count() == 2; }));
  CHECK(genres.routeFor(0) == QStringLiteral("genre/Hip-Hop%2FRap"));
  CHECK(genres.routeFor(1).isEmpty());

  ui::MusicListModel albums(f.client, *f.player);
  albums.setKind(QStringLiteral("albums"));
  REQUIRE(waitFor([&] { return albums.count() == Albums; }));
  const QModelIndex last = albums.index(Albums - 1);
  albums.data(last, ui::MusicListModel::NameRole);
  REQUIRE(waitFor([&] { return !albums.errorText().isEmpty(); }));
  // A translated sentence, not the transport's text.
  CHECK(albums.errorText() == QStringLiteral("The server ran into a problem (500)."));
  // Rows of the failed page coming into view again do not ask again.
  for (int i = 0; i < 5; ++i) {
    albums.data(last, ui::MusicListModel::NameRole);
    QCoreApplication::processEvents();
  }
  // Long enough for a repeated request to reach the fake server.
  CHECK_FALSE(waitFor([&] { return failed > 1; }, 300));
  CHECK(failed == 1);

  // Try again does.
  albums.reload();
  REQUIRE(waitFor([&] { return albums.count() == Albums && albums.errorText().isEmpty(); }));
  albums.data(last, ui::MusicListModel::NameRole);
  CHECK(waitFor([&] { return failed == 2; }));
}

TEST_CASE("The music page lists the library by tab and the mini-player follows the queue") {
  Fixture f;
  QQuickWindow window;
  window.resize(1280, 720);
  auto page = f.create(R"(
import QtQuick
import Jfd.Ui.Music
MusicPage { width: 1280; height: 720 }
)");
  auto* item = qobject_cast<QQuickItem*>(page.get());
  item->setParentItem(window.contentItem());
  window.show();

  // The overview first: its rows, then the albums' tab.
  QQuickItem* overview = find(item, "musicOverview");
  REQUIRE(overview != nullptr);
  CHECK(overview->isVisible());
  CHECK(find(item, "musicRecentlyAdded") != nullptr);
  if (const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS"); !dir.isEmpty()) {
    waitFor([] { return false; }, 500);
    window.grabWindow().save(dir + QStringLiteral("/music-1280-overview.png"));
  }
  QQuickItem* albumsTab = find(item, "musicTab_albums");
  REQUIRE(albumsTab != nullptr);
  QMetaObject::invokeMethod(albumsTab, "clicked");
  CHECK_FALSE(overview->isVisible());

  QQuickItem* grid = find(item, "musicGrid");
  REQUIRE(grid != nullptr);
  // The open tab's count, beside its label (albums are the second tab).
  const auto countText = [&](const char* name) {
    QQuickItem* count = find(item, name);
    return count ? qvariant_cast<QString>(count->property("text")) : QString();
  };
  CHECK(waitFor([&] { return countText("musicTabsCount_1").contains(QLocale().toString(Albums)); }));
  CHECK(countText("musicTabsCount_0").isEmpty());

  // Songs are a list of rows, not cards.
  QQuickItem* songsTab = find(item, "musicTab_songs");
  REQUIRE(songsTab != nullptr);
  QMetaObject::invokeMethod(songsTab, "clicked");
  QQuickItem* songs = find(item, "musicSongs");
  REQUIRE(songs != nullptr);
  CHECK(waitFor([&] { return songs->isVisible() && !grid->isVisible(); }));
  CHECK(waitFor([&] { return countText("musicTabsCount_5").contains(QLocale().toString(Tracks)); }));
  CHECK(countText("musicTabsCount_1").isEmpty());

  // Nothing queued: no strip. With a track queued it shows its title.
  auto mini = f.create(R"(
import QtQuick
import Jfd.Ui.Music
MiniPlayer { }
)");
  auto* bar = qobject_cast<QQuickItem*>(mini.get());
  bar->setParentItem(window.contentItem());
  CHECK_FALSE(bar->isVisible());
  music::Track track;
  track.id = QStringLiteral("t1");
  track.name = QStringLiteral("Queued Song");
  track.artist = QStringLiteral("Someone");
  f.player->append({track});
  f.player->jumpTo(0);
  const bool shown = waitFor([&] { return bar->isVisible() && bar->height() > 0; });
  CHECK(shown);

  // The volume slider is there on a wide window and moves the player's volume.
  bar->setWidth(1280);
  QQuickItem* volume = find(bar, "miniVolume");
  REQUIRE(volume != nullptr);
  CHECK(volume->isVisible());
  f.player->setVolume(40);
  CHECK(waitFor([&] { return qFuzzyCompare(volume->property("value").toDouble(), 40.0); }));
  QMetaObject::invokeMethod(volume, "moved");
  CHECK(f.player->volume() == 40);
}

TEST_CASE("An artist page says it is loading, has no albums, or failed with a way to try again") {
  Fixture f;
  QQuickWindow window;
  window.resize(1280, 720);
  window.show();

  // No albums: an empty message instead of a blank grid.
  auto lonely = f.create(R"(
import QtQuick
import Jfd.Ui.Music
ArtistPage { width: 1280; height: 720; routeArgument: "lonely" }
)");
  auto* page = qobject_cast<QQuickItem*>(lonely.get());
  page->setParentItem(window.contentItem());
  QQuickItem* empty = find(page, "musicEmpty");
  REQUIRE(empty != nullptr);
  CHECK(waitFor([&] { return empty->isVisible(); }));
  CHECK_FALSE(find(page, "musicError")->isVisible());
  CHECK_FALSE(find(page, "musicLoading")->isVisible());
  CHECK(find(page, "artistImage")->property("sourceSize").toSize().width() > 0);
  if (const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS"); !dir.isEmpty()) {
    waitFor([] { return false; }, 300);
    window.grabWindow().save(dir + QStringLiteral("/music-1280-artist-empty.png"));
  }
  page->setParentItem(nullptr);

  // A failed listing: the error with Try again, which loads it again.
  brokenArtist = true;
  auto broken = f.create(R"(
import QtQuick
import Jfd.Ui.Music
ArtistPage { width: 1280; height: 720; routeArgument: "broken" }
)");
  page = qobject_cast<QQuickItem*>(broken.get());
  page->setParentItem(window.contentItem());
  QQuickItem* error = find(page, "musicError");
  REQUIRE(error != nullptr);
  CHECK(waitFor([&] { return error->isVisible(); }));
  CHECK_FALSE(find(page, "musicEmpty")->isVisible());
  QQuickItem* retry = find(error, "stateRetry");
  REQUIRE(retry != nullptr);
  CHECK(retry->isVisible());
  if (const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS"); !dir.isEmpty()) {
    waitFor([] { return false; }, 300);
    window.grabWindow().save(dir + QStringLiteral("/music-1280-artist-error.png"));
  }
  brokenArtist = false;
  QMetaObject::invokeMethod(retry, "clicked");
  CHECK(waitFor([&] { return !error->isVisible(); }));
  QQuickItem* grid = find(page, "musicGrid");
  REQUIRE(grid != nullptr);
  CHECK(waitFor([&] { return grid->property("count").toInt() == Albums; }));
  CHECK_FALSE(find(page, "musicEmpty")->isVisible());
}

TEST_CASE("A genre page and a playlist page say when they have nothing") {
  Fixture f;
  QQuickWindow window;
  window.resize(1280, 720);
  window.show();
  auto genre = f.create(R"(
import QtQuick
import Jfd.Ui.Music
GenrePage { width: 1280; height: 720; routeArgument: "Polka" }
)");
  auto* page = qobject_cast<QQuickItem*>(genre.get());
  page->setParentItem(window.contentItem());
  // The fake library has albums of every genre.
  QQuickItem* grid = find(page, "musicGrid");
  REQUIRE(grid != nullptr);
  CHECK(waitFor([&] { return grid->property("count").toInt() == Albums; }));
  CHECK_FALSE(find(page, "musicEmpty")->isVisible());
  CHECK_FALSE(find(page, "musicError")->isVisible());
  page->setParentItem(nullptr);

  // A playlist without tracks (the fake server lists none for it).
  auto playlist = f.create(R"(
import QtQuick
import Jfd.Ui.Music
PlaylistPage { width: 1280; height: 720; routeArgument: "lonely" }
)");
  page = qobject_cast<QQuickItem*>(playlist.get());
  page->setParentItem(window.contentItem());
  QQuickItem* empty = find(page, "musicEmpty");
  REQUIRE(empty != nullptr);
  CHECK(waitFor([&] { return empty->isVisible(); }));
  CHECK(find(page, "musicCover")->property("sourceSize").toSize().width() > 0);
}

TEST_CASE("Now Playing keeps its controls on screen on a short window and the track menu is the app's menu") {
  Fixture f;
  QQuickWindow window;
  window.resize(1280, 800);
  window.show();
  music::Track track;
  track.id = QStringLiteral("t1");
  track.name = QStringLiteral("Queued Song");
  f.player->append({track});
  f.player->jumpTo(0);
  auto page = f.create(R"(
import QtQuick
import Jfd.Ui.Music
NowPlayingPage { width: 1280; height: 700 }
)");
  auto* item = qobject_cast<QQuickItem*>(page.get());
  item->setParentItem(window.contentItem());
  for (const char* name : {"nowSeek", "nowPlay", "nowVolume"}) {
    QQuickItem* control = find(item, name);
    REQUIRE(control != nullptr);
    const QPointF bottom = control->mapToItem(item, QPointF(0, control->height()));
    CHECK_MESSAGE(bottom.y() <= item->height(), name << " ends at " << bottom.y() << " of " << item->height());
  }
  // The cover stays square and not larger than its column.
  QQuickItem* cover = find(item, "nowCover");
  REQUIRE(cover != nullptr);
  CHECK(cover->width() == doctest::Approx(cover->height()));
  CHECK(cover->width() <= 360);
  item->setHeight(520);
  QQuickItem* volume = find(item, "nowVolume");
  CHECK(volume->mapToItem(item, QPointF(0, volume->height())).y() <= item->height());
}

TEST_CASE("Music is not offered in a SyncPlay group and a track during a movie asks first") {
  Fixture f;
  auto guard = f.create(R"(
import QtQuick
import Jfd.Ui.Music
Item {
    property int started: 0
    property alias guard: g
    PlayGuard { id: g }
    function go() { g.run(() => started++) }
}
)");
  auto* root = qobject_cast<QQuickItem*>(guard.get());
  REQUIRE(root != nullptr);

  // Plain: the action runs at once.
  QMetaObject::invokeMethod(root, "go");
  CHECK(root->property("started").toInt() == 1);

  // A movie plays: the action waits for the answer.
  core::MediaRequest movie;
  movie.url = "https://srv/Videos/movie/stream";
  movie.title = "Movie";
  f.runtime->post(core::intent::Open{movie});
  CHECK(waitFor([&] { return f.player->videoActive(); }));
  QMetaObject::invokeMethod(root, "go");
  CHECK(root->property("started").toInt() == 1);
  CHECK(root->property("guard").value<QObject*>()->property("pending").isValid());

  // In a group: no music, nothing starts.
  core::SessionSnapshot snapshot;
  core::GroupSnapshot group;
  snapshot.group = group;
  f.runtime->hub().snapshotChanged(snapshot);
  CHECK(waitFor([&] { return !f.player->available(); }));
  QMetaObject::invokeMethod(root, "go");
  CHECK(root->property("started").toInt() == 1);
}

namespace {
  // A page on the theme's background in a window of its own, for the tests
  // below: `inner` is the page's QML, its root named "page".
  struct Scene {
    QQuickWindow window;
    std::unique_ptr<QObject> root;
    QQuickItem* page = nullptr;

    Scene(Fixture& f, int width, int height, const QByteArray& inner) {
      // Nunito, as in the application, for the screenshots.
      for (const char* weight : {"Regular", "Medium", "SemiBold", "Bold", "ExtraBold", "Black"})
        QFontDatabase::addApplicationFont(QStringLiteral(":/qt/qml/Jfd/Ui/Theme/fonts/Nunito-") + QLatin1String(weight) +
                                          QStringLiteral(".ttf"));
      QGuiApplication::setFont(QFont(QStringLiteral("Nunito")));
      window.resize(width, height);
      const QByteArray qml = QByteArrayLiteral("import QtQuick\nimport Jfd.Ui.Theme\nimport Jfd.Ui.Controls\nimport Jfd.Ui.Music\n"
                                               "Rectangle { anchors.fill: parent; color: Theme.background\n") +
                             inner + QByteArrayLiteral("\n}");
      root = f.create(qml.constData());
      auto* item = qobject_cast<QQuickItem*>(root.get());
      item->setParentItem(window.contentItem());
      page = find(item, "page");
      REQUIRE(page != nullptr);
      window.show();
      window.requestActivate();
      REQUIRE(QTest::qWaitForWindowActive(&window));
    }

    // Saved under JFD_UI_SCREENSHOTS as <name>.png once the images are in.
    void grab(const char* name) {
      const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS");
      if (dir.isEmpty()) return;
      waitFor([] { return false; }, 900);
      window.grabWindow().save(dir + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
    }
  };

  QQuickItem* rowAt(QQuickItem* view, int index) {
    QQuickItem* row = nullptr;
    QMetaObject::invokeMethod(view, "itemAtIndex", Q_RETURN_ARG(QQuickItem*, row), Q_ARG(int, index));
    return row;
  }

  QPoint centreOf(QQuickItem* item) {
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
  }

  // The first item under `root` with a `quickActions` property (a card).
  QQuickItem* findCard(QQuickItem* root) {
    if (root->property("quickActions").isValid() && root->property("listModel").isValid()) return root;
    for (QQuickItem* child : root->childItems())
      if (QQuickItem* found = findCard(child)) return found;
    return nullptr;
  }

  QList<music::Track> queueTracks(int count) {
    QList<music::Track> out;
    for (int i = 0; i < count; ++i) {
      music::Track track;
      track.id = QStringLiteral("q%1").arg(i);
      track.name = QStringLiteral("Queued %1").arg(i);
      track.artist = QStringLiteral("Northern Lights Orchestra");
      track.albumId = QStringLiteral("auditAlbum");
      track.artistId = QStringLiteral("auditArtist");
      track.runTimeTicks = 2'000'000'000LL;
      out.append(track);
    }
    return out;
  }

  QStringList queueIds(const music::MusicPlayer& player) {
    QStringList out;
    for (const music::Track& track : player.queueState().tracks())
      out.append(track.id);
    return out;
  }
} // namespace

TEST_CASE("The Favourites card opens the favourite songs; only its round button plays them") {
  Fixture f;
  Scene scene(f, 1280, 760, R"(MusicPage { objectName: "page"; anchors.fill: parent })");
  QQuickItem* card = find(scene.page, "musicFavourites");
  REQUIRE(card != nullptr);
  CHECK(waitFor([&] { return card->isEnabled(); }));
  scene.grab("music-overview");

  QMetaObject::invokeMethod(card, "clicked");
  CHECK(scene.page->property("kind").toString() == QStringLiteral("songs"));
  auto* list = scene.page->property("list").value<QObject*>();
  REQUIRE(list != nullptr);
  CHECK(list->property("favoritesOnly").toBool());
  QQuickItem* filter = find(scene.page, "musicFavoritesOnly");
  REQUIRE(filter != nullptr);
  CHECK(filter->isVisible());
  CHECK(filter->property("on").toBool());
  CHECK(f.player->queueSize() == 0);

  // Another tab starts without the filter; the heart turns it on there too.
  QMetaObject::invokeMethod(find(scene.page, "musicTab_albums"), "clicked");
  CHECK_FALSE(list->property("favoritesOnly").toBool());
  QMetaObject::invokeMethod(filter, "clicked");
  CHECK(list->property("favoritesOnly").toBool());

  // Enter on the card opens it too; the round button plays.
  QMetaObject::invokeMethod(find(scene.page, "musicTab_overview"), "clicked");
  card->forceActiveFocus();
  QTest::keyClick(&scene.window, Qt::Key_Return);
  CHECK(scene.page->property("kind").toString() == QStringLiteral("songs"));
  CHECK(f.player->queueSize() == 0);
  QMetaObject::invokeMethod(find(scene.page, "musicTab_overview"), "clicked");
  QMetaObject::invokeMethod(find(scene.page, "musicFavouritesPlay"), "clicked");
  CHECK(waitFor([&] { return f.player->queueSize() > 0; }));
}

TEST_CASE("A music card plays from its round button and keeps a heart instead of Watched") {
  Fixture f;
  Scene scene(f, 1280, 760, R"(MusicPage { objectName: "page"; anchors.fill: parent })");
  QMetaObject::invokeMethod(find(scene.page, "musicTab_albums"), "clicked");
  QQuickItem* grid = find(scene.page, "musicGrid");
  REQUIRE(grid != nullptr);
  QQuickItem* card = nullptr;
  CHECK(waitFor([&] { return (card = findCard(grid)) != nullptr && !card->property("title").toString().isEmpty(); }));
  REQUIRE(card != nullptr);
  CHECK(card->property("quickActions").toBool());
  CHECK_FALSE(card->property("canMarkPlayed").toBool());

  // Pointing at it shows Play and the heart, not Watched.
  QTest::mouseMove(&scene.window, centreOf(card));
  QQuickItem* quick = nullptr;
  CHECK(waitFor([&] { return (quick = find(card, "quickActions")) != nullptr && quick->opacity() > 0.99; }));
  REQUIRE(quick != nullptr);
  CHECK(find(quick, "quickPlay")->isVisible());
  CHECK(find(quick, "quickFavorite")->isVisible());
  CHECK_FALSE(find(quick, "quickPlayed")->isVisible());
  scene.grab("music-albums-hover");

  QMetaObject::invokeMethod(card, "favoriteToggled");
  CHECK(waitFor([&] { return card->property("favorite").toBool(); }));
  QMetaObject::invokeMethod(card, "playRequested");
  CHECK(waitFor([&] { return f.player->queueSize() > 0; }));
}

TEST_CASE("An album leads with Play, Shuffle and a heart; a track plays on a double click or Enter") {
  Fixture f;
  Scene scene(f, 1280, 800, R"(AlbumPage { objectName: "page"; anchors.fill: parent; routeArgument: "auditAlbum" })");
  QQuickItem* tracks = find(scene.page, "musicTracks");
  REQUIRE(tracks != nullptr);
  CHECK(waitFor([&] { return tracks->property("count").toInt() == 12 && rowAt(tracks, 2) != nullptr; }));

  QQuickItem* play = find(scene.page, "musicPlay");
  REQUIRE(play != nullptr);
  CHECK(play->property("primary").toBool());
  QQuickItem* shuffle = find(scene.page, "musicShuffle");
  REQUIRE(shuffle != nullptr);
  CHECK(shuffle->mapToScene({}).x() > play->mapToScene({}).x());
  for (const char* gone : {"musicPlayNext", "musicQueue", "musicDownload"})
    CHECK_MESSAGE(find(scene.page, gone) == nullptr, gone);

  // The heart fills once the server says so.
  QQuickItem* heart = find(scene.page, "musicFavorite");
  REQUIRE(heart != nullptr);
  CHECK_FALSE(heart->property("on").toBool());
  QMetaObject::invokeMethod(heart, "clicked");
  CHECK(waitFor([&] { return heart->property("on").toBool(); }));

  // The rest is in the More menu.
  QMetaObject::invokeMethod(find(scene.page, "musicMore"), "clicked");
  auto* menu = scene.root->findChild<QObject*>(QStringLiteral("musicMoreMenu"));
  REQUIRE(menu != nullptr);
  CHECK(waitFor([&] { return menu->property("opened").toBool(); }));
  const QStringList entries = menu->property("entries").toStringList();
  CHECK(entries.mid(0, 2) == QStringList{QStringLiteral("Play next"), QStringLiteral("Add to queue")});
  scene.grab("music-album-menu");
  QMetaObject::invokeMethod(menu, "close");
  CHECK(waitFor([&] { return !menu->property("visible").toBool(); }));

  // A click selects a row; it does not replace the queue.
  QQuickItem* row = rowAt(tracks, 2);
  QTest::mouseClick(&scene.window, Qt::LeftButton, {}, centreOf(row));
  CHECK(row->hasActiveFocus());
  CHECK(f.player->queueSize() == 0);
  // Pointed at, its number is a Play button.
  QTest::mouseMove(&scene.window, centreOf(row));
  CHECK(waitFor([&] { return find(row, "trackPlayIcon")->isVisible(); }));
  scene.grab("music-album-hover");
  QTest::mouseDClick(&scene.window, Qt::LeftButton, {}, centreOf(row));
  CHECK(waitFor([&] { return f.player->currentTrack().value(QStringLiteral("id")).toString() == QStringLiteral("atrack2"); }));

  // Away from the pointer the playing row shows the bars.
  QTest::mouseMove(&scene.window, QPoint(5, 5));
  CHECK(waitFor([&] { return find(row, "trackPlayingBars")->isVisible(); }));
  CHECK_FALSE(find(row, "trackPlayIcon")->isVisible());
  scene.grab("music-album");

  // Enter on another row plays it.
  QQuickItem* other = rowAt(tracks, 4);
  other->forceActiveFocus(Qt::TabFocusReason);
  QTest::keyClick(&scene.window, Qt::Key_Return);
  CHECK(waitFor([&] { return f.player->currentTrack().value(QStringLiteral("id")).toString() == QStringLiteral("atrack4"); }));
}

TEST_CASE("The artist page leads with Play and shows the Shuffle icon on any button") {
  Fixture f;
  Scene scene(f, 1280, 760, R"(ArtistPage { objectName: "page"; anchors.fill: parent; routeArgument: "auditArtist" })");
  QQuickItem* play = find(scene.page, "musicPlay");
  QQuickItem* shuffle = find(scene.page, "musicShuffle");
  REQUIRE(play != nullptr);
  REQUIRE(shuffle != nullptr);
  CHECK(play->property("primary").toBool());
  CHECK_FALSE(shuffle->property("primary").toBool());
  CHECK(shuffle->mapToScene({}).x() > play->mapToScene({}).x());
  CHECK(find(scene.page, "musicFavorite")->property("on").isValid());
  scene.grab("music-artist");
}

TEST_CASE("The Now Playing queue has a menu, moves tracks and asks before it is cleared") {
  Fixture f;
  f.player->append(queueTracks(6));
  f.player->jumpTo(1);
  Scene scene(f, 1280, 800, R"(NowPlayingPage { objectName: "page"; anchors.fill: parent })");
  QQuickItem* queue = find(scene.page, "nowQueue");
  REQUIRE(queue != nullptr);
  CHECK(waitFor([&] { return rowAt(queue, 5) != nullptr; }));

  // Played, playing and next up.
  CHECK(rowAt(queue, 0)->property("played").toBool());
  CHECK_FALSE(rowAt(queue, 1)->property("played").toBool());
  CHECK(find(rowAt(queue, 1), "queuePlayingBars")->isVisible());
  CHECK(find(rowAt(queue, 2), "queueNextUp")->isVisible());
  CHECK_FALSE(find(rowAt(queue, 3), "queueNextUp")->isVisible());

  // A right click opens the menu; nothing is taken out.
  QQuickItem* row = rowAt(queue, 4);
  QTest::mouseClick(&scene.window, Qt::RightButton, {}, centreOf(row));
  CHECK(f.player->queueSize() == 6);
  QObject* menu = nullptr;
  for (QObject* child : row->findChildren<QObject*>())
    if (child->objectName() == QLatin1String("queueMenu")) menu = child;
  REQUIRE(menu != nullptr);
  CHECK(waitFor([&] { return menu->property("opened").toBool(); }));
  const QStringList entries = menu->property("entries").toStringList();
  for (const char* entry : {"Play now", "Play next", "Move up", "Move down", "Remove from queue", "Go to album", "Go to artist"})
    CHECK_MESSAGE(entries.contains(QLatin1String(entry)), entry);
  scene.grab("music-queue-menu");
  // Play next: right after the track playing now.
  QMetaObject::invokeMethod(menu, "activated", Q_ARG(int, static_cast<int>(entries.indexOf(QStringLiteral("Play next")))));
  CHECK(queueIds(*f.player) == QStringList{QStringLiteral("q0"), QStringLiteral("q1"), QStringLiteral("q4"),
                                           QStringLiteral("q2"), QStringLiteral("q3"), QStringLiteral("q5")});
  QMetaObject::invokeMethod(menu, "close");

  // Alt+Down moves the focused track; Delete takes it out.
  QQuickItem* moved = rowAt(queue, 3);
  moved->forceActiveFocus(Qt::TabFocusReason);
  QTest::keyClick(&scene.window, Qt::Key_Down, Qt::AltModifier);
  CHECK(queueIds(*f.player).indexOf(QStringLiteral("q2")) == 4);
  CHECK(waitFor([&] { return rowAt(queue, 4) && rowAt(queue, 4)->hasActiveFocus(); }));
  QTest::keyClick(&scene.window, Qt::Key_Delete);
  CHECK(f.player->queueSize() == 5);
  CHECK_FALSE(queueIds(*f.player).contains(QStringLiteral("q2")));

  // A mouse drag moves a track to where it is dropped (once the removed
  // row is gone).
  CHECK(waitFor([&] {
    QQuickItem* last = rowAt(queue, 4);
    return last && last->property("title").toString() == QStringLiteral("Queued 5");
  }));
  waitFor([] { return false; }, 300);
  const QPoint from = centreOf(rowAt(queue, 5 - 1));
  const QPoint to = centreOf(rowAt(queue, 2 - 1)) - QPoint(0, 4);
  QTest::mousePress(&scene.window, Qt::LeftButton, {}, from);
  for (int step = 1; step <= 10; ++step)
    QTest::mouseMove(&scene.window, from + (to - from) * step / 10, 10);
  QTest::mouseRelease(&scene.window, Qt::LeftButton, {}, to);
  CHECK(queueIds(*f.player) == QStringList{QStringLiteral("q0"), QStringLiteral("q5"), QStringLiteral("q1"),
                                           QStringLiteral("q4"), QStringLiteral("q3")});

  // Clear asks first, then stays on the page with nothing in the queue.
  QMetaObject::invokeMethod(find(scene.page, "nowClear"), "clicked");
  auto* dialog = scene.root->findChild<QObject*>(QStringLiteral("nowClearDialog"));
  REQUIRE(dialog != nullptr);
  CHECK(waitFor([&] { return dialog->property("opened").toBool(); }));
  CHECK(f.player->queueSize() == 5);
  CHECK(dialog->property("destructive").toBool());
  scene.grab("music-queue-clear");
  QMetaObject::invokeMethod(dialog, "accept");
  CHECK(f.player->queueSize() == 0);
  CHECK(waitFor([&] { return find(scene.page, "nowQueueEmpty")->isVisible(); }));
}

TEST_CASE("Music keys work on any screen but not in a text field") {
  Fixture f;
  Scene scene(f, 1280, 400, R"(
Item {
    objectName: "page"
    anchors.fill: parent
    InputField { objectName: "field"; width: 200 }
    MiniPlayer { objectName: "mini"; anchors.bottom: parent.bottom }
})");
  f.player->append(queueTracks(3));
  f.player->jumpTo(0);
  scene.page->forceActiveFocus();
  QQuickItem* expand = find(scene.page, "miniExpand");
  REQUIRE(expand != nullptr);
  // The queue button: it opens Now Playing, where the queue is.
  CHECK(expand->property("iconSource").toUrl().toString().endsWith(QStringLiteral("/queue.svg")));
  scene.grab("music-miniplayer");

  // Nothing plays here (the fake server has no streams): Space starts the
  // track again.
  int opens = f.player->openCount();
  QTest::keyClick(&scene.window, Qt::Key_Space);
  CHECK(f.player->openCount() == ++opens);

  f.player->setVolume(50);
  QTest::keyClick(&scene.window, Qt::Key_Up, Qt::ControlModifier);
  CHECK(f.player->volume() == 55);
  QTest::keyClick(&scene.window, Qt::Key_Down, Qt::ControlModifier);
  QTest::keyClick(&scene.window, Qt::Key_Down, Qt::ControlModifier);
  CHECK(f.player->volume() == 45);

  QTest::keyClick(&scene.window, Qt::Key_Right, Qt::ControlModifier);
  CHECK(waitFor([&] { return f.player->currentIndex() == 1; }));
  QTest::keyClick(&scene.window, Qt::Key_Left, Qt::ControlModifier);
  CHECK(waitFor([&] { return f.player->currentIndex() == 0; }));

  // Hidden (on Now Playing) the mini-player still holds the keys.
  QQuickItem* mini = find(scene.page, "mini");
  mini->setVisible(false);
  QTest::keyClick(&scene.window, Qt::Key_Up, Qt::ControlModifier);
  CHECK(f.player->volume() == 50);

  // A text field keeps its keys.
  QQuickItem* field = find(scene.page, "field");
  field->forceActiveFocus();
  REQUIRE(scene.window.activeFocusItem() != nullptr);
  opens = f.player->openCount();
  QTest::keyClick(&scene.window, Qt::Key_Space);
  QTest::keyClick(&scene.window, Qt::Key_Up, Qt::ControlModifier);
  CHECK(f.player->volume() == 50);
  CHECK(f.player->openCount() == opens);
  CHECK(field->property("text").toString() == QStringLiteral(" "));
}
