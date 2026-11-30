#include "AppServices.h"

#include <jfd/settings/CommonSections.h>
#include <jfd/ui/GraphicsInfo.h>
#include <jfd/ui/LibraryUi.h>
#include <jfd/ui/MusicUi.h>
#include <jfd/ui/Navigator.h>
#include <jfd/ui/SettingsModel.h>

#include <QDesktopServices>
#include <QDir>
#include <QLoggingCategory>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QUrl>

namespace jfd::desktop {

  namespace {
    Q_LOGGING_CATEGORY(lcEffects, "jfd.app.effects")
  } // namespace

  void installShell(AppServices& services, QQmlEngine& engine) {
    services.navigator = engine.singletonInstance<ui::Navigator*>("Jfd.Ui.Shell", "Navigator");
    services.appSettings = engine.singletonInstance<ui::AppSettings*>("Jfd.Ui.Settings", "AppSettings");
    Q_ASSERT(services.navigator != nullptr && services.appSettings != nullptr);

    services.appSettings->attach(services.settings.get());

    ui::Navigator& navigator = *services.navigator;
    navigator.setPlaceholderPage(QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Shell/PlaceholderPage.qml")));
    navigator.registerPage(QStringLiteral("settings"),
                           QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Settings/SettingsPage.qml")));

    QObject::connect(services.settings.get(), &settings::Settings::actionTriggered, &navigator,
                     [&services](const QString& key) {
                       if (key == settings::keys::OpenLogFolder) {
                         QDir().mkpath(services.logDirectory);
                         QDesktopServices::openUrl(QUrl::fromLocalFile(services.logDirectory));
                       }
                       // Sign out and Change server: installLibrary.
                     });
  }

  void startEffects(AppServices& services, QQmlEngine& engine, QQuickWindow& window) {
    QObject* theme = engine.singletonInstance<QObject*>("Jfd.Ui.Theme", "Theme");
    Q_ASSERT(theme != nullptr);
    // Until the GPU is known, automatic means full effects.
    auto detected = std::make_shared<bool>(false);
    const auto apply = [&services, theme, detected] {
      const QString mode = services.settings->value(settings::keys::Effects).toString();
      const bool reduced = mode == QLatin1String("on") || (mode == QLatin1String("auto") && *detected);
      theme->setProperty("reducedEffects", reduced);
    };
    const auto applyText = [&services, theme] {
      const QString size = services.settings->value(settings::keys::TextSize).toString();
      theme->setProperty("textScale", size == QLatin1String("larger") ? 1.3
                                      : size == QLatin1String("large") ? 1.15
                                                                       : 1.0);
    };
    apply();
    applyText();
    QObject::connect(services.settings.get(), &settings::Settings::valueChanged, theme,
                     [apply, applyText](const QString& key) {
                       if (key == settings::keys::Effects) {
                         apply();
                       } else if (key == settings::keys::TextSize) {
                         applyText();
                       }
                     });

    // Images are asked for at the window's pixel ratio: pages opened after
    // the window moves to a screen with another ratio follow it.
    const auto followRatio = [&services, &window] {
      const qreal ratio = window.devicePixelRatio();
      if (services.libraryUi != nullptr) services.libraryUi->setDevicePixelRatio(ratio);
      if (services.musicUi) services.musicUi->setDevicePixelRatio(ratio);
    };
    followRatio();
    QObject::connect(&window, &QWindow::screenChanged, &window, [followRatio] { followRatio(); });
    ui::probeGraphics(window, [&services, detected, apply](const ui::GraphicsDevice& device) {
      *detected = ui::prefersReducedEffects(device);
      services.graphicsDescription = device.api + QStringLiteral(", ") + device.name;
      static const char* const kinds[] = {"unknown", "integrated", "discrete", "software"};
      qCInfo(lcEffects).nospace().noquote()
          << "graphics: " << device.api << ", \"" << device.name << "\", vendor 0x" << Qt::hex
          << device.vendorId << Qt::dec << ", " << kinds[int(device.kind)]
          << "; simplified effects on automatic: " << (*detected ? "on" : "off");
      apply();
    });
  }

} // namespace jfd::desktop
