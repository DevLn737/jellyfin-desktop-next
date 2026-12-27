#include "../support/DoctestQt.h"

#include <cmath>

#include <jfd/settings/CommonSections.h>
#include <jfd/settings/Settings.h>
#include <jfd/settings/SettingsRegistry.h>
#include <jfd/ui/CommandRegistry.h>
#include <jfd/ui/FocusFollowsMouse.h>
#include <jfd/ui/Navigator.h>
#include <jfd/ui/ThemePalette.h>
#include <jfd/ui/WindowMode.h>

#include <QColor>
#include <QDesktopServices>
#include <QTest>
#include <QElapsedTimer>
#include <QFile>
#include <QQmlComponent>
#include <QJSValue>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtQml/qqmlextensionplugin.h>

#include <memory>

Q_IMPORT_QML_PLUGIN(Jfd_Ui_ThemePlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ControlsPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ShellPlugin)

// The shell's connection points for the other packages: the mini-player
// strip, card shapes and the palette.

using namespace jfd;

namespace {

  QQuickItem* find(QQuickItem* root, const char* name) {
    if (root->objectName() == QLatin1String(name)) return root;
    for (QQuickItem* child : root->childItems())
      if (QQuickItem* found = find(child, name)) return found;
    return nullptr;
  }

  std::unique_ptr<QObject> create(QQmlEngine& engine, const QByteArray& source) {
    QQmlComponent component(&engine);
    component.setData(source, QUrl(QStringLiteral("qrc:/test.qml")));
    std::unique_ptr<QObject> object(component.create());
    REQUIRE_MESSAGE(object != nullptr, component.errorString().toStdString());
    return object;
  }

} // namespace

TEST_CASE("The mini player strip shows under the pages wherever the shell shows its navigation bar") {
  QQmlEngine engine;
  auto* navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
  REQUIRE(navigator != nullptr);
  navigator->setPlaceholderPage(QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml")));
  navigator->reset(QStringLiteral("home"));

  QQuickWindow window;
  window.resize(1000, 700);
  auto object = create(engine, "import QtQuick\nimport Jfd.Ui.Shell\nAppShell { width: 1000; height: 700 }");
  auto* shell = qobject_cast<QQuickItem*>(object.get());
  shell->setParentItem(window.contentItem());
  shell->setSize(QSizeF(1000, 700));
  window.show();

  QQuickItem* slot = find(shell, "miniPlayerSlot");
  QQuickItem* pages = find(shell, "pageStack");
  REQUIRE(slot != nullptr);
  REQUIRE(pages != nullptr);
  QQuickItem* nav = find(shell, "navRail");
  REQUIRE(nav != nullptr);
  const double navWidth = nav->width();
  CHECK(navWidth > 0);
  CHECK(nav->height() == doctest::Approx(700.0));
  // Nothing in it: no strip, the pages use the whole height beside the rail.
  CHECK_FALSE(slot->isVisible());
  CHECK(pages->x() == doctest::Approx(navWidth));
  CHECK(pages->y() == doctest::Approx(0.0));
  CHECK(pages->height() == doctest::Approx(700.0));

  auto bar = create(engine, "import QtQuick\nRectangle { width: 400; height: 64 }");
  auto* barItem = qobject_cast<QQuickItem*>(bar.get());
  barItem->setParentItem(slot);
  CHECK(slot->isVisible());
  CHECK(slot->height() == doctest::Approx(64.0));
  CHECK(pages->height() == doctest::Approx(636.0));
  CHECK(slot->y() + slot->height() == doctest::Approx(700.0));
  // The strip starts right of the rail, which keeps its account at the bottom.
  CHECK(slot->x() == doctest::Approx(navWidth));

  // The player and the sign-in page have no shell chrome: no strip, no rail.
  navigator->navigate(QStringLiteral("player"));
  CHECK_FALSE(slot->isVisible());
  CHECK(pages->x() == doctest::Approx(0.0));
  CHECK(pages->width() == doctest::Approx(1000.0));
  CHECK(pages->height() == doctest::Approx(700.0));
  navigator->reset(QStringLiteral("home"));
  CHECK(slot->isVisible());

  // The rail lists the primary routes (Search on its own, the libraries
  // separately); Settings is in the account menu.
  ui::RouteSpec rooms;
  rooms.name = QStringLiteral("extra");
  rooms.hasSidebarEntry = true;
  rooms.sidebar = {QStringLiteral("group"), QStringLiteral("Extra"), nullptr, 400};
  navigator->registerRoute(rooms);
  QCoreApplication::processEvents();
  CHECK(find(shell, "nav_extra") != nullptr);
  navigator->setRouteAvailable(QStringLiteral("extra"), false);
  // The Repeater removes its delegate once the model change is processed.
  QCoreApplication::processEvents();
  CHECK(find(shell, "nav_extra") == nullptr);
  CHECK(find(shell, "nav_home") != nullptr);
  CHECK(find(shell, "nav_search") != nullptr);
  CHECK(find(shell, "nav_library") == nullptr);
  CHECK(find(shell, "nav_settings") == nullptr);
  bool settingsInMenu = false;
  for (const QVariant& entry : nav->property("accountEntries").toList())
    settingsInMenu |= entry.toMap().value(QStringLiteral("route")).toString() == QStringLiteral("settings");
  CHECK(settingsInMenu);
}

TEST_CASE("A trimmed page stack keeps one live page and loads the others on Back") {
  QQmlEngine engine;
  auto* navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
  REQUIRE(navigator != nullptr);
  navigator->setPlaceholderPage(QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml")));
  navigator->reset(QStringLiteral("home"));

  QQuickWindow window;
  window.resize(1000, 700);
  auto object = create(engine, "import QtQuick\nimport Jfd.Ui.Shell\nAppShell { width: 1000; height: 700 }");
  auto* shell = qobject_cast<QQuickItem*>(object.get());
  shell->setParentItem(window.contentItem());
  window.show();
  QQuickItem* stack = find(shell, "pageStack");
  REQUIRE(stack != nullptr);
  const auto loaded = [stack](int index) {
    QQuickItem* item = nullptr;
    // get(index) does not load (StackView.DontLoad): null for a page not
    // created yet.
    QMetaObject::invokeMethod(stack, "get", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, index));
    return item != nullptr;
  };
  const auto current = [stack] {
    auto* item = stack->property("currentItem").value<QQuickItem*>();
    return item == nullptr ? QString() : item->property("route").toString();
  };

  for (int i = 1; i <= ui::Navigator::MaxDepth; ++i) navigator->navigate(QStringLiteral("item/%1").arg(i));
  CHECK(stack->property("depth").toInt() == ui::Navigator::TrimmedDepth);
  CHECK(current() == QStringLiteral("item/%1").arg(ui::Navigator::MaxDepth));
  // Only the page on top was made.
  int live = 0;
  for (int i = 0; i < ui::Navigator::TrimmedDepth; ++i) live += loaded(i) ? 1 : 0;
  CHECK(live == 1);

  // Back creates the page under it from its route.
  CHECK(navigator->back());
  CHECK(QTest::qWaitFor([&] { return current() == QStringLiteral("item/%1").arg(ui::Navigator::MaxDepth - 1); }));
  CHECK(stack->property("depth").toInt() == ui::Navigator::TrimmedDepth - 1);
  while (navigator->back()) {}
  CHECK(QTest::qWaitFor([&] { return current() == QStringLiteral("home"); }));
  CHECK(stack->property("depth").toInt() == 1);
}

TEST_CASE("Card shapes: poster, thumb, square and circle") {
  QQmlEngine engine;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
Item {
  property var poster: Theme.cardAspectFor("poster")
  property var thumb: Theme.cardAspectFor("thumb")
  property var square: Theme.cardAspectFor("square")
  property var circle: Theme.cardAspectFor("circle")
  property var circleWidth: Theme.cardWidthFor("circle")
  PosterCard { objectName: "card"; shape: "circle"; title: "Artist" }
}
)");
  CHECK(object->property("poster").toDouble() == doctest::Approx(2.0 / 3.0));
  CHECK(object->property("thumb").toDouble() == doctest::Approx(16.0 / 9.0));
  CHECK(object->property("square").toDouble() == doctest::Approx(1.0));
  CHECK(object->property("circle").toDouble() == doctest::Approx(1.0));
  QQuickItem* card = find(qobject_cast<QQuickItem*>(object.get()), "card");
  REQUIRE(card != nullptr);
  CHECK(card->property("imageAspect").toDouble() == doctest::Approx(1.0));
  CHECK(card->property("cardWidth").toInt() == object->property("circleWidth").toInt());
}

