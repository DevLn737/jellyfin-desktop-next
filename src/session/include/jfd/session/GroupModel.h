#pragma once

#include <jfd/api/Models.h>
#include <jfd/session/SessionHub.h>

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <memory>
#include <optional>

namespace jfd::api {
  class JellyfinClient;
  class SessionSocket;
  class SyncPlayApi;
} // namespace jfd::api

namespace jfd::session {

  class SessionRuntime;

  // Watching together, for the group screen and the group OSD in the
  // player: the server's groups, creating, joining and leaving one, the
  // group's speed and queue, and how well we keep up. Everything that plays
  // goes through the session runtime; this model only asks the server and
  // reads the session's snapshots.
  //
  // notice() reports what the group did (someone joined, the group paused,
  // jumped or changed speed, a speed was refused) as one line for a toast.
  class GroupModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool inGroup READ inGroup NOTIFY changed)
    // False while our connection to the group is lost (we rejoin on our own).
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(QString groupId READ groupId NOTIFY changed)
    Q_PROPERTY(QString groupName READ groupName NOTIFY changed)
    // "idle", "waiting", "paused", "playing".
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // User names, one per session.
    Q_PROPERTY(QStringList participants READ participants NOTIFY changed)
    // False after leaving the room's playback (Back from the player) while
    // staying in the room; the room plays on without us.
    Q_PROPERTY(bool watching READ watching NOTIFY changed)
    // Away from the playback while the room has something on: Return to
    // the playback is offered.
    Q_PROPERTY(bool canReturn READ canReturn NOTIFY changed)
    Q_PROPERTY(double rate READ rate NOTIFY changed)
    // Whether the server has the playback-rate extension; speed controls
    // are hidden when it does not.
    Q_PROPERTY(bool rateSupported READ rateSupported NOTIFY rateSupportedChanged)
    // How far behind the group we are (negative: ahead), while playing.
    Q_PROPERTY(bool hasDrift READ hasDrift NOTIFY changed)
    Q_PROPERTY(int driftMs READ driftMs NOTIFY changed)
    // "", "speed" or "skip": how we are catching up right now.
    Q_PROPERTY(QString correction READ correction NOTIFY changed)
    // Our round trip to the server in ms, -1 until measured. Stock
    // Jellyfin does not share the other members' (GroupInfoDto and the group
    // updates carry user names only); see members for the plugin's.
    Q_PROPERTY(int pingMs READ pingMs NOTIFY changed)
    // The members with where each is and their ping, from the server's Room
    // Members plugin (stock Jellyfin shares neither):
    // [{name, device, self, pingMs, buffering, paused, hasPosition,
    //   positionMs, positionText, hasOffset, offsetMs}], offsetMs being how
    // far ahead of us the member is. Empty without the plugin or a group;
    // refreshed every second while in a group.
    Q_PROPERTY(QVariantList members READ members NOTIFY membersChanged)
    // The server has the plugin (known after the first answer in a group).
    Q_PROPERTY(bool membersSupported READ membersSupported NOTIFY membersChanged)
    // The group's queue: [{playlistItemId, itemId, name, imageUrl, current}];
    // imageUrl is the poster's server URL (an episode's is its series'),
    // empty until the item is read or when it has none.
    Q_PROPERTY(QVariantList queue READ queue NOTIFY queueChanged)
    // The user's SyncPlayAccess policy: "CreateAndJoinGroups", "JoinGroups"
    // or "None"; "" until the server said (everything is offered then, and
    // the server still decides). The list of the server's groups lives in
    // RoomsModel.
    Q_PROPERTY(QString access READ access NOTIFY accessChanged)
    Q_PROPERTY(bool canJoin READ canJoin NOTIFY accessChanged)
    Q_PROPERTY(bool canCreate READ canCreate NOTIFY accessChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorTextChanged)

  public:
    GroupModel(SessionRuntime& runtime, api::JellyfinClient& client, api::SessionSocket& socket,
               QObject* parent = nullptr);
    ~GroupModel() override;

    bool inGroup() const { return m_group.has_value(); }
    bool connected() const { return m_group && m_group->connected; }
    QString groupId() const;
    QString groupName() const;
    QString state() const;
    QStringList participants() const;
    bool watching() const { return !m_group || m_group->watching; }
    bool canReturn() const;
    double rate() const;
    bool rateSupported() const { return m_rateSupported; }
    bool hasDrift() const { return m_group && m_group->driftMilliseconds.has_value(); }
    int driftMs() const;
    QString correction() const;
    int pingMs() const;
    QVariantList members() const;
    bool membersSupported() const { return m_membersSupport == Support::Yes; }
    QVariantList queue() const;
    QString access() const { return m_access; }
    // None closes watching together altogether; JoinGroups only creating.
    bool canJoin() const { return m_access != QLatin1String("None"); }
    bool canCreate() const { return canJoin() && m_access != QLatin1String("JoinGroups"); }
    // Unknown and empty values count as full access: the server checks.
    void setAccess(const QString& access);
    // Asks the server for the signed-in user's policy (Users/Me).
    Q_INVOKABLE void checkAccess();
    bool busy() const { return m_busy > 0; }
    QString errorText() const { return m_errorText; }

    Q_INVOKABLE void createGroup(const QString& name);
    Q_INVOKABLE void joinGroup(const QString& groupId);
    Q_INVOKABLE void leaveGroup();
    // Back to the room's playback after leaving it: the player opens the
    // room's item where the room is now. The others are not paused.
    Q_INVOKABLE void returnToWatching();
    // Creates a group and starts it on this item ("Watch together").
    Q_INVOKABLE void watchTogether(const QString& itemId, const QString& groupName,
                                   qint64 startTicks = 0);
    // In a group: replaces the group's queue with these items and starts
    // the one at startIndex (remote control's Play). Does nothing outside one.
    void playInGroup(const QStringList& itemIds, int startIndex, qint64 startTicks);
    // In a group: adds the items after the playing one (next) or at the end.
    void queueInGroup(const QStringList& itemIds, bool next);
    Q_INVOKABLE void setRate(double rate);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    // Asks the server whether it has the playback-rate extension. Called on
    // construction; again after signing in to another server.
    Q_INVOKABLE void checkRateSupport();

  Q_SIGNALS:
    void changed();
    void membersChanged();
    void queueChanged();
    void accessChanged();
    void busyChanged();
    void errorTextChanged();
    void rateSupportedChanged();
    void notice(const QString& text, bool error);
    // The group moved to an item and this player is opening it, whoever
    // started it (our Play, another member, Next).
    void itemOpening();

  public:
    // What the room page says for a group update that refuses a request
    // (JoinGroupDenied, CreateGroupDenied, GroupDoesNotExist,
    // LibraryAccessDenied, NotInGroup), translated; "" for any other type.
    static QString refusalText(const QString& type);
    // For a refusal nobody here knows (a newer server's).
    static QString unknownRefusalText();

  private:
    void onSnapshot(const core::SessionSnapshot& snapshot);
    void onNotice(const core::SessionNotice& notice);
    void onGroupUpdate(const QJsonObject& update);
    void onReplied(const QString& path, int status);
    void announce(const core::SessionSnapshot& snapshot);
    void resolveNames();
    // SetNewQueue for Watch together: the item, and after an episode the
    // rest of its series.
    void startQueue(const QString& itemId, qint64 startTicks);
    void setError(const QString& text);
    void setRateSupported(bool supported);
    void startBusy();
    void endBusy();
    void membersTick();
    void updateMembersTimer(bool joinedNow);

    struct QueueEntry {
      QString playlistItemId;
      QString itemId;
    };

    SessionRuntime& m_runtime;
    api::JellyfinClient& m_client;
    std::unique_ptr<api::SyncPlayApi> m_api;
    SessionHub::Subscription m_subscription;
    std::optional<core::GroupSnapshot> m_group;
    core::MediaTicks m_position;
    core::ItemId m_item;
    std::optional<core::LocalInstant> m_positionAt;
    QList<QueueEntry> m_queue;
    int m_queueIndex = -1;
    QHash<QString, QString> m_names;
    QHash<QString, QUrl> m_images;
    QString m_access;
    int m_busy = 0;
    // Joins the user asked for whose reply has not come yet. The automatic
    // rejoin after a lost connection uses the same request; its failures are
    // retried and reported once by the group client, not here.
    int m_userJoins = 0;
    QString m_errorText;
    bool m_rateSupported = false;
    // Room Members plugin: asked again whenever we join a group, so a plugin
    // installed meanwhile is found without a restart.
    enum class Support { Unknown, Yes, No };
    Support m_membersSupport = Support::Unknown;
    std::optional<api::RoomMembers> m_members;
    core::LocalInstant m_membersAt;
    bool m_membersRequested = false;
    int m_membersTicks = 0;
    QTimer m_membersTimer;
    // Set while we create a group for watchTogether: the item to queue once
    // the server put us in it.
    std::optional<std::pair<QString, qint64>> m_pendingQueue;
  };

} // namespace jfd::session
