#include "AppServices.h"

#include <jfd/account/Account.h>

#include <jfd/account/SignIn.h>
#include <jfd/session/GroupModel.h>
#include <jfd/session/RoomsModel.h>
#include <jfd/session/SessionRuntime.h>
#include <jfd/settings/Settings.h>
#include <jfd/settings/SettingsRegistry.h>
#include <jfd/ui/GroupSession.h>
#include <jfd/ui/LibraryUi.h>
#include <jfd/ui/Navigator.h>
#include <jfd/ui/PlayerModel.h>
#include <jfd/ui/RoomsSession.h>

#include <QLoggingCategory>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QUrl>

namespace jfd::desktop {

  namespace {
    Q_LOGGING_CATEGORY(lcGroupInstall, "jfd.app.group")

    const QString SpeedCorrectionKey = QStringLiteral("syncplay/speedCorrection");
    const QString SeekThresholdKey = QStringLiteral("syncplay/seekThresholdMs");

    // The reconciler's defaults (Jellyfin Web's), with the user's two choices.
    core::ReconcilerSettings syncCorrection(const settings::Settings& settings) {
      core::ReconcilerSettings reconciler;
      reconciler.useSpeed = settings.value(SpeedCorrectionKey).toBool();
      reconciler.skipMinimum = core::MediaDelta::fromMilliseconds(settings.value(SeekThresholdKey).toInt());
      return reconciler;
    }
  } // namespace

  bool registerGroupSettings(settings::SettingsRegistry& registry) {
    settings::SectionDescriptor section;
    section.id = QStringLiteral("syncplay");
    section.context = "GroupSettings";
    section.title = QT_TRANSLATE_NOOP("GroupSettings", "Watch together");
    section.order = 110;

    settings::SettingDescriptor speed;
    speed.key = QStringLiteral("speedCorrection");
    speed.type = settings::SettingType::Bool;
    speed.defaultValue = true;
    speed.label = QT_TRANSLATE_NOOP("GroupSettings", "Catch up by changing speed");
    speed.description = QT_TRANSLATE_NOOP(
        "GroupSettings",
        "Small differences from the group are made up by playing a little faster or slower for a moment, "
        "without a jump. Off: only by seeking.");
    section.settings.append(speed);

    settings::SettingDescriptor threshold;
    threshold.key = QStringLiteral("seekThresholdMs");
    threshold.type = settings::SettingType::Int;
    threshold.defaultValue = 400;
    threshold.minimum = 100;
    threshold.maximum = 3000;
    threshold.step = 50;
    threshold.unit = QT_TRANSLATE_NOOP("GroupSettings", "ms");
    threshold.label = QT_TRANSLATE_NOOP("GroupSettings", "Seek when out of step by more than");
    threshold.description = QT_TRANSLATE_NOOP(
        "GroupSettings",
        "With speed correction on, differences up to about half a second are made up by speed first "
        "(at most 10% faster or slower than the group).");
    section.settings.append(threshold);
    return registry.registerSection(std::move(section));
  }

  void installGroup(AppServices& services, QQmlEngine&) {
    Q_ASSERT(services.session && services.client != nullptr && services.socket != nullptr);
    services.group = std::make_unique<session::GroupModel>(*services.session, *services.client, *services.socket);
    session::GroupModel& group = *services.group;
    ui::GroupSession::setInstance(&group);
    services.rooms = std::make_unique<session::RoomsModel>(group, *services.client);
    session::RoomsModel& rooms = *services.rooms;
    ui::RoomsSession::setInstance(&rooms);

    // The correction settings apply while playing, from the next decision.
    session::SessionRuntime& runtime = *services.session;
    settings::Settings& settings = *services.settings;
    runtime.setSyncCorrection(syncCorrection(settings));
    QObject::connect(&settings, &settings::Settings::valueChanged, &group,
                     [&runtime, &settings](const QString& key, const QVariant&) {
                       if (key == SpeedCorrectionKey || key == SeekThresholdKey)
                         runtime.setSyncCorrection(syncCorrection(settings));
                     });
    ui::Navigator* navigator = services.navigator;
    navigator->registerPage(QStringLiteral("group"), QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Group/GroupPage.qml")));

    // Another server may or may not have the playback-rate extension, and
    // another user other rights. Signed out: nobody's rooms.
    if (services.account) {
      services.account->scope().add(
          QStringLiteral("group"), account::UserScope::Group, &rooms,
          [&group] {
            group.checkRateSupport();
            group.checkAccess();
          },
          [&group, &rooms] {
            rooms.clear();
            group.setAccess({});
          });
    }

    // The list waits while the server cannot be reached.
    if (services.libraryUi != nullptr) {
      ui::LibraryUi* libraryUi = services.libraryUi;
      rooms.setOnline(libraryUi->online());
      QObject::connect(libraryUi, &ui::LibraryUi::onlineChanged, &rooms,
                       [&rooms, libraryUi] { rooms.setOnline(libraryUi->online()); });
    }

    // SyncPlayAccess (brief 3.9): None closes the route everywhere (the
    // sidebar, Ctrl+K, a command from another start, the phone); JoinGroups
    // keeps the rooms without Create. Rooms are made and joined on that
    // page only; in one, the ordinary Play plays for the room.
    const auto applyAccess = [&group, navigator] {
      navigator->setRouteClosed(QStringLiteral("group"), !group.canJoin());
    };
    // The room's item opens: the player shows it, as in Web, whoever started
    // it. Not over the picture-in-picture window, which already shows it.
    QObject::connect(&group, &session::GroupModel::itemOpening, &group, [&services, navigator] {
      if (services.playerModel != nullptr && services.playerModel->pip()) return;
      if (navigator->currentRoute() == QLatin1String("player")) return;
      qCInfo(lcGroupInstall) << "The room's item opens: showing the player";
      navigator->navigate(QStringLiteral("player"));
    });
    QObject::connect(&group, &session::GroupModel::accessChanged, &group, applyAccess);
    QObject::connect(&group, &session::GroupModel::changed, &group, applyAccess);
    applyAccess();
  }

  void installRoomBar(QQmlEngine& engine) {
    auto* app = qobject_cast<QQmlApplicationEngine*>(&engine);
    if (app == nullptr || app->rootObjects().isEmpty()) return;
    QObject* shell = app->rootObjects().first()->findChild<QObject*>(QStringLiteral("shell"));
    if (shell == nullptr) return;
    auto* slot = shell->property("miniPlayerSlot").value<QQuickItem*>();
    if (slot == nullptr) return;
    QQmlComponent component(&engine, QUrl(QStringLiteral("qrc:/qt/qml/Jfd/Ui/Group/RoomBar.qml")));
    auto* bar = qobject_cast<QQuickItem*>(component.create());
    if (bar == nullptr) {
      qCWarning(lcGroupInstall) << "The room bar did not load:" << component.errorString();
      return;
    }
    bar->setParent(slot);
    bar->setParentItem(slot);
  }

  void uninstallGroup(AppServices& services) {
    ui::RoomsSession::setInstance(nullptr);
    ui::GroupSession::setInstance(nullptr);
    services.rooms.reset();
    services.group.reset();
  }

} // namespace jfd::desktop
