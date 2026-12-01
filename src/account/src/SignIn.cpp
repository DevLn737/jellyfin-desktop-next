#include <jfd/account/SignIn.h>

#include <jfd/api/JellyfinClient.h>
#include <jfd/api/ServerDiscovery.h>
#include <jfd/platform/AsyncCredentialStore.h>

#include <QPointer>
#include <QVariantMap>

namespace jfd::account {

  SignIn::SignIn(api::JellyfinClient& client, ServerStore& servers,
                 platform::AsyncCredentialStore& tokens, QObject* parent)
      : QObject(parent), m_client(client), m_servers(servers), m_tokens(tokens),
        m_discovery(new api::ServerDiscovery(this)) {
    m_poll.setInterval(3000);
    connect(&m_poll, &QTimer::timeout, this, &SignIn::pollQuickConnect);
    connect(m_discovery, &api::ServerDiscovery::serverFound, this, &SignIn::discoveredChanged);
    connect(m_discovery, &api::ServerDiscovery::finished, this, &SignIn::discoveringChanged);
    connect(&m_client, &api::JellyfinClient::sessionExpired, this, &SignIn::onSessionExpired);
  }

  SignIn::~SignIn() = default;

  bool SignIn::busy() const {
    return m_step == Step::CheckingServer || m_step == Step::SigningIn ||
           m_step == Step::Restoring;
  }

  bool SignIn::discovering() const {
    return m_discovery->isRunning();
  }

  QVariantList SignIn::discoveredServers() const {
    QVariantList out;
    for (const api::DiscoveredServer& s : m_discovery->servers())
      out.append(QVariantMap{{QStringLiteral("id"), s.id},
                             {QStringLiteral("name"), s.name},
                             {QStringLiteral("address"), s.address.toString()}});
    return out;
  }

  QVariantList SignIn::savedServers() const {
    QVariantList out;
    for (const SavedServer& s : m_servers.servers())
      out.append(QVariantMap{{QStringLiteral("id"), s.id},
                             {QStringLiteral("name"), s.name},
                             {QStringLiteral("address"), s.url.toString()},
                             {QStringLiteral("userName"), s.userName}});
    return out;
  }

  void SignIn::setStep(Step step) {
    if (m_step == step) return;
    m_step = step;
    Q_EMIT stepChanged();
  }

  void SignIn::setTokenSaved(bool saved) {
    if (m_tokenSaved == saved) return;
    m_tokenSaved = saved;
    Q_EMIT tokenSavedChanged();
  }

  void SignIn::setError(const QString& text) {
    if (m_errorText == text) return;
    m_errorText = text;
    Q_EMIT errorTextChanged();
  }

  QString SignIn::describe(const api::ApiError& error) const {
    using Kind = api::ApiError::Kind;
    switch (error.kind) {
    case Kind::Network:
      return tr("The server cannot be reached. Check the address and the network.");
    case Kind::Timeout:
      return tr("The server did not answer in time.");
    case Kind::Unsupported:
      if (error.problemCode == QLatin1String("ServerTooOld"))
        return tr("This server is too old: %1").arg(error.message);
      return error.message;
    case Kind::InvalidResponse:
      return tr("This address does not answer like a Jellyfin server.");
    case Kind::Http:
      if (error.httpStatus == 401) return tr("Wrong user name or password.");
      if (error.httpStatus == 403) return tr("This user is not allowed to sign in.");
      return tr("The server refused the request (%1).").arg(error.message);
    case Kind::Canceled:
      return {};
    }
    return error.message;
  }

  // --- Server choice ---------------------------------------------------------

  void SignIn::discover() {
    m_discovery->start();
    Q_EMIT discoveredChanged();
    Q_EMIT discoveringChanged();
  }

  void SignIn::connectToServer(const QString& address) {
    const auto url = api::JellyfinClient::normalizeServerUrl(address);
    if (!url) {
      setError(tr("This is not a server address."));
      return;
    }
    checkServer(*url, {});
  }

  void SignIn::chooseSavedServer(const QString& serverId) {
    const auto saved = m_servers.server(serverId);
    if (!saved) return;
    m_servers.setActive(serverId);
    Q_EMIT savedChanged();
    if (!saved->userId.isEmpty() && restoreSaved(true)) return;
    checkServer(saved->url, saved->userName);
  }

  void SignIn::forgetServer(const QString& serverId) {
    const auto saved = m_servers.server(serverId);
    if (!saved) return;
    if (!saved->userId.isEmpty())
      m_tokens.remove(platform::accessTokenKey(saved->id, saved->userId));
    m_servers.remove(serverId);
    Q_EMIT savedChanged();
  }

