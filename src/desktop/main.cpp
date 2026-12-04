#include "AppServices.h"

#include <jfd/account/Account.h>
#include "IntegrationServices.h"
#include <MpvPlayer.h>
#include "LegacyInstall.h"
#include "Logging.h"
#include "FlowCheck.h"
#include "SmokeTest.h"
#include "ThemeInstall.h"
#include "Translations.h"

#include <jfd/integrations/IntegrationsSettings.h>
#include <jfd/platform/SingleInstance.h>
#include <jfd/music/MusicPlayer.h>
#include <jfd/remote/RemoteCommands.h>
#include <jfd/remote/RemoteSettings.h>
#include <jfd/session/GroupModel.h>
#include <jfd/session/RoomsModel.h>
#include <jfd/session/SessionRuntime.h>
#include <jfd/settings/CommonSections.h>
#include <jfd/ui/MusicUi.h>
#include <jfd/ui/Navigator.h>
#include <jfd/ui/PlayerModel.h>
#include <jfd/ui/PlayerSession.h>
#include <jfd/ui/FocusFollowsMouse.h>
#include <jfd/ui/WindowStateKeeper.h>

#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QEventLoop>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QFont>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <QTemporaryDir>
#include <QtQml/qqmlextensionplugin.h>

#include <QOpenGLContext>

#include <clocale>
#include <cstdio>
#include <memory>
#include <optional>

#if defined(Q_OS_LINUX)
#  include <unistd.h>
#endif

// The QML modules are static libraries linked into the executable.
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ThemePlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ControlsPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_ShellPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_SettingsPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_LibraryPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_GroupPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_PlayerPlugin)
Q_IMPORT_QML_PLUGIN(Jfd_Ui_MusicPlugin)

using namespace jfd;

namespace {

  struct Options {
    bool smoke = false;
    // --flow: the smoke test's server path (FlowCheck); implies --smoke.
    bool flow = false;
    // --reset-theme: dark theme, blue accent.
    bool resetTheme = false;
    // --help or --version: printed by QCommandLineParser, also while the
    // app runs, so no hand-over.
    bool information = false;
    QString settingsFile;
  };

  // Before QGuiApplication: the interface scale has to be set first. Only
  // the options needed that early are read here; QCommandLineParser checks
  // the full command line afterwards.
  Options earlyOptions(int argc, char* argv[]) {
    Options options;
    for (int i = 1; i < argc; ++i) {
      const QString arg = QString::fromLocal8Bit(argv[i]);
      if (arg == QLatin1String("--smoke")) {
        options.smoke = true;
      } else if (arg == QLatin1String("--flow")) {
        options.smoke = true;
        options.flow = true;
      } else if (arg == QLatin1String("--help") || arg == QLatin1String("-h") || arg == QLatin1String("-?") ||
                 arg == QLatin1String("--help-all") || arg == QLatin1String("--version") ||
                 arg == QLatin1String("-v")) {
        options.information = true;
      } else if (arg == QLatin1String("--reset-theme")) {
        options.resetTheme = true;
      } else if (arg == QLatin1String("--settings-file") && i + 1 < argc) {
        options.settingsFile = QString::fromLocal8Bit(argv[++i]);
      } else if (arg.startsWith(QLatin1String("--settings-file="))) {
        options.settingsFile = arg.section(QLatin1Char('='), 1);
      }
    }
    return options;
  }