TEST_CASE("The theme's colours come from a palette; the overlay's do not change") {
  QQmlEngine engine;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Theme
QtObject {
  property color text: Theme.text
  property color overlayText: Overlay.text
  property color accent: Theme.accent
  function useLight() {
    Theme.colors = Object.assign({}, Palettes.dark, { text: "#111111", accent: "#cc3300" })
  }
}
)");
  // The app's default look, "Depth", also where no app sets one (tests).
  CHECK(object->property("text").value<QColor>() == QColor(QStringLiteral("#e8ecf2")));
  CHECK(object->property("accent").value<QColor>() == QColor(QStringLiteral("#5fb3c6")));
  QMetaObject::invokeMethod(object.get(), "useLight");
  CHECK(object->property("text").value<QColor>() == QColor(QStringLiteral("#111111")));
  CHECK(object->property("accent").value<QColor>() == QColor(QStringLiteral("#cc3300")));
  // The player's colours stay as they were.
  CHECK(object->property("overlayText").value<QColor>() == QColor(QStringLiteral("#f2f2f2")));
}

TEST_CASE("Accent text stays readable with any accent") {
  QQmlEngine engine;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Theme
QtObject {
  property color link: Theme.link
  property color background: Theme.background
  function useAccent(accent, light) {
    Theme.colors = Object.assign({}, light ? Palettes.light : Palettes.depth, { accent: accent })
  }
}
)");
  const auto luminance = [](const QColor& c) {
    const auto lin = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
  };
  const auto contrast = [&](const QColor& a, const QColor& b) {
    const double la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
  };
  const QList<std::pair<const char*, bool>> cases = {
      {"#1a237e", false}, {"#0d0d40", false}, {"#ffeb3b", true}, {"#5fb3c6", false}, {"#00a4dc", true}};
  for (const auto& [accent, light] : cases) {
    QMetaObject::invokeMethod(object.get(), "useAccent", Q_ARG(QVariant, QString::fromLatin1(accent)), Q_ARG(QVariant, light));
    const QColor link = object->property("link").value<QColor>();
    const QColor background = object->property("background").value<QColor>();
    CHECK_MESSAGE(contrast(link, background) >= 4.4, accent);
  }
  // A readable accent is left as it is.
  QMetaObject::invokeMethod(object.get(), "useAccent", Q_ARG(QVariant, QStringLiteral("#5fb3c6")), Q_ARG(QVariant, false));
  CHECK(object->property("link").value<QColor>() == QColor(QStringLiteral("#5fb3c6")));
}

