#include <jfd/session/SessionRuntime.h>

#include <jfd/api/JellyfinClient.h>
#include <jfd/api/SessionSocket.h>

#include <QJsonDocument>
#include <QLoggingCategory>

#include <chrono>
#include <memory>
#include <utility>
#include <variant>

namespace jfd::session {

  namespace {
    // Session messages as they arrive, for tracing a group session.
    Q_LOGGING_CATEGORY(lcWire, "jfd.session.wire", QtWarningMsg)
    Q_LOGGING_CATEGORY(lcRuntime, "jfd.session.runtime")
  } // namespace

  SessionRuntime::SessionRuntime(api::JellyfinClient& client, api::SessionSocket& socket,
                                 const BackendFactory& makeBackend, Settings settings,
                                 QObject* parent)
      : QObject(parent), m_client(client), m_socket(socket) {
    m_queue = new InputQueue([this](core::SessionInput input) { m_session->post(std::move(input)); }, this);
    const Post post = [queue = m_queue](core::SessionInput input) { queue->post(std::move(input)); };
    m_timers = new QtTimers(m_clock, [post](core::TimerFired fired) { post(fired); }, this);
    m_transport = new ApiTransport(client, this);
    const auto schedule = [this](core::WallTicks delay, std::function<void()> task) {
      QTimer::singleShot(std::chrono::duration_cast<std::chrono::milliseconds>(delay), this,
                         std::move(task));
    };
    m_group = std::make_unique<syncplay::GroupClient>(*m_transport, m_clock, post, schedule);
    m_backend = makeBackend(m_clock, post);
    m_session = std::make_unique<core::PlaybackSession>(
        core::SessionPorts{*m_backend, m_clock, *m_timers, *m_group, m_hub}, settings.session);
    m_session->setJournal(&m_journal);
    m_hub.snapshotChanged(m_session->snapshot());
    m_launcher = new PlaybackLauncher(client, std::move(settings.deviceProfile), post, this);
    m_notices = m_hub.subscribe({}, [this](const core::SessionNotice& notice) { onNotice(notice); });
    // The group waits for our Ready on its item: one we cannot open would
    // keep everyone waiting, so we leave (GroupModel says why).
    connect(m_launcher, &PlaybackLauncher::openFailed, this,
            [this](const PlaybackLauncher::Request& request, const QString& message) {
              // A reopen after a stream error that cannot be resolved ends
              // the waiting (the session ignores any other).
              this->post(core::intent::OpenFailed{core::ItemId(request.itemId.toStdString()),
                                            message.toStdString()});
              const auto& group = m_session->snapshot().group;
              if (request.playlistItem.isEmpty() || !group || group->playlistItem != request.playlistItem) return;
              m_group->leaveGroup();
            });

    // The socket hands over the Data objects; the group client parses whole
    // session messages, as they arrive on the wire.
    connect(&socket, &api::SessionSocket::syncPlayCommand, this,
            [this](const QJsonObject& data) { deliver("SyncPlayCommand", data); });
    connect(&socket, &api::SessionSocket::syncPlayGroupUpdate, this,
            [this](const QJsonObject& data) { deliver("SyncPlayGroupUpdate", data); });
    connect(&socket, &api::SessionSocket::ready, this, &SessionRuntime::onSocketReady);
    connect(&socket, &api::SessionSocket::disconnected, this, [this] {
      m_timePoll.stop();
      m_group->onConnectionLost();
    });

    m_sleep = new SleepDetector(this);
    connect(m_sleep, &SleepDetector::resumed, this, [this] { resumeAfterSleep(); });

    m_timePoll.setSingleShot(true);
    connect(&m_timePoll, &QTimer::timeout, this, &SessionRuntime::pollTime);
    if (socket.state() == api::SessionSocket::State::Ready) pollTime();
  }

  SessionRuntime::~SessionRuntime() {
    m_notices.reset();
    // Timers and replies must not reach a session that is gone.
    m_launcher->cancel();
    delete m_timers;
    m_timers = nullptr;
  }

  void SessionRuntime::deliver(const char* messageType, const QJsonObject& data) {
    QJsonObject message;
    message.insert(QStringLiteral("MessageType"), QLatin1String(messageType));
    message.insert(QStringLiteral("Data"), data);
    const QByteArray wire = QJsonDocument(message).toJson(QJsonDocument::Compact);
    qCDebug(lcWire).noquote() << "<=" << wire;
    m_group->onMessage(wire.toStdString());
  }