  // Each module's settings section, before the file opens.
  bool registerSettings(settings::SettingsRegistry& registry, const desktop::LegacyImport& legacy,
                        settings::ThemeChoices themeFiles) {
    bool ok = settings::registerCommonSections(registry, std::move(themeFiles));
    ok = desktop::registerLibrarySettings(registry) && ok;
    ok = integrations::registerIntegrationsSettings(registry) && ok;
    ok = desktop::registerPlayerSettings(registry) && ok;
    ok = desktop::registerGroupSettings(registry) && ok;
    ok = remote::registerRemoteSettings(registry) && ok;
    ok = desktop::registerMusicSettings(registry) && ok;
    ok = desktop::registerInputSettings(registry) && ok;
    ok = desktop::registerDownloadSettings(registry) && ok;
    ok = desktop::registerLegacySettings(registry, legacy) && ok;
    // Other modules: ok = <module>::registerSettings(registry) && ok;
    return ok;
  }

#if defined(Q_OS_LINUX)
  // Under Wayland, Qt Quick needs OpenGL on Wayland surfaces (EGL); when the
  // system cannot give it a context, the first frame aborts the program. A
  // context that cannot be made here starts the program again on XWayland,
  // once, which has worked wherever X11 does. QT_QPA_PLATFORM set by the user
  // is left alone.
  void leaveWaylandWithoutOpenGl(char* argv[]) {
    static constexpr char Retried[] = "JFD_WAYLAND_GL_RETRIED";
    if (QGuiApplication::platformName() != QLatin1String("wayland") || qEnvironmentVariableIsSet(Retried) ||
        qEnvironmentVariableIsSet("QT_QPA_PLATFORM") || qEnvironmentVariableIsEmpty("DISPLAY")) {
      return;
    }
    QOpenGLContext context;
    if (context.create()) return;
    std::fprintf(stderr, "OpenGL is not available on Wayland here; starting again on X11 (XWayland)\n");
    qputenv(Retried, "1");
    qputenv("QT_QPA_PLATFORM", "xcb");
    execv("/proc/self/exe", argv);
    std::fprintf(stderr, "Could not start again on X11; start with QT_QPA_PLATFORM=xcb\n");
  }
#endif

  // `--command <name>`: hands the command to the running app and exits,
  // before any settings or log file are touched. 0: delivered; 1: the app
  // is not running; 2: not a command.
  int sendCommand(int argc, char* argv[], const QString& text) {
    QCoreApplication app(argc, argv);
    if (!remote::parseLocalCommand(text)) {
      std::fprintf(stderr, "Unknown command \"%s\". Commands: %s\n", qPrintable(text),
                   qPrintable(remote::localCommandNames().join(QStringLiteral(", "))));
      return 2;
    }
    platform::SingleInstance instance;
    if (!instance.sendToPrimary(app.arguments())) {
      std::fprintf(stderr, "Jellyfin Desktop Next is not running\n");
      return 1;
    }
    return 0;
  }

} // namespace