TEST_CASE("The palettes in QML are the ones C++ makes") {
  QQmlEngine engine;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Theme
QtObject {
  property var dark: Palettes.dark
  property var light: Palettes.light
  property var depth: Palettes.depth
}
)");
  const auto same = [](const QVariantMap& made, const QVariant& fromQml) {
    QVariant value = fromQml;
    if (value.metaType() == QMetaType::fromType<QJSValue>()) value = value.value<QJSValue>().toVariant();
    const QVariantMap qml = value.toMap();
    CHECK(qml.size() == made.size());
    for (auto it = made.cbegin(); it != made.cend(); ++it) {
      CHECK_MESSAGE(QColor(qml.value(it.key()).toString()) == QColor(it.value().toString()), it.key().toStdString());
    }
  };
  same(ui::darkPalette(), object->property("dark"));
  same(ui::lightPalette(), object->property("light"));
  same(ui::depthPalette(), object->property("depth"));
}

TEST_CASE("Controls in a colour scope keep that palette when the theme changes") {
  QQmlEngine engine;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
Item {
  property color outside: outsideHeading.color
  property color inside: insideHeading.color
  function useLight() { Theme.colors = Palettes.light }
  Heading { id: outsideHeading; text: "Page" }
  Item {
    readonly property var colorScope: Overlay.colors
    Item { Heading { id: insideHeading; text: "On the video" } }
  }
}
)");
  CHECK(object->property("outside").value<QColor>() == QColor(QStringLiteral("#e8ecf2")));
  CHECK(object->property("inside").value<QColor>() == QColor(QStringLiteral("#f2f2f2")));
  QMetaObject::invokeMethod(object.get(), "useLight");
  CHECK(object->property("outside").value<QColor>() == QColor(QStringLiteral("#16181c")));
  CHECK(object->property("inside").value<QColor>() == QColor(QStringLiteral("#f2f2f2")));
}

TEST_CASE("The player's overlay stays dark in the Depth look, and glass is solid with simplified effects") {
  QQmlEngine engine;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
Item {
  property color insideText: insideHeading.color
  property color insideButton: insideButton.primaryFill
  property color pageButton: pageButton.primaryFill
  property color panel: Theme.panelFill
  property color popup: Theme.popupFill
  property color pageText: outsideHeading.color
  function useDepth() { Theme.colors = Palettes.depth }
  function simplify(on) { Theme.reducedEffects = on }
  Heading { id: outsideHeading; text: "Page" }
  ActionButton { id: pageButton; primary: true; text: "Play" }
  Item {
    readonly property var colorScope: Overlay.colors
    Heading { id: insideHeading; text: "On the video" }
    ActionButton { id: insideButton; primary: true; text: "Resume" }
  }
}
)");
  const auto call = [&](const char* name) { QMetaObject::invokeMethod(object.get(), name); };
  call("useDepth");
  const auto color = [&](const char* name) { return object->property(name).value<QColor>(); };
  // The page is in the new look, the video's controls are not.
  CHECK(color("pageText") == QColor(QStringLiteral("#e8ecf2")));
  CHECK(color("insideText") == QColor(QStringLiteral("#f2f2f2")));
  CHECK(color("pageButton") == QColor(QStringLiteral("#e8ecf2")));
  CHECK(color("insideButton") == QColor(QStringLiteral("#00a4dc")));
  // Glass is translucent with effects on, nearly solid with them simplified.
  CHECK(color("panel").alpha() < 200);
  QMetaObject::invokeMethod(object.get(), "simplify", Q_ARG(QVariant, true));
  CHECK(color("panel").alpha() >= 240);
  CHECK(color("popup").alpha() >= 240);
  QMetaObject::invokeMethod(object.get(), "simplify", Q_ARG(QVariant, false));
}

TEST_CASE("A popup menu opens with its entries, next to its button and inside the window") {
  QQmlEngine engine;
  QQuickWindow window;
  window.resize(640, 420);
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Controls
Item {
  width: 640; height: 420
  property alias menu: menu
  Rectangle { id: button; x: 600; y: 390; width: 30; height: 24 }
  PopupMenu { id: menu; objectName: "menu"; anchorItem: button; entries: ["One", "Two", "Three"] }
}
)");
  auto* root = qobject_cast<QQuickItem*>(object.get());
  root->setParentItem(window.contentItem());
  root->setPosition(QPointF(0, 0));
  window.show();
  auto* menu = root->findChild<QObject*>(QStringLiteral("menu"));
  REQUIRE(menu != nullptr);
  QMetaObject::invokeMethod(menu, "open");
  QElapsedTimer settle;
  settle.start();
  while (settle.elapsed() < 300) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  auto* content = menu->property("contentItem").value<QQuickItem*>();
  REQUIRE(content != nullptr);
  int entries = 0;
  for (QQuickItem* child : content->childItems()) {
    if (child->objectName() == QLatin1String("popupEntry")) ++entries;
  }
  CHECK(entries == 3);
  // The menu has the height of its entries (a templated popup has none of
  // its own) and sits inside the overlay it opens in, 8 px from its edges.
  auto* overlay = qobject_cast<QQuickItem*>(menu->property("parent").value<QObject*>());
  REQUIRE(overlay != nullptr);
  const double x = menu->property("x").toDouble(), y = menu->property("y").toDouble();
  const double w = menu->property("width").toDouble(), h = menu->property("height").toDouble();
  CHECK(h >= 3 * 38);
  CHECK(x >= 8);
  CHECK(y >= 8);
  CHECK(x + w <= overlay->width() - 8 + 0.5);
  CHECK(y + h <= overlay->height() - 8 + 0.5);
}

