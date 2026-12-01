#include "AppServices.h"

#include <jfd/account/SignIn.h>
#include <jfd/api/JellyfinClient.h>
#include <jfd/api/SessionSocket.h>
#include <jfd/session/GroupModel.h>

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>

namespace jfd::desktop {

  namespace {
    Q_LOGGING_CATEGORY(lcNotices, "jfd.app.notices")

    void toast(QQuickWindow* window, const QString& text) {
      if (window == nullptr) return;
      QObject* shell = window->findChild<QQuickItem*>(QStringLiteral("shell"));
      if (shell != nullptr) QMetaObject::invokeMethod(shell, "showMessage", Q_ARG(QVariant, QVariant(text)));
    }

    // The server's ids come with or without dashes, in either case.
    QString plainId(QString id) { return id.remove(QLatin1Char('-')).toLower(); }
  } // namespace

  void startServerNotices(AppServices& services, QQuickWindow& window) {
    if (services.socket == nullptr) return;
    QPointer<QQuickWindow> shown(&window);

    // Before the connection drops: say why, instead of a bare "No connection".
    QObject::connect(services.socket, &api::SessionSocket::serverGoingDown, &window, [shown](bool restarting) {
      toast(shown.data(), restarting
                              ? QCoreApplication::translate("ServerNotices", "The server is restarting. Reconnecting when it is back…")
                              : QCoreApplication::translate("ServerNotices", "The server is shutting down."));
    });

    // Rooms allowed or not in the dashboard: applies at once.
    QObject::connect(services.socket, &api::SessionSocket::userUpdated, &window, [&services](const api::UserInfo& user) {
      if (services.group) services.group->setAccess(user.syncPlayAccess);
    });

    // This user was deleted on the server: sign out (the token no longer works).
    QObject::connect(services.socket, &api::SessionSocket::userDeleted, &window, [&services, shown](const QString& id) {
      if (services.signIn == nullptr || services.client == nullptr) return;
      if (plainId(id) != plainId(services.client->userId())) return;
      qCInfo(lcNotices) << "The user was deleted on the server; signing out";
      services.signIn->signOut();
      toast(shown.data(), QCoreApplication::translate("ServerNotices", "Your account was removed from the server."));
    });
  }

} // namespace jfd::desktop
