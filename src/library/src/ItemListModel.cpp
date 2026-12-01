#include <jfd/library/ItemListModel.h>

#include <QUrlQuery>

#include <QCoreApplication>

#include <algorithm>

namespace jfd::library {

  namespace {
    QString subtitleFor(const api::Item& item) {
      if (item.type == QLatin1String("Episode") && item.indexNumber)
        return episodeNumber(item.parentIndexNumber, item.indexNumber);
      if (item.type == QLatin1String("Audio")) {
        if (!item.artists.isEmpty()) return item.artists.join(QStringLiteral(", "));
        if (!item.albumArtist.isEmpty()) return item.albumArtist;
        return item.album;
      }
      if (item.productionYear) return QString::number(*item.productionYear);
      return {};
    }
  } // namespace

  QString episodeNumber(std::optional<int> season, std::optional<int> episode) {
    if (!episode) return {};
    if (season) return QCoreApplication::translate("EpisodeNumber", "S%1:E%2").arg(*season).arg(*episode);
    return QCoreApplication::translate("EpisodeNumber", "E%1").arg(*episode);
  }

  double progressOf(const api::Item& item) {
    if (item.userData.played) return 0.0;
    if (item.userData.playedPercentage)
      return std::clamp(*item.userData.playedPercentage / 100.0, 0.0, 1.0);
    if (item.runTimeTicks && *item.runTimeTicks > 0 && item.userData.playbackPositionTicks > 0)
      return std::clamp(static_cast<double>(item.userData.playbackPositionTicks) /
                            static_cast<double>(*item.runTimeTicks),
                        0.0, 1.0);
    return 0.0;
  }

  api::UserItemData mergeUserData(const api::UserItemData& old, const api::UserItemData& update) {
    api::UserItemData out = update;
    // UserDataChanged carries no unplayed count for a single episode; keep
    // the folder's last one until the next listing.
    if (!out.unplayedItemCount) out.unplayedItemCount = old.unplayedItemCount;
    out.itemId.clear();
    return out;
  }

  int ItemListModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : count();
  }

  QVariant ItemListModel::data(const QModelIndex& index, int role) const {
    const Entry* e = entry(index.row());
    if (!e || index.parent().isValid()) return {};
    return entryData(*e, role);
  }

  QVariant ItemListModel::entryData(const Entry& entry, int role) {
    const Entry* e = &entry;
    const api::Item& item = e->item;
    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
      return item.name;
    case IdRole:
      return item.id;
    case TypeRole:
      return item.type;
    case SubtitleRole:
      return subtitleFor(item);
    case ImageUrlRole:
      return e->imageUrl;
    case RunTimeTicksRole:
      return item.runTimeTicks ? QVariant::fromValue<qint64>(*item.runTimeTicks) : QVariant();
    case PlayedRole:
      return item.userData.played;
    case PlaybackPositionTicksRole:
      return QVariant::fromValue<qint64>(item.userData.playbackPositionTicks);
    case IsFolderRole:
      return item.isFolder;
    case FavoriteRole:
      return item.userData.isFavorite;
    case UnplayedCountRole:
      return item.userData.unplayedItemCount.value_or(0);
    case ProgressRole:
      return progressOf(item);
    case SeriesNameRole:
      return item.seriesName;
    case OverviewRole:
      return item.overview;
    case YearRole:
      return item.productionYear ? QVariant(*item.productionYear) : QVariant();
    case CommunityRatingRole:
      return item.communityRating ? QVariant(*item.communityRating) : QVariant();
    case AlbumIdRole:
      return item.albumId;
    case SeriesIdRole:
      return item.seriesId;
    case GenresRole:
      return item.genres;
    case OfficialRatingRole:
      return item.officialRating;
    case BackdropUrlRole:
      return e->backdropUrl;
    case ChildCountRole:
      return item.childCount ? QVariant(*item.childCount) : QVariant();
    case LogoUrlRole:
      return e->logoUrl;
    case FeaturedReasonRole:
      return e->featuredReason;
    case IndexNumberRole:
      // An episode's or season's number (season tabs are named by it).
      return (item.type == QLatin1String("Episode") || item.type == QLatin1String("Season")) && item.indexNumber
                 ? QVariant(*item.indexNumber)
                 : QVariant();
    case CollectionTypeRole:
      return item.collectionType;
    case ImageBlurHashRole:
      return item.blurHashes.value(QUrlQuery(e->imageUrl).queryItemValue(QStringLiteral("tag")));
    default:
      return {};
    }
  }

  QHash<int, QByteArray> ItemListModel::roleNames() const {
    return itemRoleNames();
  }

  QHash<int, QByteArray> ItemListModel::itemRoleNames() {
    return {{IdRole, "itemId"},
            {NameRole, "name"},
            {TypeRole, "type"},
            {SubtitleRole, "subtitle"},
            {ImageUrlRole, "imageUrl"},
            {RunTimeTicksRole, "runTimeTicks"},
            {PlayedRole, "played"},
            {PlaybackPositionTicksRole, "playbackPositionTicks"},
            {IsFolderRole, "isFolder"},
            {FavoriteRole, "favorite"},
            {UnplayedCountRole, "unplayedCount"},
            {ProgressRole, "progress"},
            {SeriesNameRole, "seriesName"},
            {OverviewRole, "overview"},
            {YearRole, "year"},
            {CommunityRatingRole, "communityRating"},
            {AlbumIdRole, "albumId"},
            {SeriesIdRole, "seriesId"},
            {GenresRole, "genres"},
            {OfficialRatingRole, "officialRating"},
            {BackdropUrlRole, "backdropUrl"},
            {LogoUrlRole, "logoUrl"},
            {ImageBlurHashRole, "imageBlurHash"},
            {ChildCountRole, "childCount"},
            {FeaturedReasonRole, "featuredReason"},
            {IndexNumberRole, "indexNumber"},
            {CollectionTypeRole, "collectionType"}};
  }

  const ItemListModel::Entry* ItemListModel::entry(int row) const {
    if (row < 0 || row >= count()) return nullptr;
    return &m_entries[row];
  }

  void ItemListModel::setEntries(QList<Entry> entries) {
    beginResetModel();
    m_entries = std::move(entries);
    endResetModel();
    Q_EMIT countChanged();
    countPlayed();
  }

  bool ItemListModel::applyUserData(const api::UserItemData& data) {
    bool changed = false;
    for (int row = 0; row < count(); ++row) {
      api::Item& item = m_entries[row].item;
      if (item.id != data.itemId) continue;
      item.userData = mergeUserData(item.userData, data);
      Q_EMIT dataChanged(index(row), index(row));
      changed = true;
    }
    if (changed) countPlayed();
    return changed;
  }

  int ItemListModel::rowOf(const QString& itemId) const {
    for (int row = 0; row < count(); ++row)
      if (m_entries[row].item.id == itemId) return row;
    return -1;
  }

  int ItemListModel::firstUnplayedRow() const {
    for (int row = 0; row < count(); ++row)
      if (!m_entries[row].item.userData.played) return row;
    return 0;
  }

  void ItemListModel::countPlayed() {
    const auto played = std::count_if(m_entries.cbegin(), m_entries.cend(),
                                      [](const Entry& e) { return e.item.userData.played; });
    const int n = static_cast<int>(played);
    if (n == m_playedCount) return;
    m_playedCount = n;
    Q_EMIT playedCountChanged();
  }

} // namespace jfd::library