TEST_CASE("The account menu signs out after a confirmation") {
  QQmlEngine engine;
  QQuickWindow window;
  window.resize(1000, 700);
  auto object = create(engine, "import QtQuick\nimport Jfd.Ui.Shell\nNavRail { width: 92; height: 700; accountName: \"Server\" }");
  auto* bar = qobject_cast<QQuickItem*>(object.get());
  REQUIRE(bar != nullptr);
  bar->setParentItem(window.contentItem());
  window.show();
  QSignalSpy signOut(bar, SIGNAL(signOutRequested()));

  auto* menu = bar->findChild<QObject*>(QStringLiteral("accountMenu"));
  auto* confirm = bar->findChild<QObject*>(QStringLiteral("signOutConfirm"));
  REQUIRE(menu != nullptr);
  REQUIRE(confirm != nullptr);
  // Settings first, then TV mode, then Sign out at the end.
  const QStringList entries = menu->property("entries").toStringList();
  REQUIRE(entries.size() >= 3);
  CHECK(entries.first() == QStringLiteral("Settings"));
  CHECK(entries.contains(QStringLiteral("Customize home")));
  const int signOutIndex = int(entries.size()) - 1;
  const auto settle = [] {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 300) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  };

  // Sign out asks first; Cancel changes nothing.
  QMetaObject::invokeMethod(menu, "activated", Q_ARG(int, signOutIndex));
  settle();
  CHECK(confirm->property("visible").toBool());
  CHECK(signOut.isEmpty());
  QMetaObject::invokeMethod(confirm, "reject");
  settle();
  CHECK(signOut.isEmpty());

  QMetaObject::invokeMethod(menu, "activated", Q_ARG(int, signOutIndex));
  settle();
  QMetaObject::invokeMethod(confirm, "accept");
  settle();
  CHECK(signOut.count() == 1);
}

TEST_CASE("Downloads running: an entry with a ring in the rail, gone when none run") {
  QQmlEngine engine;
  auto* navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
  REQUIRE(navigator != nullptr);
  ui::RouteSpec downloads;
  downloads.name = QStringLiteral("downloads");
  downloads.hasSidebarEntry = true;
  downloads.sidebar = {QStringLiteral("download"), QStringLiteral("Downloads"), nullptr, 930,
                       ui::RouteSpec::Placement::AccountMenu};
  navigator->registerRoute(downloads);
  QQuickWindow window;
  window.resize(1000, 700);
  auto object = create(engine, "import QtQuick\nimport Jfd.Ui.Shell\nNavRail { width: 92; height: 700; accountName: \"Server\" }");
  auto* bar = qobject_cast<QQuickItem*>(object.get());
  REQUIRE(bar != nullptr);
  bar->setParentItem(window.contentItem());
  window.show();
  auto* button = bar->findChild<QQuickItem*>(QStringLiteral("nav_downloads"));
  REQUIRE(button != nullptr);
  CHECK_FALSE(button->isVisible());
  bar->setProperty("downloadProgress", 0.4);
  CHECK(button->isVisible());
  CHECK(button->activeFocusOnTab());
  bar->setProperty("downloadProgress", -1);
  CHECK_FALSE(button->isVisible());
}

namespace {
  // Resident memory in bytes (Linux; elsewhere 0, and the growth check is skipped).
  qint64 residentBytes() {
    QFile statm(QStringLiteral("/proc/self/statm"));
    if (!statm.open(QIODevice::ReadOnly)) return 0;
    const QList<QByteArray> fields = statm.readAll().split(' ');
    return fields.size() > 1 ? fields.at(1).toLongLong() * 4096 : 0;
  }
} // namespace

TEST_CASE("Switching the theme with a thousand cards on screen is quick and does not grow memory") {
  QQmlEngine engine;
  QQuickWindow window;
  window.resize(1280, 720);
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
Item {
  width: 1280; height: 720
  function useLight() { Theme.colors = Palettes.light }
  function useDark() { Theme.colors = Palettes.dark }
  CardGrid {
    anchors.fill: parent
    model: 1000
    delegate: PosterCard { title: "Title " + index; subtitle: "2024" }
  }
}
)");
  auto* root = qobject_cast<QQuickItem*>(object.get());
  root->setParentItem(window.contentItem());
  window.show();
  QCoreApplication::processEvents();
  window.grabWindow();

  // The first switches allocate caches that stay; the 20 that count follow.
  for (int i = 0; i < 4; ++i) {
    QMetaObject::invokeMethod(object.get(), i % 2 == 0 ? "useLight" : "useDark");
    QCoreApplication::processEvents();
    window.grabWindow();
  }
  const qint64 before = residentBytes();
  qint64 slowest = 0;
  for (int i = 0; i < 20; ++i) {
    QElapsedTimer timer;
    timer.start();
    QMetaObject::invokeMethod(object.get(), i % 2 == 0 ? "useLight" : "useDark");
    QCoreApplication::processEvents();
    window.grabWindow();
    slowest = std::max(slowest, timer.elapsed());
  }
  const qint64 growth = residentBytes() - before;
  MESSAGE("slowest switch ", slowest, " ms, memory growth ", growth / 1024, " KiB");
  CHECK(slowest <= 100);
  // AddressSanitizer keeps freed memory in quarantine, so resident memory
  // grows by design there; the growth limit is checked in the normal builds.
