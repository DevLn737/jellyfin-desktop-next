#include "AppServices.h"

#include <jfd/account/Account.h>
#include <jfd/integrations/IntegrationsSettings.h>
#include <jfd/library/ExternalLinks.h>
#include <jfd/settings/Settings.h>
#include <jfd/settings/CommonSections.h>
#include <jfd/ui/LibraryScreens.h>
#include <jfd/ui/LibraryUi.h>
#include <jfd/ui/Navigator.h>

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QQmlApplicationEngine>
#include <QScreen>
#include <QSysInfo>

namespace jfd::desktop {

  namespace {
    const QString DeviceIdKey = QStringLiteral("library/deviceId");
    const QString FiltersKey = QStringLiteral("library/filters");
    const QString LinksPrefix = QStringLiteral("links/");
    const QString ShikimoriDomainKey = QStringLiteral("links/shikimoriDomain");

    // The links section: the Shikimori domain, then a switch per site.
    bool registerLinkSettings(settings::SettingsRegistry& registry) {
      settings::SectionDescriptor section;
      section.id = QStringLiteral("links");
      section.context = "LinkSettings";
      section.title = QT_TRANSLATE_NOOP("LinkSettings", "External links");
      section.order = 130;

      settings::SettingDescriptor domain;
      domain.key = QStringLiteral("shikimoriDomain");
      domain.type = settings::SettingType::Choice;
      domain.defaultValue = QStringLiteral("io");
      domain.label = QT_TRANSLATE_NOOP("LinkSettings", "Shikimori address");
      domain.choices = {{QStringLiteral("io"), "shikimori.io"}, {QStringLiteral("rip"), "shikimori.rip"}};
      section.settings.append(domain);

      const std::pair<const char*, const char*> sites[] = {
          {"shikimori", QT_TRANSLATE_NOOP("LinkSettings", "Show Shikimori")},
          {"myanimelist", QT_TRANSLATE_NOOP("LinkSettings", "Show MyAnimeList")},
          {"anilist", QT_TRANSLATE_NOOP("LinkSettings", "Show AniList")},
          {"anidb", QT_TRANSLATE_NOOP("LinkSettings", "Show AniDB")},
          {"tvdb", QT_TRANSLATE_NOOP("LinkSettings", "Show TVDB")},
          {"tmdb", QT_TRANSLATE_NOOP("LinkSettings", "Show TMDB")},
          {"imdb", QT_TRANSLATE_NOOP("LinkSettings", "Show IMDb")},
      };
      for (const auto& [site, label] : sites) {
        settings::SettingDescriptor shown;
        shown.key = QLatin1String(site);
        shown.type = settings::SettingType::Bool;
        shown.defaultValue = true;
        shown.label = label;
        section.settings.append(shown);
      }
      return registry.registerSection(std::move(section));
    }

    library::ExternalLinkOptions linkOptions(settings::Settings& settings) {
      library::ExternalLinkOptions options;
      options.shikimoriDomain = settings.value(ShikimoriDomainKey).toString();
      for (const QString& site : library::externalLinkSites())
        if (!settings.value(LinksPrefix + site).toBool()) options.hidden.insert(site);
      return options;
    }

    api::ClientIdentity identity(settings::Settings& settings) {
      api::ClientIdentity identity;
      identity.version = QCoreApplication::applicationVersion();
      identity.device = QSysInfo::machineHostName();
      if (identity.device.isEmpty()) identity.device = QSysInfo::prettyProductName();
      // The server keys sessions and tokens by the device id, so it is made
      // once per profile.
      identity.deviceId = settings.value(DeviceIdKey).toString();
      if (identity.deviceId.isEmpty()) {
        identity.deviceId = api::generateDeviceId();
        settings.setValue(DeviceIdKey, identity.deviceId);
      }
      return identity;
    }
  } // namespace

  struct LibraryServices {
    LibraryServices(account::Account& account, ui::LibraryScreens::Config config)
        : screens(account, std::move(config)) {}
    ui::LibraryScreens screens;
  };

  bool registerLibrarySettings(settings::SettingsRegistry& registry) {
    settings::SectionDescriptor section;
    section.id = QStringLiteral("library");
    section.context = "LibrarySettings";
    section.title = "library";
    section.hidden = true;

    settings::SettingDescriptor deviceId;
    deviceId.key = QStringLiteral("deviceId");
    deviceId.type = settings::SettingType::String;
    deviceId.defaultValue = QString();
    deviceId.label = "deviceId";
    section.settings.append(deviceId);

    // Each library's sort and filters as JSON, keyed by library id.
    settings::SettingDescriptor filters;
    filters.key = QStringLiteral("filters");
    filters.type = settings::SettingType::String;
    filters.defaultValue = QString();
    filters.label = "filters";
    section.settings.append(filters);

    // The last searches, newest first, one per line (the search page
    // offers them before anything is typed).
    settings::SettingDescriptor recent;
    recent.key = QStringLiteral("recentSearches");
    recent.type = settings::SettingType::String;
    recent.defaultValue = QString();
    recent.label = "recentSearches";
    section.settings.append(recent);
    const bool ok = registry.registerSection(std::move(section));
    return registerLinkSettings(registry) && ok;
  }