  void SignIn::checkServer(const QUrl& url, const QString& preferredUserName) {
    const quint64 attempt = ++m_attempt;
    m_poll.stop();
    setError({});
    m_client.clearSession();
    m_client.setServerUrl(url);
    m_server = SavedServer{};
    m_server.url = url;
    m_userName = preferredUserName;
    if (!m_publicUsers.isEmpty()) {
      m_publicUsers.clear();
      Q_EMIT publicUsersChanged();
    }
    Q_EMIT serverChanged();
    setStep(Step::CheckingServer);
    m_client.publicServerInfo(this, [this, attempt](api::Result<api::PublicServerInfo> info) {
      if (attempt != m_attempt) return;
      if (!info) {
        setError(describe(info.error()));
        setStep(Step::ChooseServer);
        return;
      }
      m_server.id = info->id;
      m_server.name = info->name;
      // Not waited for: without them the form is the same, with a name field.
      m_client.publicUsers(this, [this, attempt](api::Result<QList<api::UserInfo>> users) {
        if (attempt != m_attempt || !users) return;
        QVariantList list;
        for (const api::UserInfo& user : *users)
          list.append(QVariantMap{{QStringLiteral("id"), user.id},
                                  {QStringLiteral("name"), user.name},
                                  {QStringLiteral("hasPassword"), user.hasPassword}});
        if (list == m_publicUsers) return;
        m_publicUsers = list;
        Q_EMIT publicUsersChanged();
      });
      m_client.quickConnectEnabled(this, [this, attempt](api::Result<bool> enabled) {
        if (attempt != m_attempt) return;
        m_quickConnect = enabled.ok() && enabled.value();
        Q_EMIT serverChanged();
        setStep(Step::Credentials);
      });
    });
  }

  void SignIn::back() {
    ++m_attempt;
    m_poll.stop();
    m_client.clearSession();
    setError({});
    setStep(Step::ChooseServer);
  }

  // --- Sign-in ---------------------------------------------------------------

  void SignIn::signIn(const QString& userName, const QString& password) {
    if (m_step != Step::Credentials) return;
    if (userName.trimmed().isEmpty()) {
      setError(tr("Enter a user name."));
      return;
    }
    const quint64 attempt = ++m_attempt;
    setError({});
    // The form comes back with this name if the password is wrong
    // (userName is notified with the step).
    m_userName = userName.trimmed();
    setStep(Step::SigningIn);
    m_client.signIn(m_userName, password, this,
                    [this, attempt](api::Result<api::AuthenticationResult> result) {
                      if (attempt != m_attempt) return;
                      if (!result) {
                        setError(describe(result.error()));
                        setStep(Step::Credentials);
                        return;
                      }
                      finishSignIn(result.value());
                    });
  }

  void SignIn::startQuickConnect() {
    if (m_step != Step::Credentials || !m_quickConnect) return;
    const quint64 attempt = ++m_attempt;
    setError({});
    setStep(Step::QuickConnect);
    m_client.quickConnectInitiate(this, [this, attempt](api::Result<api::QuickConnectState> state) {
      if (attempt != m_attempt) return;
      if (!state) {
        setError(describe(state.error()));
        setStep(Step::Credentials);
        return;
      }
      m_quickConnectSecret = state->secret;
      m_quickConnectCode = state->code;
      Q_EMIT quickConnectCodeChanged();
      m_poll.start();
    });
  }

  void SignIn::pollQuickConnect() {
    const quint64 attempt = m_attempt;
    m_client.quickConnectState(
        m_quickConnectSecret, this, [this, attempt](api::Result<api::QuickConnectState> state) {
          if (attempt != m_attempt || m_step != Step::QuickConnect) return;
          if (!state) {
            // The code expired or the server stopped it.
            m_poll.stop();
            setError(describe(state.error()));
            setStep(Step::Credentials);
            return;
          }
          if (!state->authenticated) return;
          m_poll.stop();
          setStep(Step::SigningIn);
          m_client.quickConnectSignIn(
              m_quickConnectSecret, this,
              [this, attempt](api::Result<api::AuthenticationResult> result) {
                if (attempt != m_attempt) return;
                if (!result) {
                  setError(describe(result.error()));
                  setStep(Step::Credentials);
                  return;
                }
                finishSignIn(result.value());
              });
        });
  }

  void SignIn::cancelQuickConnect() {
    if (m_step != Step::QuickConnect) return;
    ++m_attempt;
    m_poll.stop();
    m_quickConnectCode.clear();
    Q_EMIT quickConnectCodeChanged();
    setStep(Step::Credentials);
  }

  void SignIn::finishSignIn(const api::AuthenticationResult& result) {
    if (!result.serverId.isEmpty()) m_server.id = result.serverId;
    m_server.userId = result.user.id;
    m_server.userName = result.user.name;
    m_server.lastUsed = QDateTime::currentDateTimeUtc();
    // One user per server: the token of the one signed in before (kept when
    // their session expired) goes.
    if (const auto previous = m_servers.server(m_server.id);
        previous && !previous->userId.isEmpty() && previous->userId != m_server.userId)
      m_tokens.remove(platform::accessTokenKey(previous->id, previous->userId));
    m_servers.save(m_server);
    // Signed in at once; whether the token will be there at the next start
    // is known when the store answers.
    setTokenSaved(false);
    const quint64 attempt = m_attempt;
    m_tokens.write(platform::accessTokenKey(m_server.id, m_server.userId), result.accessToken,
                   this, [this, attempt](platform::CredentialStore::Status status) {
                     if (attempt != m_attempt) return;
                     setTokenSaved(status == platform::CredentialStore::Status::Ok);
                   });
    m_userName = result.user.name;
    m_quickConnectCode.clear();
    Q_EMIT quickConnectCodeChanged();
    Q_EMIT savedChanged();
    Q_EMIT serverChanged();
    setStep(Step::SignedIn);
    Q_EMIT signedIn();
  }