#if defined(__SANITIZE_ADDRESS__)
  constexpr bool residentMeaningful = false;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
  constexpr bool residentMeaningful = false;
#else
  constexpr bool residentMeaningful = true;
#endif
#else
  constexpr bool residentMeaningful = true;
#endif
  if (residentMeaningful && before > 0) CHECK(growth <= 5 * 1024 * 1024);
}

TEST_CASE("Layout at window sizes from 640x420 to 4K, in logical pixels") {
  QQmlEngine engine;
  auto* navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
  navigator->setPlaceholderPage(QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml")));
  navigator->reset(QStringLiteral("home"));
  auto* theme = engine.singletonInstance<QObject*>("Jfd.Ui.Theme", "Theme");
  REQUIRE(theme != nullptr);

  QQuickWindow window;
  auto object = create(engine, "import QtQuick\nimport Jfd.Ui.Shell\nAppShell { width: 1000; height: 700 }");
  auto* shell = qobject_cast<QQuickItem*>(object.get());
  shell->setParentItem(window.contentItem());
  window.show();

  struct Size {
    int width;
    int height;
    const char* sizeClass;
  };
  // 1366x768 at 150 % is 911x512; 1920x1080 at 200 % is 960x540; 3840x2160
  // at 100/150/200 % is 3840x2160, 2560x1440 and 1920x1080.
  const Size sizes[] = {{640, 420, "compact"},    {899, 600, "compact"},   {900, 600, "normal"},
                        {911, 512, "normal"},    {960, 540, "normal"},   {1024, 768, "normal"},
                        {1280, 720, "normal"},   {1600, 900, "normal"},  {1920, 1080, "spacious"},
                        {2560, 1440, "spacious"}, {3840, 2160, "spacious"}};
  QQuickItem* stack = find(shell, "pageStack");
  QQuickItem* nav = find(shell, "navRail");
  REQUIRE(stack != nullptr);
  REQUIRE(nav != nullptr);
  for (const Size& size : sizes) {
    CAPTURE(size.width);
    window.resize(size.width, size.height);
    shell->setSize(QSizeF(size.width, size.height));
    QCoreApplication::processEvents();
    CHECK(theme->property("sizeClass").toString() == QLatin1String(size.sizeClass));
    // The rail on the left; the pages get the rest of the width, all the height.
    CHECK(stack->x() == doctest::Approx(nav->width()));
    CHECK(stack->width() == doctest::Approx(size.width - nav->width()));
    CHECK(stack->height() == doctest::Approx(size.height));
    // Cards are 110 to 220 px wide, and at least one fits beside the margins.
    const int poster = theme->property("posterWidth").toInt();
    CHECK(poster >= 110);
    CHECK(poster <= 220);
    const int margin = theme->property("pageMargin").toInt();
    CHECK(stack->width() - 2 * margin >= poster);
    const int thumb = theme->property("thumbWidth").toInt();
    CHECK(stack->width() - 2 * margin >= thumb);
  }
}

TEST_CASE("The rail lists the libraries, scrolls when low, and keys go in and out of it") {
  QQmlEngine engine;
  auto* navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
  navigator->setPlaceholderPage(QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml")));
  navigator->reset(QStringLiteral("home"));
  QQuickWindow window;
  window.resize(640, 420);
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Shell
AppShell {
  width: 640; height: 420; accountName: "Anna"
  libraries: ListModel {
    ListElement { itemId: "a"; name: "Anime"; collectionType: "tvshows" }
    ListElement { itemId: "m"; name: "Movies"; collectionType: "movies" }
    ListElement { itemId: "p"; name: "Playlists"; collectionType: "playlists" }
    ListElement { itemId: "c"; name: "Collections"; collectionType: "boxsets" }
    ListElement { itemId: "s"; name: "A very long library name here"; collectionType: "tvshows" }
    ListElement { itemId: "y"; name: "YouTube"; collectionType: "" }
  }
})");
  auto* shell = qobject_cast<QQuickItem*>(object.get());
  shell->setParentItem(window.contentItem());
  window.show();
  REQUIRE(QTest::qWaitForWindowExposed(&window));
  QCoreApplication::processEvents();

  QQuickItem* nav = find(shell, "navRail");
  REQUIRE(nav != nullptr);
  // In server order; playlists are left out.
  REQUIRE(find(shell, "lib_a") != nullptr);
  CHECK(find(shell, "lib_a")->isVisible());
  CHECK(find(shell, "lib_m")->isVisible());
  CHECK_FALSE(find(shell, "lib_p")->isVisible());
  CHECK(find(shell, "lib_a")->y() < find(shell, "lib_m")->y());
  // A long name wraps to two lines at most, inside the rail.
  QQuickItem* longLabel = find(find(shell, "lib_s"), "railLabel");
  REQUIRE(longLabel != nullptr);
  CHECK(longLabel->property("lineCount").toInt() <= 2);
  CHECK(longLabel->width() <= nav->width());
  // 420 px is too low for all of it: the rail scrolls, the account stays reachable.
  QQuickItem* flick = find(shell, "navRailFlick");
  REQUIRE(flick != nullptr);
  CHECK(flick->property("interactive").toBool());

  // Opening a library lights its entry.
  QMetaObject::invokeMethod(find(shell, "lib_m"), "clicked");
  CHECK(navigator->currentRoute() == QStringLiteral("library/m"));
  CHECK(find(shell, "lib_m")->property("current").toBool());
  CHECK_FALSE(find(shell, "lib_a")->property("current").toBool());

  // The Menu key: the current entry; again: back to the page.
  QMetaObject::invokeMethod(shell, "toggleNavFocus");
  CHECK(find(shell, "lib_m")->hasActiveFocus());
  QTest::keyClick(&window, Qt::Key_Down);
  CHECK(find(shell, "lib_c")->hasActiveFocus());
  QTest::keyClick(&window, Qt::Key_Right);
  CHECK_FALSE(nav->hasActiveFocus());
  // Back on a root page: the rail.
  navigator->reset(QStringLiteral("home"));
  QCoreApplication::processEvents();
  QMetaObject::invokeMethod(shell, "goBack");
  CHECK(find(shell, "nav_home")->hasActiveFocus());
  // Offline: the libraries cannot open.
  shell->setProperty("offline", true);
  CHECK_FALSE(find(shell, "lib_a")->isEnabled());
}

TEST_CASE("The plain wheel over a card row scrolls the page; Shift + wheel scrolls the row") {
  QQmlEngine engine;
  QQuickWindow window;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Controls
Flickable {
  objectName: "page"
  width: 800; height: 500
  contentWidth: width; contentHeight: 1600
  boundsBehavior: Flickable.StopAtBounds
  SmoothWheel {}
  CardRow {
    objectName: "row"
    y: 100
    width: parent.width
    model: 30
    delegate: Rectangle { width: 120; height: 160; color: "red" }
  }
}
)");
  auto* page = qobject_cast<QQuickItem*>(object.get());
  page->setParentItem(window.contentItem());
  window.resize(800, 500);
  window.show();
  auto* row = page->findChild<QQuickItem*>(QStringLiteral("row"));
  REQUIRE(row != nullptr);
  auto* view = row->property("view").value<QQuickItem*>();
  REQUIRE(view != nullptr);
  QElapsedTimer settle;
  settle.start();
  while (settle.elapsed() < 300) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);

  const QPointF over = page->mapToScene(QPointF(300, 200));
  const auto wheel = [&](Qt::KeyboardModifiers modifiers) {
    QWheelEvent event(over, window.mapToGlobal(over), QPoint(), QPoint(0, -120), Qt::NoButton, modifiers,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&window, &event);
    QElapsedTimer waited;
    waited.start();
    while (waited.elapsed() < 400) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  };
  wheel(Qt::NoModifier);
  CHECK(page->property("contentY").toDouble() > 10);
  CHECK(view->property("contentX").toDouble() == doctest::Approx(0.0));
  wheel(Qt::ShiftModifier);
  CHECK(view->property("contentX").toDouble() > 10);
}