  void installLibrary(AppServices& services, QQmlEngine& engine) {
    account::Account::Config accountConfig;
    accountConfig.identity = identity(*services.settings);
    // Saved servers sit next to the settings, so the smoke test's temporary
    // profile has its own.
    accountConfig.serversFile =
        QFileInfo(services.settings->filePath()).dir().filePath(QStringLiteral("servers.ini"));
    accountConfig.tokens = services.isolatedProfile ? platform::createUnavailableCredentialStore()
                                                    : platform::createSystemCredentialStore();
    services.account = std::make_unique<account::Account>(std::move(accountConfig));
    account::Account& account = *services.account;
    services.client = &account.client();
    services.socket = &account.socket();
    services.signIn = &account.signIn();

    ui::LibraryScreens::Config config;
    if (!services.cacheDirectory.isEmpty())
      config.imageDirectory = services.cacheDirectory + QStringLiteral("/images");
    if (const QScreen* screen = QGuiApplication::primaryScreen())
      config.devicePixelRatio = screen->devicePixelRatio();
    settings::Settings* store = services.settings.get();
    config.readFilters = [store] {
      return QJsonDocument::fromJson(store->value(FiltersKey).toString().toUtf8()).object();
    };
    config.writeFilters = [store](const QJsonObject& filters) {
      store->setValue(FiltersKey,
                      QString::fromUtf8(QJsonDocument(filters).toJson(QJsonDocument::Compact)));
    };

    services.library = std::make_shared<LibraryServices>(account, std::move(config));
    ui::LibraryScreens& screens = services.library->screens;
    const bool installed = screens.install(engine, *services.navigator);
    Q_ASSERT(installed);
    Q_UNUSED(installed);
    services.libraryUi = screens.ui();
    services.homeSections = screens.home().sections();

    // Messages for the shell's toast; the window exists by the time one is
    // sent.
    QObject::connect(services.libraryUi, &ui::LibraryUi::message, &engine,
                     [&engine](const QString& text, bool error) {
                       auto* app = qobject_cast<QQmlApplicationEngine*>(&engine);
                       if (app == nullptr || app->rootObjects().isEmpty()) return;
                       QObject* shell =
                           app->rootObjects().first()->findChild<QObject*>(QStringLiteral("shell"));
                       if (shell == nullptr) return;
                       QMetaObject::invokeMethod(shell, error ? "showError" : "showMessage",
                                                 Q_ARG(QVariant, QVariant(text)));
                     });

    // The home screen's rows as the user arranged them, kept in step both
    // ways.
    library::HomeModel& home = screens.home();
    settings::Settings* settingsStore = services.settings.get();
    home.setArrangement(library::parseArrangement(settingsStore->value(settings::keys::HomeSections).toString()));
    QObject::connect(&home, &library::HomeModel::arrangementChanged, settingsStore, [&home, settingsStore] {
      settingsStore->setValue(settings::keys::HomeSections, library::formatArrangement(home.arrangement()));
    });
    QObject::connect(settingsStore, &settings::Settings::valueChanged, &home,
                     [&home](const QString& key, const QVariant& value) {
                       if (key == settings::keys::HomeSections) {
                         home.setArrangement(library::parseArrangement(value.toString()));
                       }
                     });

    ui::LibraryUi* libraryUi = services.libraryUi;
    libraryUi->setLinkOptions(linkOptions(*settingsStore));
    QObject::connect(settingsStore, &settings::Settings::valueChanged, libraryUi,
                     [libraryUi, settingsStore](const QString& key, const QVariant&) {
                       if (key.startsWith(LinksPrefix)) libraryUi->setLinkOptions(linkOptions(*settingsStore));
                     });

    ui::Navigator* navigator = services.navigator;
    QObject::connect(services.settings.get(), &settings::Settings::actionTriggered,
                     services.navigator, [&account, navigator](const QString& key) {
                       if (key == settings::keys::CustomizeHome) {
                         navigator->navigate(QStringLiteral("customizeHome"));
                       } else if (key == integrations::keys::DiscordChoose) {
                         navigator->navigate(QStringLiteral("discordPrivacy"));
                       } else if (key == settings::keys::SignOut) {
                         account.signIn().signOut();
                       } else if (key == settings::keys::ChangeServer) {
                         account.signIn().signOut();
                         account.signIn().back();
                       }
                     });

    // Signs in with the saved session, which opens the home page; otherwise
    // main.cpp opens the login page. The modules installed after this join
    // the session as they register with the user scope. The token is read
    // on the credential store's thread: a quick answer still opens home
    // before the window shows; a slow one (a locked keyring's unlock
    // prompt) shows the login page saying "Signing in" until it comes.
    account.restore(std::chrono::milliseconds(250));
  }

} // namespace jfd::desktop
