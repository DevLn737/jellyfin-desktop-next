#pragma once

#include <jfd/library/HomeModel.h>
#include <jfd/library/ItemDetails.h>
#include <jfd/library/LibraryModel.h>
#include <jfd/library/LiveTvChannels.h>
#include <jfd/library/LiveTvGuide.h>
#include <jfd/library/LiveTvRecorder.h>
#include <jfd/library/LiveTvRecordings.h>
#include <jfd/library/LiveTvSchedule.h>
#include <jfd/library/SearchModel.h>
#include <jfd/account/SignIn.h>

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QUrl>
#include <qqmlintegration.h>

#include <functional>

namespace jfd::api {
  class JellyfinClient;
}

namespace jfd::library {
  class CollectionIndex;
  class LibraryUpdates;
}

namespace jfd::ui {

  // The library screens' way into the library module (QML: `Library`): the
  // sign-in flow, the home page, search, models for a library grid or an
  // item page, image URLs for the image provider, and Play / Watch together.
  //
  // The engine creates the singleton; the application attaches the
  // services before the window loads. Play and Watch together go to
  // handlers the playback and group modules set; until one is set the
  // button says that it is not available yet.
  class LibraryUi : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Library)
    QML_SINGLETON
    Q_PROPERTY(jfd::account::SignIn* signIn READ signIn NOTIFY attached)
    Q_PROPERTY(jfd::library::HomeModel* home READ home NOTIFY attached)
    Q_PROPERTY(jfd::library::SearchModel* search READ search NOTIFY attached)
    // The Live TV channel list (route "livetv").
    Q_PROPERTY(jfd::library::LiveTvChannels* liveTv READ liveTv NOTIFY attached)
    // The server's DVR: whether this user may record, recording and
    // cancelling, the recordings to come (route "recordings").
    Q_PROPERTY(jfd::library::LiveTvRecorder* recorder READ recorder NOTIFY attached)
    Q_PROPERTY(bool canPlay READ canPlay NOTIFY handlersChanged)
    Q_PROPERTY(bool canPlayTracks READ canPlayTracks NOTIFY handlersChanged)
    Q_PROPERTY(bool canPlayChannels READ canPlayChannels NOTIFY handlersChanged)
    // The server's live connection (the session socket) is up. A screen
    // whose request failed while it is down says "No connection", and
    // reloads on reconnected().
    Q_PROPERTY(bool online READ online NOTIFY onlineChanged)

  public:
    struct Services {
      api::JellyfinClient* client = nullptr;
      account::SignIn* signIn = nullptr;
      library::HomeModel* home = nullptr;
      library::SearchModel* search = nullptr;
      library::LiveTvChannels* liveTv = nullptr;
      library::LiveTvRecorder* recorder = nullptr;
      library::LibraryUpdates* updates = nullptr;
      library::CollectionIndex* collections = nullptr;
      qreal devicePixelRatio = 1.0;
      // Each library's sort and filters, keyed by library id.
      std::function<QJsonObject()> readFilters;
      std::function<void(const QJsonObject&)> writeFilters;
    };

    // mediaSourceId: the version picked on the page; empty for the default.
    using PlayHandler =
        std::function<void(const QString& itemId, qint64 startPositionTicks, const QString& mediaSourceId)>;
    // A track found by search plays in the music player, its album as the
    // queue. `play` answers false when music cannot play now (in a group);
    // `stopsVideo` says that starting it would stop the video playing.
    struct TrackHandler {
      std::function<bool(const QString& trackId, const QString& albumId)> play;
      std::function<bool()> stopsVideo;
    };

    explicit LibraryUi(QObject* parent = nullptr);

    void attach(const Services& services);
    // The window moved to a screen with another pixel ratio: pages opened
    // from now on ask for images of that size.
    void setDevicePixelRatio(qreal ratio) { m_services.devicePixelRatio = ratio; }
    void setPlayHandler(PlayHandler handler);
    // Several items played one after another (a collection's Play).
    void setPlayListHandler(std::function<void(const QStringList& itemIds)> handler);
    void setTrackHandler(TrackHandler handler);
    // A Live TV channel plays on this device only, never for a group (a
    // live stream has no shared position).
    void setChannelHandler(std::function<void(const QString& channelId)> handler);

    account::SignIn* signIn() const { return m_services.signIn; }
    library::HomeModel* home() const { return m_services.home; }
    library::SearchModel* search() const { return m_services.search; }
    library::LiveTvChannels* liveTv() const { return m_services.liveTv; }
    library::LiveTvRecorder* recorder() const { return m_services.recorder; }
    bool canPlay() const { return bool(m_play); }
    bool canPlayTracks() const { return bool(m_track.play); }
    bool canPlayChannels() const { return bool(m_channel); }
    bool online() const { return m_online; }
    // Called by LibraryScreens as the session socket comes and goes; a
    // change from offline to online emits reconnected().
    void setOnline(bool online);
    // Which external links item pages show (the settings); open pages
    // follow a change.
    void setLinkOptions(const library::ExternalLinkOptions& options);
    const library::ExternalLinkOptions& linkOptions() const { return m_linkOptions; }

    // A grid for one library, owned by `owner` (the page), with the sort
    // and filters it had last time; changes to them are kept. Null before
    // attach.
    Q_INVOKABLE jfd::library::LibraryModel* createLibrary(const QString& libraryId, QObject* owner);
    // A grid of one collection's items, owned by `owner`. Null before attach.
    Q_INVOKABLE jfd::library::LibraryModel* createCollection(const QString& collectionId,
                                                             QObject* owner);
    // The films and series a person appears in, owned by `owner`. Null
    // before attach.
    // kind "movies" or "series" lists only those.
    Q_INVOKABLE jfd::library::LibraryModel* createPerson(const QString& personId, QObject* owner,
                                                         const QString& kind = {});
    // An item page's model, owned by `owner`. Null before attach.
    Q_INVOKABLE jfd::library::ItemDetails* createDetails(const QString& itemId, QObject* owner);
    // A search of its own (the command palette's), owned by `owner`; the
    // search page keeps using `search`. Null before attach.
    Q_INVOKABLE jfd::library::SearchModel* createSearch(QObject* owner);
    // The programme guide (route "guide") and one channel's programmes
    // (route "channel/<id>"), owned by `owner`. Both mark what the
    // recorder records, and follow it as that changes.
    Q_INVOKABLE jfd::library::LiveTvGuide* createGuide(QObject* owner);
    Q_INVOKABLE jfd::library::LiveTvSchedule* createSchedule(const QString& channelId, QObject* owner);
    // The recordings (route "recordings"), owned by `owner`; read again
    // when the recorder's timers change (a recording starts or stops).
    Q_INVOKABLE jfd::library::LiveTvRecordings* createRecordings(QObject* owner);
    // The image provider's source for a server image URL.
    Q_INVOKABLE QString image(const QUrl& url) const;
    // The blurred placeholder's source for an image's BlurHash; empty for
    // an empty hash.
    Q_INVOKABLE QString blurHash(const QString& hash) const;
    // Where a card leads: "library/<id>" for a library, "collection/<id>"
    // for a collection, "person/<id>" for a person, the music pages for
    // albums, artists and playlists, "livetv" for the Live TV library,
    // "channel/<id>" for a channel, "item/<id>" for anything else. A track has no page: it
    // plays (playTrack).
    Q_INVOKABLE QString routeFor(const QString& itemId, const QString& type) const;
    // A library's title from the home page's list, for the grid's heading.
    Q_INVOKABLE QString libraryName(const QString& libraryId) const;
    // The library the Library page opens without one named ("library"):
    // the one opened last, if it is still there, else the first library
    // with films or series (not music, playlists or Live TV). Empty while
    // the libraries are unknown.
    Q_INVOKABLE QString defaultLibraryId() const;
    // "1 h 52 min", "45 min".
    Q_INVOKABLE QString formatRunTime(qint64 ticks) const;

    Q_INVOKABLE void play(const QString& itemId, qint64 startPositionTicks, const QString& mediaSourceId = QString());
    // Plays the films and videos of a collection, in its order, from the
    // first one not watched yet.
    Q_INVOKABLE void playCollection(const QString& collectionId);
    // A card's or the banner's quick actions. The answer reaches every
    // screen through LibraryUpdates; a failure is a message.
    Q_INVOKABLE void setFavorite(const QString& itemId, bool favorite);
    // `favorite` is the item's current favorite state: the update carries
    // the whole user data, as the server's own messages do.
    Q_INVOKABLE void setPlayed(const QString& itemId, bool played, bool favorite);
    // Tunes to a Live TV channel (setChannelHandler).
    Q_INVOKABLE void playChannel(const QString& channelId);
    // Plays a track in its album. With a video playing it first asks
    // (trackConfirmationNeeded); `confirmed` is the answer.
    Q_INVOKABLE void playTrack(const QString& trackId, const QString& albumId,
                               bool confirmed = false);

  Q_SIGNALS:
    void attached();
    void handlersChanged();
    // For the shell's toast.
    void message(const QString& text, bool error);
    void onlineChanged();
    // The connection came back after it was lost: screens showing an
    // error load again.
    void reconnected();
    // Playing this track would stop the video; the window asks, and calls
    // playTrack again with `confirmed` on yes.
    void trackConfirmationNeeded(const QString& trackId, const QString& albumId);
    void linkOptionsChanged();
    // A library's sort and filters were saved from `from`: the other open
    // pages of that library take them, so none of them saves stale ones.
    void libraryFiltersSaved(const QString& libraryId, const QJsonObject& filters,
                             const QObject* from);

  private:
    QString collectionTypeOf(const QString& libraryId) const;
    library::LibraryModel* newModel(QObject* owner) const;
    void rememberLibrary(const QString& libraryId);

    // Filters of the libraries opened this session, when there is no store.
    QJsonObject m_filters;

    Services m_services;
    PlayHandler m_play;
    std::function<void(const QStringList&)> m_playList;
    TrackHandler m_track;
    std::function<void(const QString&)> m_channel;
    bool m_online = true;
    library::ExternalLinkOptions m_linkOptions;
  };

} // namespace jfd::ui