  void SessionRuntime::onSocketReady(quint64 generation) {
    // A later generation is a reconnect: the server dropped our membership
    // with the old session, and capabilities were reported again.
    if (generation > 1) m_group->onConnectionRestored();
    pollTime();
  }

  void SessionRuntime::resumeAfterSleep() {
    if (m_socket.state() == api::SessionSocket::State::Stopped) return;
    m_timePoll.stop();
    m_group->onConnectionLost();
    m_client.dropConnections();
    // stop() does not report a disconnect; the next ready() is a later
    // generation, which rejoins the group.
    m_socket.stop();
    m_socket.start();
  }

  void SessionRuntime::pollTime() {
    m_group->pollTime();
    m_timePoll.start(std::chrono::duration_cast<std::chrono::milliseconds>(m_group->nextPollDelay()));
  }

  void SessionRuntime::onNotice(const core::SessionNotice& notice) {
    if (const auto* requested = std::get_if<core::notice::GroupItemRequested>(&notice)) {
      PlaybackLauncher::Request request;
      request.itemId = QString::fromStdString(requested->item.value());
      request.startTicks = requested->position.ticks();
      request.playlistItem = requested->playlistItem;
      request.startPaused = true;
      m_launcher->open(request);
    } else if (const auto* reopen = std::get_if<core::notice::StreamReopenNeeded>(&notice)) {
      // A new stream from the requested position, for the same occurrence.
      const auto& current = m_session->snapshot();
      if (current.item.isEmpty()) return;
      PlaybackLauncher::Request request;
      request.itemId = QString::fromStdString(current.item.value());
      request.mediaSourceId = QString::fromStdString(current.mediaSource.value());
      request.startTicks = reopen->position.ticks();
      if (current.group) request.playlistItem = current.group->playlistItem;
      request.startPaused = current.phase == core::PlaybackPhase::Paused;
      m_launcher->open(request);
    } else if (const auto* step = std::get_if<core::notice::QueueStepRequested>(&notice)) {
      Q_EMIT queueStepRequested(step->forward);
    } else if (const auto* failed = std::get_if<core::notice::ReopenAfterError>(&notice)) {
      // The same item and version where it stopped, with a fresh
      // PlaybackInfo: a transcode the server dropped starts anew.
      qCInfo(lcRuntime) << "the stream failed; reopening" << QString::fromStdString(failed->item.value())
                        << "at" << failed->position.seconds() << "s";
      PlaybackLauncher::Request request;
      request.itemId = QString::fromStdString(failed->item.value());
      request.mediaSourceId = QString::fromStdString(failed->mediaSource.value());
      request.startTicks = failed->position.ticks();
      request.playlistItem = failed->playlistItem;
      request.startPaused = failed->startPaused;
      m_launcher->open(request);
    } else if (std::holds_alternative<core::notice::GroupItemFailed>(notice)) {
      // Everyone else would wait for our Ready (GroupModel says why).
      qCWarning(lcRuntime) << "the group's item cannot be played here; leaving the group";
      m_group->leaveGroup();
    }
  }

  void SessionRuntime::play(const QString& itemId, std::int64_t startTicks, const QString& mediaSourceId) {
    PlaybackLauncher::Request request;
    request.itemId = itemId;
    request.startTicks = startTicks;
    request.mediaSourceId = mediaSourceId;
    m_launcher->open(request);
  }

  void SessionRuntime::createGroup(const QString& name) { m_group->createGroup(name.toStdString()); }

  void SessionRuntime::joinGroup(const QString& groupId) {
    m_group->joinGroup(core::GroupId(groupId.toStdString()));
  }

  void SessionRuntime::leaveGroup() { m_group->leaveGroup(); }

  void SessionRuntime::leaveBeforeExit(std::function<void()> done, int timeoutMs) {
    auto once = std::make_shared<std::function<void()>>(std::move(done));
    const auto finish = [once] {
      if (!*once) return;
      auto callback = std::move(*once);
      *once = nullptr;
      callback();
    };
    if (!m_group->isInGroup()) {
      finish();
      return;
    }
    m_client.rawRequest(api::JellyfinClient::Method::Post, QStringLiteral("/SyncPlay/Leave"), {}, this,
                        [finish](int, QByteArray) { finish(); });
    QTimer::singleShot(timeoutMs, this, finish);
  }

} // namespace jfd::session