TEST_CASE("Leaving full screen goes straight back to a maximized window") {
  QQuickWindow window;
  window.resize(800, 500);
  window.showMaximized();
  REQUIRE(window.windowStates() == Qt::WindowMaximized);
  ui::WindowMode::toggleFullScreen(&window);
  CHECK(window.visibility() == QWindow::FullScreen);
  CHECK(ui::WindowMode::isFullScreen(&window));
  QList<QWindow::Visibility> seen;
  auto watch = QObject::connect(&window, &QWindow::visibilityChanged, [&](QWindow::Visibility v) { seen.append(v); });
  ui::WindowMode::leaveFullScreen(&window);
  QObject::disconnect(watch);
  CHECK(window.windowStates() == Qt::WindowMaximized);
  // Never a plain window on the way.
  CHECK_FALSE(seen.contains(QWindow::Windowed));
  // A plain window comes back plain.
  window.showNormal();
  ui::WindowMode::toggleFullScreen(&window);
  CHECK(window.windowStates() == Qt::WindowFullScreen);
  ui::WindowMode::toggleFullScreen(&window);
  CHECK(window.windowStates() == Qt::WindowNoState);
}

TEST_CASE("The wheel scrolls a page smoothly and by a fixed step per notch") {
  QQmlEngine engine;
  QQuickWindow window;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Controls
Flickable {
  width: 800; height: 500
  contentWidth: width; contentHeight: 5000
  boundsBehavior: Flickable.StopAtBounds
  SmoothWheel {}
}
)");
  auto* page = qobject_cast<QQuickItem*>(object.get());
  page->setParentItem(window.contentItem());
  window.resize(800, 500);
  window.show();
  const auto pump = [](int ms) {
    QElapsedTimer waited;
    waited.start();
    while (waited.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
  };
  pump(200);
  const QPointF over = page->mapToScene(QPointF(300, 200));
  const auto wheel = [&](int notches) {
    QWheelEvent event(over, window.mapToGlobal(over), QPoint(), QPoint(0, -120 * notches), Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&window, &event);
  };
  wheel(1);
  pump(30);
  const double early = page->property("contentY").toDouble();
  pump(600);
  const double one = page->property("contentY").toDouble();
  // Eased: part of the way at first, the whole step in the end.
  CHECK(early > 0);
  CHECK(early < one);
  CHECK(one >= 100);
  // Notches in quick succession add up.
  wheel(1);
  wheel(1);
  pump(600);
  CHECK(page->property("contentY").toDouble() == doctest::Approx(one * 3).epsilon(0.02));
  // And it stops at the top.
  wheel(-100);
  pump(600);
  CHECK(page->property("contentY").toDouble() == doctest::Approx(0.0));
}

#include <QDir>