int main(int argc, char* argv[]) {
  // The profile folders are %APPDATA% and %LOCALAPPDATA%\Jellyfin Desktop Next
  // on Windows; the MSI removes them by these names
  // (packaging/windows/jellyfin-desktop-next.wxs), so keep them in step.
  QCoreApplication::setApplicationName(QStringLiteral("Jellyfin Desktop Next"));
  QCoreApplication::setApplicationVersion(QStringLiteral(JFD_VERSION));
  QGuiApplication::setApplicationDisplayName(QStringLiteral("Jellyfin"));

  {
    QStringList arguments;
    for (int i = 0; i < argc; ++i) arguments.append(QString::fromLocal8Bit(argv[i]));
    if (const auto command = remote::commandArgument(arguments)) return sendCommand(argc, argv, *command);
  }

  const Options options = earlyOptions(argc, argv);
  // The smoke test never touches the user's settings.
  std::optional<QTemporaryDir> smokeProfile;
  QString settingsFile = options.settingsFile;
  if (options.smoke && settingsFile.isEmpty()) {
    smokeProfile.emplace();
    settingsFile = smokeProfile->filePath(QStringLiteral("settings.ini"));
  }

  // The 2.x import below logs what it took over; that belongs in the log
  // file and the diagnostic report, which start later.
  desktop::bufferEarlyLog();

  // One copy per user: a second start hands its arguments over and exits
  // before it opens the settings or the log, both of which belong to the
  // running copy (a second log start would rotate its live log away). Only
  // the client side of the socket works before QGuiApplication; listening
  // waits for it below, where a start race is settled. The smoke test runs
  // beside a running app.
  if (!options.smoke && !options.information) {
    QStringList arguments;
    for (int i = 0; i < argc; ++i) arguments.append(QString::fromLocal8Bit(argv[i]));
    if (platform::SingleInstance().sendToPrimary(arguments)) {
      desktop::stopLogFile();
      return 0;
    }
  }

  desktop::AppServices services;
  desktop::LegacyImport legacy = desktop::findLegacyImport(options.smoke);
  if (settingsFile.isEmpty()) {
    settingsFile = settings::Settings::defaultFilePath();
  }
  // Theme files live next to the settings.
  desktop::ThemeCatalog themeCatalog(QDir(QFileInfo(settingsFile).absolutePath() + QStringLiteral("/themes")));
  if (!registerSettings(services.settingsRegistry, legacy, desktop::themeChoices(themeCatalog))) {
    std::fprintf(stderr, "Invalid settings schema\n");
    return 2;
  }
  const bool firstStart = !QFile::exists(settingsFile);
  services.settings = std::make_unique<settings::Settings>(services.settingsRegistry, settingsFile);
  desktop::importLegacyAtFirstStart(services, legacy, firstStart);
  // For when a theme left nothing readable on screen.
  if (options.resetTheme) {
    desktop::resetThemeSettings(*services.settings);
  }

  const double scale = services.settings->value(settings::keys::Scale).toDouble();
  if (scale != 1.0 && qEnvironmentVariableIsEmpty("QT_SCALE_FACTOR")) {
    qputenv("QT_SCALE_FACTOR", QByteArray::number(scale, 'f', 2));
  }
  desktop::requestHdrOutput(*services.settings);

  QGuiApplication app(argc, argv);
  // QGuiApplication took the system's locale for the C library; numbers stay
  // in the C format, which libmpv requires (it does not start otherwise:
  // "Non-C locale detected"). Qt's own QLocale is not affected.
  std::setlocale(LC_NUMERIC, "C");
#if defined(Q_OS_LINUX)
  leaveWaylandWithoutOpenGl(argv);
#endif
  QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/jellyfin-desktop-next.png")));

  QCommandLineParser parser;
  parser.setApplicationDescription(QStringLiteral("Jellyfin desktop client"));
  parser.addHelpOption();
  parser.addVersionOption();
  parser.addOption({QStringLiteral("smoke"), QStringLiteral("Open the window, visit every page, quit.")});
  parser.addOption({QStringLiteral("flow"),
                    QStringLiteral("Sign in to JFD_TEST_SERVER_URL, open a series and an episode, play them, "
                                   "switch tracks, quit.")});
  parser.addOption({QStringLiteral("reset-theme"),
                    QStringLiteral("Go back to the dark theme with the blue accent, then start.")});
  parser.addOption({QStringLiteral("settings-file"), QStringLiteral("Use this settings file."), QStringLiteral("path")});
  parser.addOption({QStringLiteral("tv"),
                    QStringLiteral("Start in TV mode (larger text and controls, arrow navigation), without changing "
                                   "the setting.")});
  // Handled above, before the application starts; listed for --help.
  parser.addOption({QStringLiteral("command"),
                    QStringLiteral("Send a command to the running app and exit: ") +
                        remote::localCommandNames().join(QStringLiteral(", ")) + QLatin1Char('.'),
                    QStringLiteral("name")});
  parser.process(app);
  if (options.flow && !desktop::FlowCheck::configured()) {
    std::fprintf(stderr, "--flow needs JFD_TEST_SERVER_URL, JFD_TEST_USER and JFD_TEST_PASSWORD\n");
    return 2;
  }

  // Becomes the primary copy, before the log file starts. Hands over after
  // all when another copy started at the same moment and won.
  std::optional<platform::SingleInstance> instance;
  if (!options.smoke) {
    instance.emplace();
    if (!instance->start(app.arguments())) {
      desktop::stopLogFile();
      return 0;
    }
  }

  services.isolatedProfile = smokeProfile.has_value();
  desktop::forgetRemovedFeatures(settingsFile, services.isolatedProfile);
  services.cacheDirectory =
      smokeProfile ? QString() : QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  services.logDirectory = smokeProfile ? smokeProfile->filePath(QStringLiteral("logs"))
                                       : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                                             QStringLiteral("/logs");
  desktop::setLogLevel(services.settings->value(settings::keys::LogLevel).toString());
  desktop::startLogFile(services.logDirectory);
  // The "running" marker and the crash handler; tells when the previous
  // session crashed.
  desktop::startCrashGuard(services);
  QObject::connect(services.settings.get(), &settings::Settings::valueChanged,
                   [](const QString& key, const QVariant& value) {
                     if (key == settings::keys::LogLevel) {
                       desktop::setLogLevel(value.toString());
                     }
                   });

  desktop::installTranslations(app,
                               desktop::resolveLanguage(services.settings->value(settings::keys::Language).toString()));

  // How text is drawn (Appearance > Text rendering; JFD_TEXT_RENDERING
  // overrides it for a comparison). Qt's distance-field text is the default:
  // the system rasteriser with full hinting made Nunito uneven on Windows.
  QString textRendering = qEnvironmentVariable("JFD_TEXT_RENDERING");
  if (textRendering.isEmpty()) textRendering = services.settings->value(settings::keys::TextRendering).toString();
  if (textRendering == QLatin1String("sharp") || textRendering == QLatin1String("hinted") ||
      textRendering == QLatin1String("native")) {
    QQuickWindow::setTextRenderType(QQuickWindow::NativeTextRendering);
    // Unhinted keeps the letters' own widths and spacing.
    QFont font = QGuiApplication::font();
    font.setHintingPreference(textRendering == QLatin1String("hinted") ? QFont::PreferFullHinting
                                                                       : QFont::PreferNoHinting);
    QGuiApplication::setFont(font);
  } else if (textRendering == QLatin1String("curve")) {
    QQuickWindow::setTextRenderType(QQuickWindow::CurveTextRendering);
  } else {
    QQuickWindow::setTextRenderType(QQuickWindow::QtTextRendering);
  }

  int exitCode = 0;
  QElapsedTimer shutdown;
  {
    QQmlApplicationEngine engine;
    desktop::installShell(services, engine);
    desktop::installCommands(services, engine);
    desktop::installLibrary(services, engine);
    desktop::installLegacy(services, legacy, !options.smoke);
    desktop::installSession(services);
    // A package that cannot play (libmpv missing or refusing to start) fails
    // the smoke test.
    if (options.smoke && !services.player->isValid()) {
      std::fprintf(stderr, "FAILED: mpv did not start\n");
      desktop::stopLogFile();
      return 4;
    }
    desktop::installDownloads(services);
    desktop::installPlayer(services, engine);
    desktop::installIntegrations(services, engine);
    // The media controls and Discord follow the playback session.
    desktop::connectIntegrations(
        services, services.session->hub(),
        [session = services.session.get()](core::SessionInput input) { session->post(std::move(input)); },
        *services.client);
    desktop::installGroup(services, engine);
    desktop::installMusic(services, engine);
    desktop::installDownloadScreens(services, engine);
    // Other modules: desktop::install<Module>(services, engine);

    // Home when the saved session was restored.
    if (services.navigator->depth() == 0) {
      services.navigator->reset(QStringLiteral("login"));
    }

    engine.loadFromModule("Jfd.Desktop", "Main");
    auto* window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (window == nullptr) {
      std::fprintf(stderr, "The main window did not load\n");
      desktop::stopLogFile();
      return 3;
    }

    desktop::installAppearance(services, themeCatalog, engine, *window);
    desktop::installMiniPlayer(services, engine);
    desktop::installRoomBar(engine);
    desktop::startEffects(services, engine, *window);
    desktop::installTvMode(services, engine, parser.isSet(QStringLiteral("tv")));
    desktop::announceLegacyImport(legacy, *window);
    desktop::installDiagnostics(services, *window);

    ui::WindowStateKeeper windowState(window, *services.settings);
    windowState.restoreAndShow(QSize(1280, 800));
    ui::FocusFollowsMouse focusFollowsMouse(*services.settings);
    desktop::startIntegrations(services, *window, !options.smoke);
    desktop::startRemote(services, *window);
    desktop::startServerNotices(services, *window);
    // Started from the Discord card's "Join" link.
    desktop::openJoinLink(services, *window, app.arguments());
    desktop::installInput(services, engine, *window);
    if (instance) {
      QObject::connect(&*instance, &platform::SingleInstance::activated, window,
                       [window, &services](const QStringList& arguments) {
                         // A --command acts without bringing the window forward.
                         if (desktop::runCommand(services, arguments)) {
                           return;
                         }
                         // The Discord card's "Join": the room opens in this window.
                         desktop::openJoinLink(services, *window, arguments);
                         if (window->visibility() == QWindow::Minimized) {
                           window->showNormal();
                         }
                         window->raise();
                         window->requestActivate();
                       });
    }

    // The smoke test checks below that the log file hides access keys.
    constexpr const char* PlantedKey = "smoke0planted0access0key";
    if (options.smoke) {
      qWarning("smoke: planted http://127.0.0.1/Videos/x/stream?api_key=%s&Static=true", PlantedKey);
      // As MpvPlayer forwards mpv's own messages.
      qWarning().noquote() << "mpv ffmpeg http: HTTP error 404 Not Found for" <<
          QStringLiteral("https://jellyfin.example.org/Videos/x/master.m3u8?ApiKey=%1").arg(QLatin1String(PlantedKey));
    }

    // One press of "Save diagnostic report", checked after shutdown.
    if (options.smoke) {
      QTimer::singleShot(300, window, [&services] {
        services.settings->trigger(settings::keys::SaveReport);
      });
    }

    std::unique_ptr<desktop::SmokeTest> smoke;
    std::unique_ptr<desktop::FlowCheck> flow;
    if (options.flow) {
      flow = std::make_unique<desktop::FlowCheck>(*window, services);
      flow->start();
    } else if (options.smoke) {
      smoke = std::make_unique<desktop::SmokeTest>(*window, *services.navigator);
      smoke->start();
    }

    exitCode = app.exec();
    shutdown.start();
    windowState.save();
    // Before the window they are attached to.
    services.integrations.reset();
    // No remote commands while quitting.
    services.remote.reset();
    // Report the playing file stopped and leave a SyncPlay group so the
    // others are not left waiting; bounded by a timeout inside prepareExit.
    bool left = false;
    QEventLoop leaving;
    desktop::prepareExit(services, [&] {
      left = true;
      leaving.quit();
    });
    if (!left) {
      leaving.exec();
    }
    if (((smoke && !smoke->passed()) || (flow && !flow->passed())) && exitCode == 0) {
      exitCode = 1;
    }
    // Leaving the scope destroys the window and the engine before the
    // services they use.
  }
  // The player screen's model and the group model subscribe to the
  // session; the session runs on the player and on the library's client
  // and socket.
  ui::PlayerSession::setInstance(nullptr);
  services.playerModel.reset();
  desktop::uninstallGroup(services);
  desktop::uninstallMusic(services);
  desktop::uninstallDownloads(services);
  services.session.reset();
  services.player.reset();
  services.library.reset();
  services.account.reset();
  services.settings.reset();
  // A clean exit: the next start finds no marker.
  desktop::endCrashGuard(services);
  desktop::stopLogFile();

  const qint64 shutdownMs = shutdown.elapsed();
  if (options.smoke && legacy.profile) {
    std::printf("smoke: imported %d settings from 2.x, server %s\n", legacy.imported,
                legacy.profile->serverAddress.isEmpty() ? "none" : "found");
    if (legacy.imported <= 0 || legacy.profile->serverAddress.isEmpty()) {
      std::printf("smoke: FAILED: the 2.x profile was not imported\n");
      exitCode = 1;
    }
  }
  if (options.smoke) {
    QFile log(services.logDirectory + QStringLiteral("/jellyfin-desktop.log"));
    const QByteArray written = log.open(QIODevice::ReadOnly) ? log.readAll() : QByteArray();
    if (!written.contains("api_key=***") || !written.contains("https://***/Videos") ||
        written.contains("planted0access0key") || written.contains("jellyfin.example.org")) {
      std::printf("smoke: FAILED: the log file must hide access keys\n");
      exitCode = 1;
    }
    const QStringList reports = QDir(services.logDirectory + QStringLiteral("/reports"))
                                    .entryList({QStringLiteral("jfd-report-*.zip")}, QDir::Files);
    bool reportOk = reports.size() == 1;
    if (reportOk) {
      QFile zip(services.logDirectory + QStringLiteral("/reports/") + reports.first());
      const QByteArray bytes = zip.open(QIODevice::ReadOnly) ? zip.readAll() : QByteArray();
      // Stored entries: secrets would be visible in the raw bytes.
      reportOk = !bytes.isEmpty() && bytes.size() <= 10 * 1024 * 1024 && bytes.contains("report.txt") &&
                 bytes.contains("log.txt") && !bytes.contains("planted0access0key") &&
                 !bytes.contains("jellyfin.example.org");
    }
    std::printf("smoke: diagnostic report %s\n", reportOk ? "ok" : "FAILED");
    if (!reportOk) {
      exitCode = 1;
    }
    std::printf("smoke: shutdown took %lld ms\n", static_cast<long long>(shutdownMs));
    if (shutdownMs >= 1000) {
      std::printf("smoke: FAILED: shutdown must take under 1 s\n");
      exitCode = 1;
    }
  }
  return exitCode;
}
