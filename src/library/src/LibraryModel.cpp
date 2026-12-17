#include <jfd/library/LibraryModel.h>

#include <jfd/api/JellyfinClient.h>
#include <jfd/library/ErrorText.h>
#include <jfd/library/LibraryUpdates.h>

#include <QJsonArray>
#include <QTimer>

#include <algorithm>
#include <cstdlib>
#include <iterator>

namespace jfd::library {

  LibraryModel::LibraryModel(api::JellyfinClient& client, Options options, QObject* parent)
      : QAbstractListModel(parent), m_client(client), m_options(options) {
    if (m_options.pageSize < 1) m_options.pageSize = 1;
    if (m_options.maxPages < 2) m_options.maxPages = 2;
    m_clock.start();
  }

  bool LibraryModel::mayLoad(int page) const {
    if (m_inFlight.contains(page)) return false;
    const auto failed = m_failed.constFind(page);
    return failed == m_failed.constEnd() || m_clock.elapsed() >= failed->retryAt;
  }

  void LibraryModel::dropFarPages(int keep) {
    while (m_pages.size() > m_options.maxPages) {
      auto farthest = m_pages.end();
      for (auto it = m_pages.begin(); it != m_pages.end(); ++it)
        if (it.key() != keep &&
            (farthest == m_pages.end() || std::abs(it.key() - keep) > std::abs(farthest.key() - keep)))
          farthest = it;
      if (farthest == m_pages.end()) return;
      const int first = farthest.key() * m_options.pageSize;
      const int last = std::min(m_total, first + static_cast<int>(farthest->size())) - 1;
      m_pages.erase(farthest);
      if (last >= first) Q_EMIT dataChanged(index(first), index(last));
    }
  }

  QStringList LibraryModel::itemTypesFor(const QString& collectionType) {
    if (collectionType == QLatin1String("movies")) return {QStringLiteral("Movie")};
    if (collectionType == QLatin1String("tvshows")) return {QStringLiteral("Series")};
    if (collectionType == QLatin1String("homevideos")) return {QStringLiteral("Video")};
    if (collectionType == QLatin1String("musicvideos")) return {QStringLiteral("MusicVideo")};
    if (collectionType == QLatin1String("boxsets")) return {QStringLiteral("BoxSet")};
    // Whatever the collection holds.
    if (collectionType == CollectionItems) return {};
    if (collectionType == PersonItems) return {QStringLiteral("Movie"), QStringLiteral("Series")};
    if (collectionType == PersonMovies) return {QStringLiteral("Movie")};
    if (collectionType == PersonSeries) return {QStringLiteral("Series")};
    return {QStringLiteral("Movie"), QStringLiteral("Series"), QStringLiteral("Video")};
  }