// JFD_UI_SCREENSHOTS=<dir>: a sample page in each theme at several window
// sizes, for the theme and size gallery in CI.
TEST_CASE("Theme and size gallery") {
  const QString dir = qEnvironmentVariable("JFD_UI_SCREENSHOTS");
  if (dir.isEmpty()) return;
  QDir().mkpath(dir);
  QQmlEngine engine;
  auto* navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
  navigator->setPlaceholderPage(QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml")));
  navigator->reset(QStringLiteral("home"));
  auto* theme = engine.singletonInstance<QObject*>("Jfd.Ui.Theme", "Theme");
  auto* overlay = engine.singletonInstance<QObject*>("Jfd.Ui.Theme", "Overlay");
  QQuickWindow window;
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Theme
import Jfd.Ui.Controls
import Jfd.Ui.Shell
Item {
  id: root
  width: 1280; height: 720
  AppShell { id: shell; anchors.fill: parent }
  Rectangle {
    x: shell.stack.x; y: shell.stack.y; width: shell.stack.width; height: shell.stack.height
    color: Theme.background
    Column {
      anchors.fill: parent
      anchors.margins: Theme.pageMargin
      spacing: Theme.spacingLarge
      Heading { text: "Home" }
      Flow {
        width: parent.width
        spacing: Theme.spacing
        ActionButton { text: "Play"; primary: true; iconSource: Icons.play }
        ActionButton { text: "Watch together"; iconSource: Icons.group }
        GlassPanel { width: 220; height: 40; popup: true; Text { anchors.centerIn: parent; text: "Glass panel"; color: Theme.text } }
        SkeletonBox { width: 160; height: 40; radius: Theme.radiusLarge }
        StateMessage { width: 320; height: 220; kind: "error"; description: "Cannot reach the server." }
        IconButton { iconSource: Icons.search; toolTipText: "Search" }
        ToggleSwitch { checked: true }
      }
      InputField { width: Math.min(parent.width, 360); label: "Server address"; text: "https://jellyfin.example" }
      ListItem { width: Math.min(parent.width, 360); text: "Library"; subtitle: "Movies"; iconSource: Icons.library; highlighted: true }
      CardRow {
        width: parent.width
        title: "Continue watching"
        model: 12
        cardHeight: Math.round(Theme.posterWidth / Theme.posterAspect) + 52
        delegate: PosterCard { title: "Title " + index; subtitle: "2024"; progress: index % 3 ? 0.4 : 0; unplayedCount: index % 4 }
      }
    }
  }
}
)");
  auto* root = qobject_cast<QQuickItem*>(object.get());
  root->setParentItem(window.contentItem());
  window.show();

  struct Look {
    const char* name;
    bool dark;
    const char* accent;
    bool depth = false;
  };
  const Look looks[] = {{"depth", true, "#5fb3c6", true},
                        {"dark", true, "#00a4dc"}, {"light", false, "#00a4dc"}, {"light-purple", false, "#8e6be8"},
                        {"dark-orange", true, "#f08c2e"}};
  const QSize sizes[] = {{640, 420}, {1024, 768}, {1280, 720}, {1920, 1080}};
  for (const Look& look : looks) {
    const QVariantMap palette = look.depth ? ui::depthPalette()
        : ui::withAccent(look.dark ? ui::darkPalette() : ui::lightPalette(), QColor(QString::fromLatin1(look.accent)), look.dark);
    theme->setProperty("colors", palette);
    overlay->setProperty("colors", ui::withAccent(ui::darkPalette(), QColor(QString::fromLatin1(look.accent)), true));
    for (const QSize& size : sizes) {
      window.resize(size);
      root->setSize(QSizeF(size));
      QElapsedTimer settle;
      settle.start();
      while (settle.elapsed() < 300) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
      const QString file = QStringLiteral("%1/%2-%3x%4.png").arg(dir, QString::fromLatin1(look.name)).arg(size.width()).arg(size.height());
      CHECK(window.grabWindow().save(file));
    }
  }
}


TEST_CASE("The toast's link button opens its link, and the toast is a card of its own") {
  QQmlEngine engine;
  QQuickWindow window;
  window.resize(1280, 720);
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Controls
Item {
  width: 1280; height: 720
  Toast { id: toast; objectName: "toast" }
  // Stands in for the app's handler of the update links.
  property QtObject sink: QtObject {
    property var opened: []
    function open(link: url) { opened = opened.concat([link.toString()]) }
  }
  function show() { toast.show("Version 9 is ready to install.", "info", "Restart and update", "jfd-test-update:restart") }
}
)");
  auto* root = qobject_cast<QQuickItem*>(object.get());
  root->setParentItem(window.contentItem());
  window.show();
  REQUIRE(QTest::qWaitForWindowExposed(&window));
  auto* sink = root->property("sink").value<QObject*>();
  REQUIRE(sink != nullptr);
  QDesktopServices::setUrlHandler(QStringLiteral("jfd-test-update"), sink, "open");
  QMetaObject::invokeMethod(root, "show");
  QQuickItem* toast = find(root, "toast");
  REQUIRE(toast != nullptr);
  QQuickItem* button = find(toast, "toastLink");
  REQUIRE(button != nullptr);
  QTest::qWait(400);
  // The text and the button sit inside the card, side by side.
  QQuickItem* text = find(toast, "toastText");
  REQUIRE(text != nullptr);
  const QRectF card = toast->mapRectToScene(QRectF(0, 0, toast->width(), toast->height()));
  const QRectF textRect = text->mapRectToScene(QRectF(0, 0, text->width(), text->height()));
  const QRectF buttonRect = button->mapRectToScene(QRectF(0, 0, button->width(), button->height()));
  CHECK(card.contains(textRect));
  CHECK(card.contains(buttonRect));
  CHECK_FALSE(textRect.intersects(buttonRect));
  CHECK(toast->property("color").value<QColor>().alpha() == 255);
  // A click on the button opens the link.
  QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, buttonRect.center().toPoint());
  QTest::qWait(100);
  QDesktopServices::unsetUrlHandler(QStringLiteral("jfd-test-update"));
  const QStringList opened = sink->property("opened").toStringList();
  REQUIRE(opened.size() == 1);
  CHECK(opened.first() == QStringLiteral("jfd-test-update:restart"));
}


