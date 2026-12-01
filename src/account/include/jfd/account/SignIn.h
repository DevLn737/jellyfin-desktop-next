#pragma once

#include <jfd/api/Models.h>
#include <jfd/account/ServerStore.h>

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>

#include <functional>

namespace jfd::api {
  class JellyfinClient;
  class ServerDiscovery;
} // namespace jfd::api

namespace jfd::platform {
  class AsyncCredentialStore;
}

namespace jfd::account {

  // The way into a server, for the login screen:
  //
  //   ChooseServer  servers found on the network, saved servers, an address
  //   CheckingServer  the server's version and whether Quick Connect is on
  //   Credentials  user name and password, or Quick Connect
  //   SigningIn / QuickConnect  waiting for the server
  //   Restoring  reading the saved token (restore())
  //   SignedIn
  //
  // A successful sign-in stores the token in the system credential store and
  // the server in ServerStore; restore() signs in with them at start-up. The
  // store is never waited for on this thread: its answers come back later
  // (AsyncCredentialStore), so a slow keyring or its unlock prompt does not
  // stop the window. When
  // the server later rejects the token, the screen goes back to Credentials
  // for the same server. The saved token is removed only by signOut() or
  // replaced by the next successful sign-in, never because of a 401: a proxy
  // in front of the server may refuse a request while the token still works.
  class SignIn : public QObject {
    Q_OBJECT
    Q_PROPERTY(Step step READ step NOTIFY stepChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stepChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorTextChanged)
    Q_PROPERTY(QString serverName READ serverName NOTIFY serverChanged)
    Q_PROPERTY(QString serverAddress READ serverAddress NOTIFY serverChanged)
    Q_PROPERTY(bool quickConnectAvailable READ quickConnectAvailable NOTIFY serverChanged)
    Q_PROPERTY(QString quickConnectCode READ quickConnectCode NOTIFY quickConnectCodeChanged)
    Q_PROPERTY(QString userName READ userName NOTIFY stepChanged)
    // The users the server shows on its sign-in screen: { id, name,
    // hasPassword }; empty when it hides them or cannot say.
    Q_PROPERTY(QVariantList publicUsers READ publicUsers NOTIFY publicUsersChanged)
    // False when the system has no credential store: the next start asks
    // for the password again. Known a moment after the sign-in, once the
    // store has answered.
    Q_PROPERTY(bool tokenSaved READ tokenSaved NOTIFY tokenSavedChanged)
    Q_PROPERTY(bool discovering READ discovering NOTIFY discoveringChanged)
    // [{id, name, address}]
    Q_PROPERTY(QVariantList discoveredServers READ discoveredServers NOTIFY discoveredChanged)
    // [{id, name, address, userName}]
    Q_PROPERTY(QVariantList savedServers READ savedServers NOTIFY savedChanged)

  public:
    enum class Step {
      ChooseServer,
      CheckingServer,
      Credentials,
      SigningIn,
      QuickConnect,
      SignedIn,
      Restoring
    };
    Q_ENUM(Step)

    SignIn(api::JellyfinClient& client, ServerStore& servers,
           platform::AsyncCredentialStore& tokens, QObject* parent = nullptr);
    ~SignIn() override;

    Step step() const { return m_step; }
    bool busy() const;
    QString errorText() const { return m_errorText; }
    QString serverName() const { return m_server.name; }
    // The server's own id (System/Info), for what is kept per server.
    QString serverId() const { return m_server.id; }
    QString serverAddress() const { return m_server.url.toString(); }
    bool quickConnectAvailable() const { return m_quickConnect; }
    QString quickConnectCode() const { return m_quickConnectCode; }
    QString userName() const { return m_userName; }
    QVariantList publicUsers() const { return m_publicUsers; }
    bool tokenSaved() const { return m_tokenSaved; }
    bool discovering() const;
    QVariantList discoveredServers() const;
    QVariantList savedServers() const;

    void setQuickConnectPollMs(int ms) { m_poll.setInterval(ms); }
    api::ServerDiscovery& discovery() { return *m_discovery; }

    // Signs in with the active saved server and its stored token. Returns
    // false (and stays where it was) when no user is saved for it. Otherwise
    // the step is Restoring until the store has answered: then SignedIn, or
    // ChooseServer when no token was found. A server that cannot be reached
    // still counts as signed in: the screens show the error and retry, as
    // they would after a dropped connection.
    Q_INVOKABLE bool restore();
    Q_INVOKABLE void discover();
    // A typed address or one from the lists.
    Q_INVOKABLE void connectToServer(const QString& address);
    Q_INVOKABLE void chooseSavedServer(const QString& serverId);
    Q_INVOKABLE void forgetServer(const QString& serverId);
    Q_INVOKABLE void signIn(const QString& userName, const QString& password);
    Q_INVOKABLE void startQuickConnect();
    Q_INVOKABLE void cancelQuickConnect();
    // From Credentials back to the server choice.
    Q_INVOKABLE void back();
    // Revokes the token on the server and here; the server stays in the list.
    // The local session ends at once; the server is told after the reports
    // of what is playing (setBeforeSignOut) are answered.
    Q_INVOKABLE void signOut();

    // Signs in another device (a TV or phone showing a Quick Connect code)
    // as this user. Answers with deviceAuthorized.
    Q_INVOKABLE void authorizeDevice(const QString& code);

    // Runs at sign-out while the token is still current: sends what has to
    // reach the server as this user (Stopped reports, leaving the group) and
    // calls done once they are answered or given up. Logout waits for it.
    using BeforeSignOut = std::function<void(std::function<void()> done)>;
    void setBeforeSignOut(BeforeSignOut before) { m_beforeSignOut = std::move(before); }

  Q_SIGNALS:
    void stepChanged();
    void publicUsersChanged();
    void errorTextChanged();
    void serverChanged();
    void quickConnectCodeChanged();
    void discoveringChanged();
    void discoveredChanged();
    void savedChanged();
    void tokenSavedChanged();
    void signedIn();
    void signedOut();
    // authorizeDevice's answer: done, or why not (translated).
    void deviceAuthorized(bool ok, const QString& message);

  private:
    void setStep(Step step);
    // toCredentials: without a stored token, the password form of the saved
    // server follows instead of the server choice.
    bool restoreSaved(bool toCredentials);
    void setTokenSaved(bool saved);
    void setError(const QString& text);
    void checkServer(const QUrl& url, const QString& preferredUserName);
    void finishSignIn(const api::AuthenticationResult& result);
    void pollQuickConnect();
    void onSessionExpired();
    QString describe(const api::ApiError& error) const;

    api::JellyfinClient& m_client;
    ServerStore& m_servers;
    platform::AsyncCredentialStore& m_tokens;
    api::ServerDiscovery* m_discovery = nullptr;
    Step m_step = Step::ChooseServer;
    QString m_errorText;
    SavedServer m_server;
    bool m_quickConnect = false;
    QVariantList m_publicUsers;
    QString m_quickConnectSecret;
    QString m_quickConnectCode;
    QTimer m_poll;
    QString m_userName;
    bool m_tokenSaved = false;
    quint64 m_attempt = 0;
    BeforeSignOut m_beforeSignOut;
  };

} // namespace jfd::account
