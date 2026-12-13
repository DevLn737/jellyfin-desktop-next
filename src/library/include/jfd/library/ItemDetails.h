#pragma once

#include <jfd/api/Models.h>
#include <jfd/library/ExternalLinks.h>
#include <jfd/library/ItemListModel.h>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QVariantList>

namespace jfd::api {
  class JellyfinClient;
}

namespace jfd::library {

  class CollectionIndex;
  class LibraryUpdates;

  // The page's quality line from the first video and audio streams:
  // "4K", "Dolby Vision", "HEVC", "Dolby Atmos", "5.1".
  QStringList qualityBadges(const QList<api::ItemStream>& streams);

  // The page of one item: a movie, a series with its seasons and episodes, a
  // season, or an episode with the rest of its season.
  //
  // "Play" means what Jellyfin Web means: a movie or episode plays itself
  // (from the resume point with resume()), a series plays its next-up
  // episode, a season its first unwatched one. The page does not start
  // playback: it emits playRequested, which the app hands to the session's
  // PlaybackLauncher.
  class ItemDetails : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString itemId READ itemId WRITE setItemId NOTIFY itemIdChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool loaded READ loaded NOTIFY itemChanged)
    Q_PROPERTY(QString errorText READ errorText NOTIFY errorTextChanged)
    // The error is that the server has no such item (removed): trying
    // again does not help.
    Q_PROPERTY(bool notFound READ notFound NOTIFY errorTextChanged)

    Q_PROPERTY(QString name READ name NOTIFY itemChanged)
    Q_PROPERTY(QString type READ type NOTIFY itemChanged)
    Q_PROPERTY(QString overview READ overview NOTIFY itemChanged)
    Q_PROPERTY(QVariant year READ year NOTIFY itemChanged)
    Q_PROPERTY(QStringList genres READ genres NOTIFY itemChanged)
    Q_PROPERTY(QVariant communityRating READ communityRating NOTIFY itemChanged)
    // 0..100; empty when the server has none.
    Q_PROPERTY(QVariant criticRating READ criticRating NOTIFY itemChanged)
    // A series' years: "2019–2023" when it ended, "2019–" while it runs;
    // other items: the year alone.
    Q_PROPERTY(QString years READ years NOTIFY itemChanged)
    // Series: "Continuing", "Ended" or empty.
    Q_PROPERTY(QString seriesStatus READ seriesStatus NOTIFY itemChanged)
    Q_PROPERTY(QString tagline READ tagline NOTIFY itemChanged)
    Q_PROPERTY(QString officialRating READ officialRating NOTIFY itemChanged)
    Q_PROPERTY(qint64 runTimeTicks READ runTimeTicks NOTIFY itemChanged)
    Q_PROPERTY(QString seriesId READ seriesId NOTIFY itemChanged)
    Q_PROPERTY(QString seriesName READ seriesName NOTIFY itemChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY itemChanged)
    // An episode's or season's number; undefined without one.
    Q_PROPERTY(QVariant indexNumber READ indexNumber NOTIFY itemChanged)
    Q_PROPERTY(QUrl posterUrl READ posterUrl NOTIFY itemChanged)
    Q_PROPERTY(QUrl backdropUrl READ backdropUrl NOTIFY itemChanged)
    Q_PROPERTY(QUrl logoUrl READ logoUrl NOTIFY itemChanged)
    // Cast and crew, actors first: maps with "id", "name", "role" (the
    // character, or "Director" and the like) and "imageUrl" (may be empty).
    Q_PROPERTY(QVariantList people READ people NOTIFY itemChanged)
    Q_PROPERTY(QStringList studios READ studios NOTIFY itemChanged)
    // Languages of the audio and subtitle streams, as their own speakers
    // write them ("русский", "English"); "1080p · HEVC · 5.1".
    Q_PROPERTY(QStringList audioLanguages READ audioLanguages NOTIFY itemChanged)
    Q_PROPERTY(QStringList subtitleLanguages READ subtitleLanguages NOTIFY itemChanged)
    Q_PROPERTY(QString quality READ quality NOTIFY itemChanged)
    // A movie's or series' pages on other sites (ExternalLinks.h): maps with
    // "site", "label" and "url".
    Q_PROPERTY(QVariantList externalLinks READ externalLinks NOTIFY externalLinksChanged)
    // A series' or season's episodes, and how many are still unwatched.
    Q_PROPERTY(int episodeCount READ episodeCount NOTIFY itemChanged)
    Q_PROPERTY(int unplayedCount READ unplayedCount NOTIFY userDataChanged)

    Q_PROPERTY(bool played READ played NOTIFY userDataChanged)
    Q_PROPERTY(bool favorite READ favorite NOTIFY userDataChanged)
    Q_PROPERTY(qint64 playbackPositionTicks READ playbackPositionTicks NOTIFY userDataChanged)
    Q_PROPERTY(double progress READ progress NOTIFY userDataChanged)

    // What "Play" starts, and from where "Resume" would.
    Q_PROPERTY(QString playTargetId READ playTargetId NOTIFY playTargetChanged)
    Q_PROPERTY(QString playTargetName READ playTargetName NOTIFY playTargetChanged)
    Q_PROPERTY(qint64 resumePositionTicks READ resumePositionTicks NOTIFY playTargetChanged)
    // "S1:E3" for an episode target; its length and watched part.
    Q_PROPERTY(QString playTargetSubtitle READ playTargetSubtitle NOTIFY playTargetChanged)
    Q_PROPERTY(qint64 playTargetRunTimeTicks READ playTargetRunTimeTicks NOTIFY playTargetChanged)
    Q_PROPERTY(double playTargetProgress READ playTargetProgress NOTIFY playTargetChanged)

    Q_PROPERTY(jfd::library::ItemListModel* seasons READ seasons CONSTANT)
    Q_PROPERTY(jfd::library::ItemListModel* episodes READ episodes CONSTANT)
    Q_PROPERTY(jfd::library::ItemListModel* similar READ similar CONSTANT)
    Q_PROPERTY(jfd::library::ItemListModel* collections READ collections CONSTANT)
    // Trailers first, then the other extras (behind the scenes, ...).
    Q_PROPERTY(jfd::library::ItemListModel* extras READ extras CONSTANT)
    // A trailer to play here, or one on the web (remoteTrailerUrl).
    Q_PROPERTY(bool hasTrailer READ hasTrailer NOTIFY trailerChanged)
    Q_PROPERTY(QUrl remoteTrailerUrl READ remoteTrailerUrl NOTIFY itemChanged)
    // A film's or episode's versions ({id, name}); fewer than two: none to pick.
    Q_PROPERTY(QVariantList versions READ versions NOTIFY itemChanged)
    Q_PROPERTY(QString versionId READ versionId WRITE setVersionId NOTIFY versionIdChanged)
    Q_PROPERTY(QString seasonId READ seasonId WRITE selectSeason NOTIFY seasonIdChanged)

  public:
    struct Options {
      int posterWidth = 300;
      int episodeWidth = 320;
      int backdropWidth = 1920;
      int similarLimit = 12;
      qreal devicePixelRatio = 1.0;
    };

    ItemDetails(api::JellyfinClient& client, Options options, QObject* parent = nullptr);
    explicit ItemDetails(api::JellyfinClient& client, QObject* parent = nullptr)
        : ItemDetails(client, Options{}, parent) {}

    QString itemId() const { return m_itemId; }
    void setItemId(const QString& id);
    bool loading() const { return m_pending > 0; }
    bool loaded() const { return m_item.has_value(); }
    QString errorText() const { return m_errorText; }
    bool notFound() const { return m_notFound; }
    const std::optional<api::Item>& item() const { return m_item; }

    QString name() const;
    QString type() const;
    QString overview() const;
    QVariant year() const;
    QStringList genres() const;
    QVariant communityRating() const;
    QVariant criticRating() const;
    QString years() const;
    QString seriesStatus() const;
    QString tagline() const;
    QString officialRating() const;
    qint64 runTimeTicks() const;
    QString seriesId() const;
    QString seriesName() const;
    // "S1:E3" for an episode, "Season 2" style names come from the server.
    QString subtitle() const;
    QVariant indexNumber() const;
    QUrl posterUrl() const { return m_posterUrl; }
    QUrl backdropUrl() const { return m_backdropUrl; }
    QUrl logoUrl() const { return m_logoUrl; }
    QVariantList people() const;
    QStringList studios() const;
    QStringList audioLanguages() const;
    QStringList subtitleLanguages() const;
    QString quality() const;
    QVariantList externalLinks() const;
    // Which sites and Shikimori domain the links use (the settings).
    void setLinkOptions(const ExternalLinkOptions& options);
    int episodeCount() const;
    int unplayedCount() const;

    bool played() const;
    bool favorite() const;
    qint64 playbackPositionTicks() const;
    double progress() const;

    QString playTargetId() const { return m_target ? m_target->id : QString(); }
    QString playTargetName() const { return m_target ? m_target->name : QString(); }
    qint64 resumePositionTicks() const;
    QString playTargetSubtitle() const;
    qint64 playTargetRunTimeTicks() const;
    double playTargetProgress() const;

    ItemListModel* seasons() { return &m_seasons; }
    ItemListModel* episodes() { return &m_episodes; }
    ItemListModel* similar() { return &m_similar; }
    // The collections holding the item, once an index is set.
    ItemListModel* collections() { return &m_collections; }
    ItemListModel* extras() { return &m_extras; }
    bool hasTrailer() const;
    QUrl remoteTrailerUrl() const;
    QVariantList versions() const;
    QString versionId() const { return m_versionId; }
    void setVersionId(const QString& id);
    QString seasonId() const { return m_seasonId; }
    void selectSeason(const QString& seasonId);

    void setUpdates(LibraryUpdates* updates);
    void setCollectionIndex(CollectionIndex* index) { m_collectionIndex = index; }

    // Starts the play target from the beginning.
    Q_INVOKABLE void play();
    // Starts the play target from its resume point.
    Q_INVOKABLE void resume();
    Q_INVOKABLE void playEpisode(int row);
    // The first trailer the server has; none: false (the page opens
    // remoteTrailerUrl instead).
    Q_INVOKABLE bool playTrailer();
    Q_INVOKABLE void playExtra(int row);
    Q_INVOKABLE void toggleFavorite();
    Q_INVOKABLE void togglePlayed();
    Q_INVOKABLE void reload();

  Q_SIGNALS:
    void itemIdChanged();
    void loadingChanged();
    void errorTextChanged();
    void itemChanged();
    void userDataChanged();
    void playTargetChanged();
    void seasonIdChanged();
    void externalLinksChanged();
    void trailerChanged();
    void versionIdChanged();
    // `startPositionTicks` 0 starts from the beginning; mediaSourceId is the
    // picked version, empty for the server's choice.
    void playRequested(const QString& itemId, qint64 startPositionTicks, const QString& mediaSourceId);

  private:
    void begin();
    void done();
    void setError(const QString& text, bool notFound = false);
    void showItem(const api::Item& item);
    void loadChildren(quint64 generation);
    void loadExtras(quint64 generation);
    QString targetVersion() const;
    void showSeason(const QString& seasonId);
    void loadEpisodes(quint64 generation, const QString& seasonId);
    void setTarget(std::optional<api::Item> target);
    void chooseSeasonTarget();
    void applyUserData(const api::UserItemData& data);
    QList<ItemListModel::Entry> entries(const QList<api::Item>& items, bool episodes) const;

    api::JellyfinClient& m_client;
    Options m_options;
    ExternalLinkOptions m_linkOptions;
    LibraryUpdates* m_updates = nullptr;
    CollectionIndex* m_collectionIndex = nullptr;
    QString m_itemId;
    quint64 m_generation = 0;
    int m_pending = 0;
    QString m_errorText;
    bool m_notFound = false;
    std::optional<api::Item> m_item;
    std::optional<api::Item> m_target;
    QUrl m_posterUrl;
    QUrl m_backdropUrl;
    QUrl m_logoUrl;
    ItemListModel m_seasons;
    ItemListModel m_episodes;
    ItemListModel m_similar;
    ItemListModel m_collections;
    ItemListModel m_extras;
    QString m_versionId;
    QString m_seasonId;
  };

} // namespace jfd::library