  bool SignIn::restore() {
    return restoreSaved(false);
  }

  bool SignIn::restoreSaved(bool toCredentials) {
    const auto saved = m_servers.active();
    if (!saved || saved->userId.isEmpty()) return false;
    const quint64 attempt = ++m_attempt;
    m_poll.stop();
    const Step before = m_step;
    setError({});
    setStep(Step::Restoring);
    m_tokens.read(
        platform::accessTokenKey(saved->id, saved->userId), this,
        [this, attempt, saved = *saved, before,
         toCredentials](platform::CredentialStore::ReadResult token) {
          // Something else was chosen meanwhile.
          if (attempt != m_attempt || m_step != Step::Restoring) return;
          if (token.status != platform::CredentialStore::Status::Ok || token.secret.isEmpty()) {
            if (toCredentials) {
              checkServer(saved.url, saved.userName);
            } else {
              // Back to the form it came from; the server choice otherwise
              // (start-up, as without a saved sign-in).
              setStep(before == Step::Credentials ? Step::Credentials : Step::ChooseServer);
            }
            return;
          }
          m_server = saved;
          m_userName = saved.userName;
          setTokenSaved(true);
          m_client.setServerUrl(saved.url);
          m_client.setSession(token.secret, saved.userId);
          Q_EMIT serverChanged();
          setStep(Step::SignedIn);
          Q_EMIT signedIn();
          // Checked after the fact: a rejected token brings the login back
          // through sessionExpired.
          m_client.currentUser(this, [this, attempt](api::Result<api::UserInfo> user) {
            if (attempt != m_attempt || !user) return;
            if (user->name != m_userName) {
              m_userName = user->name;
              m_server.userName = user->name;
              m_servers.save(m_server);
              Q_EMIT stepChanged();
            }
          });
          m_servers.setActive(saved.id);
        });
    return true;
  }

  void SignIn::authorizeDevice(const QString& code) {
    const QString digits = code.trimmed().remove(QLatin1Char(' '));
    if (digits.isEmpty()) return;
    if (m_step != Step::SignedIn) {
      Q_EMIT deviceAuthorized(false, tr("Sign in first."));
      return;
    }
    m_client.quickConnectAuthorize(digits, this, [this](api::Result<api::Empty> result) {
      if (result) {
        Q_EMIT deviceAuthorized(true, tr("Done. The other device is signing in."));
        return;
      }
      const api::ApiError& error = result.error();
      if (error.kind == api::ApiError::Kind::Canceled) return;
      QString message;
      if (error.kind == api::ApiError::Kind::Http && error.httpStatus == 404)
        message = tr("No device is waiting with this code. Check the code, or start Quick Connect on the device again.");
      else if (error.kind == api::ApiError::Kind::Http && error.httpStatus == 401)
        message = tr("Quick Connect is turned off on this server. An administrator can turn it on in the dashboard.");
      else
        message = describe(error);
      Q_EMIT deviceAuthorized(false, message);
    });
  }

  void SignIn::signOut() {
    if (m_step != Step::SignedIn) return;
    ++m_attempt;
    const SavedServer server = m_server;
    m_tokens.remove(platform::accessTokenKey(server.id, server.userId));
    m_servers.clearUser(server.id);
    m_server.userId.clear();
    // The playing item's Stopped report and the group leave go out with the
    // token first; the server is asked to revoke it once they are answered,
    // so they are not refused as coming from a signed-out session.
    const QString token = m_client.accessToken();
    QPointer<api::JellyfinClient> client(&m_client);
    auto revoke = [client, token] {
      if (client) client->revokeToken(token);
    };
    if (m_beforeSignOut) m_beforeSignOut(revoke);
    else revoke();
    // Requests already sent keep their token; nothing after this uses it,
    // and a sign-in made before Logout is answered is not undone by it.
    m_client.clearSession();
    Q_EMIT savedChanged();
    setStep(Step::Credentials);
    Q_EMIT signedOut();
  }

  void SignIn::onSessionExpired() {
    if (m_step != Step::SignedIn) return;
    ++m_attempt;
    // The saved token and user stay: choosing the server again (or the next
    // start) tries the token once more, and the next sign-in replaces it.
    m_server.userId.clear();
    setError(tr("The session has ended. Sign in again."));
    // The same server; Quick Connect may have been turned off meanwhile.
    m_client.quickConnectEnabled(this, [this](api::Result<bool> enabled) {
      m_quickConnect = enabled.ok() && enabled.value();
      Q_EMIT serverChanged();
    });
    setStep(Step::Credentials);
    Q_EMIT signedOut();
  }

} // namespace jfd::account