TEST_CASE("Tooltips: one at a time, the next one along a row at once") {
  QQmlEngine engine;
  QQuickWindow window;
  window.resize(640, 420);
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Controls
Item {
  width: 640; height: 420
  property alias first: first
  property alias second: second
  Item { x: 100; y: 100; width: 40; height: 40; ToolTipLabel { id: first; text: "Audio and subtitles" } }
  Item { x: 150; y: 100; width: 40; height: 40; ToolTipLabel { id: second; text: "Episodes" } }
}
)");
  auto* root = qobject_cast<QQuickItem*>(object.get());
  root->setParentItem(window.contentItem());
  window.show();
  REQUIRE(QTest::qWaitForWindowExposed(&window));
  auto* first = root->property("first").value<QQuickItem*>();
  auto* second = root->property("second").value<QQuickItem*>();
  const auto bubbleShown = [](QQuickItem* tip) { return tip->property("active").toBool(); };
  // The first waits a moment.
  first->setProperty("shown", true);
  QTest::qWait(100);
  CHECK_FALSE(bubbleShown(first));
  QTest::qWait(600);
  CHECK(bubbleShown(first));
  // The pointer moves on: the next shows at once and the first is gone,
  // even before its own hover has ended.
  second->setProperty("shown", true);
  CHECK(bubbleShown(second));
  CHECK_FALSE(bubbleShown(first));
  first->setProperty("shown", false);
  CHECK(bubbleShown(second));
  second->setProperty("shown", false);
  CHECK_FALSE(bubbleShown(second));
  // Back within a second: no wait either.
  first->setProperty("shown", true);
  CHECK(bubbleShown(first));
  first->setProperty("shown", false);
}

TEST_CASE("Focus follows the mouse is off by default and follows its setting") {
  QTemporaryDir dir;
  REQUIRE(dir.isValid());
  settings::SettingsRegistry registry;
  REQUIRE(settings::registerCommonSections(registry));
  settings::Settings settings(registry, dir.filePath(QStringLiteral("settings.ini")));
  ui::FocusFollowsMouse follow(settings);
  CHECK_FALSE(follow.enabled());

  settings.setValue(settings::keys::FocusFollowsMouse, true);
  CHECK(follow.enabled());
  // The mouse entering a window of an active application changes nothing.
  QWindow window;
  window.resize(200, 200);
  window.show();
  QEvent enter(QEvent::Enter);
  CHECK_FALSE(follow.eventFilter(&window, &enter));

  settings.setValue(settings::keys::FocusFollowsMouse, false);
  CHECK_FALSE(follow.enabled());
}

TEST_CASE("A button's icon and label sit in its middle and the label is never cut short") {
  QQmlEngine engine;
  QQuickWindow window;
  window.resize(800, 300);
  auto object = create(engine, R"(
import QtQuick
import Jfd.Ui.Controls
Column {
  spacing: 8
  ActionButton { objectName: "plain"; text: "Create room" }
  ActionButton { objectName: "wide"; width: 300; text: "Details"; iconSource: Icons.info }
  ActionButton { objectName: "primary"; primary: true; text: "Resume"; iconSource: Icons.play; progress: 0.4 }
  ActionButton { objectName: "narrow"; width: 90; text: "A very long label that cannot fit"; iconSource: Icons.play }
}
)");
  auto* root = qobject_cast<QQuickItem*>(object.get());
  root->setParentItem(window.contentItem());
  window.show();
  REQUIRE(QTest::qWaitForWindowExposed(&window));
  QTest::qWait(50);

  for (const char* name : {"plain", "wide", "primary"}) {
    CAPTURE(name);
    QQuickItem* button = find(root, name);
    REQUIRE(button != nullptr);
    QQuickItem* label = find(button, "buttonLabel");
    REQUIRE(label != nullptr);
    // The whole label shows: its width is its natural width.
    CHECK(label->width() == doctest::Approx(label->implicitWidth()).epsilon(0.01));
    CHECK(label->width() > 10);
    // The row of icon and label is centred in the button.
    QQuickItem* row = label->parentItem();
    const QRectF inButton = row->mapRectToItem(button, QRectF(0, 0, row->width(), row->height()));
    CHECK(inButton.left() >= 0);
    CHECK(inButton.right() <= button->width());
    CHECK(std::abs((inButton.left() + inButton.right()) / 2 - button->width() / 2) <= 1.0);
    const QRectF labelInButton = label->mapRectToItem(button, QRectF(0, 0, label->width(), label->height()));
    CHECK(labelInButton.right() <= button->width() - 4);
  }
  // A label wider than its button is elided inside the button.
  QQuickItem* narrow = find(root, "narrow");
  QQuickItem* narrowLabel = find(narrow, "buttonLabel");
  const QRectF narrowRect = narrowLabel->mapRectToItem(narrow, QRectF(0, 0, narrowLabel->width(), narrowLabel->height()));
  CHECK(narrowRect.left() >= 0);
  CHECK(narrowRect.right() <= narrow->width());
}