  int LibraryModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : m_total;
  }

  const api::Item* LibraryModel::item(int row) const {
    if (row < 0 || row >= m_total) return nullptr;
    const auto page = m_pages.constFind(row / m_options.pageSize);
    if (page == m_pages.constEnd()) return nullptr;
    const int at = row % m_options.pageSize;
    return at < page->size() ? &(*page)[at].item : nullptr;
  }

  QVariant LibraryModel::data(const QModelIndex& index, int role) const {
    const int row = index.row();
    if (index.parent().isValid() || row < 0 || row >= m_total) return {};
    const int pageIndex = row / m_options.pageSize;
    const auto page = m_pages.constFind(pageIndex);
    const int at = row % m_options.pageSize;
    if (page == m_pages.constEnd() || at >= page->size()) {
      // Load it from the event loop: models must not change inside data().
      // A page that failed waits for its backoff instead of being asked
      // for by every delegate that shows it.
      if (mayLoad(pageIndex)) {
        auto* self = const_cast<LibraryModel*>(this);
        QTimer::singleShot(0, self, [self, row]() { self->ensureLoaded(row); });
      }
      return role == LoadedRole ? QVariant(false) : QVariant();
    }
    if (role == LoadedRole) return true;
    return ItemListModel::entryData((*page)[at], role);
  }

  QHash<int, QByteArray> LibraryModel::roleNames() const {
    QHash<int, QByteArray> names = ItemListModel::itemRoleNames();
    names.insert(LoadedRole, "loaded");
    return names;
  }

  void LibraryModel::setLibraryId(const QString& id) {
    if (m_libraryId == id) return;
    m_libraryId = id;
    if (!m_name.isEmpty()) {
      m_name.clear();
      Q_EMIT nameChanged();
    }
    scheduleReload();
    if (id.isEmpty()) return;
    m_client.item(id, this, [this, id](api::Result<api::Item> result) {
      if (id != m_libraryId || !result || result->name == m_name) return;
      m_name = result->name;
      Q_EMIT nameChanged();
    });
  }

  void LibraryModel::setCollectionType(const QString& type) {
    if (m_collectionType == type) return;
    m_collectionType = type;
    scheduleReload();
  }

  void LibraryModel::setSortBy(const QString& sortBy) {
    if (m_sortBy == sortBy) return;
    m_sortBy = sortBy;
    scheduleReload();
  }

  void LibraryModel::setDescending(bool descending) {
    if (m_descending == descending) return;
    m_descending = descending;
    scheduleReload();
  }

  void LibraryModel::setPlayedFilter(PlayedFilter filter) {
    if (m_played == filter) return;
    m_played = filter;
    scheduleReload();
  }

  void LibraryModel::setFavoritesOnly(bool only) {
    if (m_favoritesOnly == only) return;
    m_favoritesOnly = only;
    scheduleReload();
  }

  void LibraryModel::setGenres(const QStringList& genres) {
    if (m_genres == genres) return;
    m_genres = genres;
    scheduleReload();
  }

  QVariantList LibraryModel::years() const {
    QVariantList out;
    for (int year : m_years)
      out.append(year);
    return out;
  }

  void LibraryModel::setYears(const QVariantList& years) {
    QList<int> parsed;
    for (const QVariant& year : years)
      parsed.append(year.toInt());
    if (m_years == parsed) return;
    m_years = parsed;
    scheduleReload();
  }

  void LibraryModel::setShowCollections(bool show) {
    if (m_showCollections == show) return;
    m_showCollections = show;
    scheduleReload();
  }

  bool LibraryModel::canShowCollections() const {
    return m_collectionType == QLatin1String("movies");
  }

  QStringList LibraryModel::itemTypes() const {
    if (m_showCollections && canShowCollections()) return {QStringLiteral("BoxSet")};
    return itemTypesFor(m_collectionType);
  }

  QJsonObject LibraryModel::filters() const {
    QJsonObject out;
    out.insert(QStringLiteral("sortBy"), m_sortBy);
    out.insert(QStringLiteral("descending"), m_descending);
    out.insert(QStringLiteral("played"), m_played == PlayedFilter::Played ? QStringLiteral("played")
                                         : m_played == PlayedFilter::Unplayed
                                             ? QStringLiteral("unplayed")
                                             : QStringLiteral("all"));
    out.insert(QStringLiteral("favorites"), m_favoritesOnly);
    out.insert(QStringLiteral("genres"), QJsonArray::fromStringList(m_genres));
    QJsonArray years;
    for (int year : m_years)
      years.append(year);
    out.insert(QStringLiteral("years"), years);
    out.insert(QStringLiteral("collections"), m_showCollections);
    out.insert(QStringLiteral("density"), m_density);
    return out;
  }

  void LibraryModel::applyFilters(const QJsonObject& filters) {
    if (const QJsonValue sortBy = filters.value(QStringLiteral("sortBy")); sortBy.isString())
      setSortBy(sortBy.toString());
    if (const QJsonValue descending = filters.value(QStringLiteral("descending"));
        descending.isBool())
      setDescending(descending.toBool());
    const QString played = filters.value(QStringLiteral("played")).toString();
    if (played == QLatin1String("played")) setPlayedFilter(PlayedFilter::Played);
    if (played == QLatin1String("unplayed")) setPlayedFilter(PlayedFilter::Unplayed);
    if (played == QLatin1String("all")) setPlayedFilter(PlayedFilter::All);
    if (const QJsonValue favorites = filters.value(QStringLiteral("favorites")); favorites.isBool())
      setFavoritesOnly(favorites.toBool());
    if (const QJsonValue genres = filters.value(QStringLiteral("genres")); genres.isArray()) {
      QStringList list;
      for (const QJsonValue& genre : genres.toArray())
        if (genre.isString()) list.append(genre.toString());
      setGenres(list);
    }
    if (const QJsonValue years = filters.value(QStringLiteral("years")); years.isArray())
      setYears(years.toArray().toVariantList());
    if (const QJsonValue collections = filters.value(QStringLiteral("collections"));
        collections.isBool())
      setShowCollections(collections.toBool());
    if (const QJsonValue density = filters.value(QStringLiteral("density")); density.isString())
      setDensity(density.toString());
  }

  QVariantList LibraryModel::availableYears() const {
    QVariantList out;
    for (int year : m_filters.years)
      out.append(year);
    return out;
  }

  void LibraryModel::follow(LibraryUpdates& updates) {
    connect(&updates, &LibraryUpdates::userDataChanged, this,
            [this](const api::UserItemData& data) {
              for (auto page = m_pages.begin(); page != m_pages.end(); ++page) {
                for (int at = 0; at < page->size(); ++at) {
                  api::Item& item = (*page)[at].item;
                  if (item.id != data.itemId) continue;
                  item.userData = mergeUserData(item.userData, data);
                  const QModelIndex i = index(page.key() * m_options.pageSize + at);
                  Q_EMIT dataChanged(i, i);
                }
              }
            });
    connect(&updates, &LibraryUpdates::libraryChanged, this,
            [this](const QStringList& added, const QStringList&, const QStringList& removed) {
              // Additions and removals shift every later row: start over.
              if (!added.isEmpty() || !removed.isEmpty()) scheduleReload();
            });
    connect(&updates, &LibraryUpdates::resynchronize, this, &LibraryModel::scheduleReload);
  }

  void LibraryModel::scheduleReload() {
    Q_EMIT queryChanged();
    if (m_reloadScheduled) return;
    // Several properties set in a row (QML bindings at creation) cost one listing.
    m_reloadScheduled = true;
    QTimer::singleShot(0, this, [this]() {
      if (m_reloadScheduled) reload();
    });
  }

  void LibraryModel::reload() {
    m_reloadScheduled = false;
    ++m_generation;
    const bool wasLoading = loading();
    beginResetModel();
    m_pages.clear();
    m_inFlight.clear();
    m_failed.clear();
    m_total = 0;
    endResetModel();
    Q_EMIT countChanged();
    if (wasLoading) Q_EMIT loadingChanged();
    setError({});
    if (m_libraryId.isEmpty()) return;

    loadPage(0);
    // A person's titles have no filters of their own to offer.
    if (isPersonType(m_collectionType)) return;
    const quint64 generation = m_generation;
    m_client.itemFilters(m_libraryId, itemTypes(), this,
                         [this, generation](api::Result<api::ItemFilters> result) {
                           if (generation != m_generation || !result) return;
                           m_filters = result.value();
                           Q_EMIT filtersChanged();
                         });
  }

  void LibraryModel::ensureLoaded(int row) {
    if (row < 0 || (m_total > 0 && row >= m_total)) return;
    const int page = row / m_options.pageSize;
    if (!m_pages.contains(page)) loadPage(page);
  }

  api::ItemQuery LibraryModel::listQuery() const {
    api::ItemQuery query;
    if (isPersonType(m_collectionType))
      query.personIds = {m_libraryId};
    else
      query.parentId = m_libraryId;
    query.includeItemTypes = itemTypes();
    // A collection's items are its own children; a library's are anywhere
    // below it.
    query.recursive = m_collectionType != CollectionItems;
    // A stable second key, so pages never overlap or skip items with equal
    // sort values.
    query.sortBy =
        m_sortBy == QLatin1String("SortName") ? m_sortBy : m_sortBy + QStringLiteral(",SortName");
    query.descending = m_descending;
    query.genres = m_genres;
    query.years = m_years;
    if (m_played != PlayedFilter::All) query.isPlayed = m_played == PlayedFilter::Played;
    if (m_favoritesOnly) query.isFavorite = true;
    return query;
  }

  void LibraryModel::locateLetter(const QString& letter) {
    if (letter.isEmpty() || m_libraryId.isEmpty()) return;
    if (letter == QLatin1String("#") || !alphabetical()) {
      Q_EMIT letterLocated(letter, 0);
      return;
    }
    api::ItemQuery query = listQuery();
    query.nameLessThan = letter.toLower();
    query.limit = 0;
    const quint64 generation = m_generation;
    m_client.items(query, this, [this, generation, letter](api::Result<api::ItemPage> result) {
      if (generation != m_generation || !result) return;
      Q_EMIT letterLocated(letter, std::clamp(result->totalRecordCount, 0, std::max(0, m_total - 1)));
    });
  }

  void LibraryModel::setDensity(const QString& density) {
    if (m_density == density) return;
    if (density != QLatin1String("small") && density != QLatin1String("medium")
        && density != QLatin1String("large"))
      return;
    m_density = density;
    Q_EMIT queryChanged();
  }

  bool LibraryModel::alphabetical() const {
    return m_sortBy == QLatin1String("SortName") && !m_descending;
  }

  void LibraryModel::loadPage(int page) {
    if (!mayLoad(page) || m_libraryId.isEmpty()) return;
    const bool wasLoading = loading();
    m_inFlight.insert(page);
    if (!wasLoading) Q_EMIT loadingChanged();

    api::ItemQuery query = listQuery();
    query.startIndex = page * m_options.pageSize;
    query.limit = m_options.pageSize;

    const quint64 generation = m_generation;
    m_client.items(query, this, [this, generation, page](api::Result<api::ItemPage> result) {
      if (generation != m_generation) return;
      m_inFlight.remove(page);
      if (!result) {
        Failure& failure = m_failed[page];
        failure.count = std::min(failure.count + 1, 16);
        const qint64 backoff = std::min<qint64>(60'000, qint64(m_options.retryAfterMs) << (failure.count - 1));
        failure.retryAt = m_clock.elapsed() + backoff;
        setError(library::errorText(result.error()));
      } else {
        m_failed.remove(page);
        const QSize pixels =
            cardImageSize(CardShape::Poster, std::max(m_options.cardWidth, PosterCardWidth), m_options.devicePixelRatio);
        QList<ItemListModel::Entry> entries;
        entries.reserve(result->items.size());
        for (const api::Item& item : result->items)
          entries.append({item, cardImageUrl(m_client, item, CardShape::Poster, pixels)});
        m_pages.insert(page, std::move(entries));
        setTotal(result->totalRecordCount);
        dropFarPages(page);
        const int first = page * m_options.pageSize;
        const int last = std::min(m_total, first + m_options.pageSize) - 1;
        if (last >= first) Q_EMIT dataChanged(index(first), index(last));
      }
      if (!loading()) Q_EMIT loadingChanged();
    });
  }

  void LibraryModel::setTotal(int total) {
    if (total == m_total) return;
    if (total > m_total) {
      beginInsertRows({}, m_total, total - 1);
      m_total = total;
      endInsertRows();
    } else {
      // The library shrank since the first page: drop pages past the end.
      beginRemoveRows({}, total, m_total - 1);
      m_total = total;
      for (auto it = m_pages.begin(); it != m_pages.end();)
        it = it.key() * m_options.pageSize >= total ? m_pages.erase(it) : std::next(it);
      endRemoveRows();
    }
    Q_EMIT countChanged();
  }

  void LibraryModel::setError(const QString& text) {
    if (m_errorText == text) return;
    m_errorText = text;
    Q_EMIT errorTextChanged();
  }

} // namespace jfd::library
