#include <jfd/library/ItemDetails.h>

#include <jfd/api/JellyfinClient.h>
#include <jfd/library/ErrorText.h>
#include <jfd/library/CardImages.h>
#include <jfd/library/CollectionIndex.h>
#include <jfd/library/LibraryUpdates.h>

#include <QLocale>

namespace jfd::library {

  namespace {
    bool is(const api::Item& item, const char* type) {
      return item.type == QLatin1String(type);
    }

    bool isPlayable(const api::Item& item) {
      return !item.isFolder && !is(item, "Series") && !is(item, "Season") && !is(item, "Person");
    }
  } // namespace

  ItemDetails::ItemDetails(api::JellyfinClient& client, Options options, QObject* parent)
      : QObject(parent), m_client(client), m_options(options) {}

  void ItemDetails::setItemId(const QString& id) {
    if (m_itemId == id) return;
    m_itemId = id;
    Q_EMIT itemIdChanged();
    reload();
  }

  void ItemDetails::setUpdates(LibraryUpdates* updates) {
    if (m_updates) m_updates->disconnect(this);
    m_updates = updates;
    if (!updates) return;
    connect(updates, &LibraryUpdates::userDataChanged, this, &ItemDetails::applyUserData);
    connect(updates, &LibraryUpdates::resynchronize, this, &ItemDetails::reload);
  }

  // --- Properties ----------------------------------------------------------

  QString ItemDetails::name() const {
    return m_item ? m_item->name : QString();
  }
  QString ItemDetails::type() const {
    return m_item ? m_item->type : QString();
  }
  QString ItemDetails::overview() const {
    return m_item ? m_item->overview : QString();
  }
  QVariant ItemDetails::year() const {
    return m_item && m_item->productionYear ? QVariant(*m_item->productionYear) : QVariant();
  }
  QStringList ItemDetails::genres() const {
    return m_item ? m_item->genres : QStringList();
  }
  QVariant ItemDetails::criticRating() const {
    return m_item && m_item->criticRating ? QVariant(*m_item->criticRating) : QVariant();
  }

  QString ItemDetails::years() const {
    if (!m_item || !m_item->productionYear) return {};
    const QString start = QString::number(*m_item->productionYear);
    if (m_item->type != QLatin1String("Series")) return start;
    if (m_item->status == QLatin1String("Continuing")) return start + QStringLiteral("–");
    if (m_item->status == QLatin1String("Ended") && m_item->endDate.isValid() &&
        m_item->endDate.date().year() > *m_item->productionYear)
      return start + QStringLiteral("–") + QString::number(m_item->endDate.date().year());
    return start;
  }

  QString ItemDetails::seriesStatus() const {
    if (!m_item || m_item->type != QLatin1String("Series")) return {};
    return m_item->status;
  }

  QString ItemDetails::tagline() const {
    return m_item && !m_item->taglines.isEmpty() ? m_item->taglines.first() : QString();
  }

  QVariant ItemDetails::communityRating() const {
    return m_item && m_item->communityRating ? QVariant(*m_item->communityRating) : QVariant();
  }
  QString ItemDetails::officialRating() const {
    return m_item ? m_item->officialRating : QString();
  }
  qint64 ItemDetails::runTimeTicks() const {
    return m_item ? m_item->runTimeTicks.value_or(0) : 0;
  }
  QString ItemDetails::seriesId() const {
    return m_item ? m_item->seriesId : QString();
  }
  QString ItemDetails::seriesName() const {
    return m_item ? m_item->seriesName : QString();
  }
  QString ItemDetails::subtitle() const {
    if (!m_item || !is(*m_item, "Episode") || !m_item->indexNumber) return {};
    return episodeNumber(m_item->parentIndexNumber, m_item->indexNumber);
  }
  QVariant ItemDetails::indexNumber() const {
    return m_item && m_item->indexNumber ? QVariant(*m_item->indexNumber) : QVariant();
  }
  bool ItemDetails::played() const {
    return m_item && m_item->userData.played;
  }
  bool ItemDetails::favorite() const {
    return m_item && m_item->userData.isFavorite;
  }
  qint64 ItemDetails::playbackPositionTicks() const {
    return m_item ? m_item->userData.playbackPositionTicks : 0;
  }
  double ItemDetails::progress() const {
    return m_item ? progressOf(*m_item) : 0.0;
  }
  qint64 ItemDetails::resumePositionTicks() const {
    return m_target ? m_target->userData.playbackPositionTicks : 0;
  }
  QString ItemDetails::playTargetSubtitle() const {
    if (!m_target || !is(*m_target, "Episode") || !m_target->indexNumber) return {};
    return episodeNumber(m_target->parentIndexNumber, m_target->indexNumber);
  }
  qint64 ItemDetails::playTargetRunTimeTicks() const {
    return m_target ? m_target->runTimeTicks.value_or(0) : 0;
  }
  double ItemDetails::playTargetProgress() const {
    return m_target ? progressOf(*m_target) : 0.0;
  }

  QVariantList ItemDetails::people() const {
    QVariantList out;
    if (!m_item) return out;
    const int width = static_cast<int>(120 * m_options.devicePixelRatio);
    // Actors first, in the server's order (billing), then the crew.
    for (int pass = 0; pass < 2; ++pass) {
      for (const api::ItemPerson& person : m_item->people) {
        const bool actor = person.type == QLatin1String("Actor") || person.type == QLatin1String("GuestStar");
        if ((pass == 0) != actor) continue;
        QUrl image;
        if (!person.id.isEmpty() && !person.primaryImageTag.isEmpty()) {
          api::ImageRequest request;
          request.itemId = person.id;
          request.type = QStringLiteral("Primary");
          request.tag = person.primaryImageTag;
          request.maxWidth = width;
          image = m_client.imageUrl(request);
        }
        out.append(QVariantMap{{QStringLiteral("id"), person.id},
                               {QStringLiteral("name"), person.name},
                               {QStringLiteral("role"), actor ? person.role : person.type},
                               {QStringLiteral("imageUrl"), image}});
      }
    }
    return out;
  }
  QStringList ItemDetails::studios() const {
    return m_item ? m_item->studios : QStringList();
  }

  namespace {
    // "rus" -> "русский", "eng" -> "English"; unknown codes as they are.
    QString languageName(const QString& code) {
      if (code.isEmpty()) return {};
      const QLocale::Language language = QLocale::codeToLanguage(code, QLocale::AnyLanguageCode);
      if (language == QLocale::AnyLanguage || language == QLocale::C) return code;
      // English names itself after a country ("American English").
      QString name = language == QLocale::English ? QStringLiteral("English") : QLocale(language).nativeLanguageName();
      if (!name.isEmpty()) name[0] = name[0].toUpper();
      return name;
    }

    QStringList languagesOf(const std::optional<api::Item>& item, const char* type) {
      QStringList out;
      if (!item) return out;
      for (const api::ItemStream& stream : item->streams) {
        if (stream.type != QLatin1String(type)) continue;
        const QString name = languageName(stream.language);
        if (!name.isEmpty() && !out.contains(name)) out.append(name);
      }
      return out;
    }
  } // namespace

  QStringList ItemDetails::audioLanguages() const {
    return languagesOf(m_item, "Audio");
  }
  QStringList ItemDetails::subtitleLanguages() const {
    return languagesOf(m_item, "Subtitle");
  }
  QString ItemDetails::quality() const {
    if (!m_item) return {};
    return qualityBadges(m_item->streams).join(QStringLiteral(" · "));
  }

  QStringList qualityBadges(const QList<api::ItemStream>& streams) {
    QStringList parts;
    for (const api::ItemStream& stream : streams) {
      if (stream.type != QLatin1String("Video")) continue;
      const int width = stream.width.value_or(0);
      const int height = stream.height.value_or(0);
      // By width, so a wide film (1920x800) still reads as 1080p.
      if (width >= 3200 || height >= 2000)
        parts.append(QStringLiteral("4K"));
      else if (width >= 1800 || height >= 1000)
        parts.append(QStringLiteral("1080p"));
      else if (width >= 1200 || height >= 700)
        parts.append(QStringLiteral("720p"));
      else if (height > 0)
        parts.append(QStringLiteral("%1p").arg(height));
      // Dolby Vision first: a DV file with an HDR10 base plays as either.
      const QString range = stream.videoRangeType;
      if (range.startsWith(QLatin1String("DOVI")))
        parts.append(QStringLiteral("Dolby Vision"));
      else if (range == QLatin1String("HDR10Plus"))
        parts.append(QStringLiteral("HDR10+"));
      else if (range == QLatin1String("HDR10"))
        parts.append(QStringLiteral("HDR10"));
      else if (range == QLatin1String("HLG"))
        parts.append(QStringLiteral("HLG"));
      if (!stream.codec.isEmpty()) parts.append(stream.codec.toUpper());
      break;
    }
    for (const api::ItemStream& stream : streams) {
      if (stream.type != QLatin1String("Audio")) continue;
      if (stream.audioSpatialFormat == QLatin1String("DolbyAtmos") ||
          stream.profile.contains(QLatin1String("Atmos"), Qt::CaseInsensitive))
        parts.append(QStringLiteral("Dolby Atmos"));
      else if (stream.audioSpatialFormat == QLatin1String("DTSX"))
        parts.append(QStringLiteral("DTS:X"));
      if (stream.channels) {
        const int channels = *stream.channels;
        parts.append(channels == 6 ? QStringLiteral("5.1") : channels == 8 ? QStringLiteral("7.1")
                                                           : QStringLiteral("%1.0").arg(channels));
      }
      break;
    }
    return parts;
  }

  QVariantList ItemDetails::externalLinks() const {
    QVariantList out;
    if (!m_item) return out;
    for (const ExternalLink& link : library::externalLinks(m_item->type, m_item->providerIds, m_linkOptions))
      out.append(QVariantMap{{QStringLiteral("site"), link.site},
                             {QStringLiteral("label"), link.label},
                             {QStringLiteral("url"), link.url}});
    return out;
  }

  void ItemDetails::setLinkOptions(const ExternalLinkOptions& options) {
    m_linkOptions = options;
    Q_EMIT externalLinksChanged();
  }

  int ItemDetails::episodeCount() const {
    return m_item ? m_item->recursiveItemCount.value_or(0) : 0;
  }
  int ItemDetails::unplayedCount() const {
    return m_item ? m_item->userData.unplayedItemCount.value_or(0) : 0;
  }

  // --- Loading -------------------------------------------------------------

  void ItemDetails::begin() {
    if (m_pending++ == 0) Q_EMIT loadingChanged();
  }

  void ItemDetails::done() {
    if (m_pending > 0 && --m_pending == 0) Q_EMIT loadingChanged();
  }

  void ItemDetails::setError(const QString& text, bool notFound) {
    if (m_errorText == text && m_notFound == notFound) return;
    m_errorText = text;
    m_notFound = notFound;
    Q_EMIT errorTextChanged();
  }

  QList<ItemListModel::Entry> ItemDetails::entries(const QList<api::Item>& items,
                                                   bool episodes) const {
    const CardShape shape = episodes ? CardShape::Thumb : CardShape::Poster;
    const QSize pixels =
        cardImageSize(shape, episodes ? m_options.episodeWidth : m_options.posterWidth,
                      m_options.devicePixelRatio);
    QList<ItemListModel::Entry> out;
    for (const api::Item& item : items)
      out.append({item, cardImageUrl(m_client, item, shape, pixels)});
    return out;
  }

  void ItemDetails::reload() {
    const quint64 generation = ++m_generation;
    const bool wasLoading = loading();
    m_pending = 0;
    if (wasLoading) Q_EMIT loadingChanged();
    setError({});
    if (m_itemId.isEmpty()) return;
    // A different item clears the page; the same one keeps it until the
    // new answer arrives.
    if (m_item && m_item->id != m_itemId) {
      m_item.reset();
      m_seasons.setEntries({});
      m_episodes.setEntries({});
      m_similar.setEntries({});
      m_collections.setEntries({});
      m_extras.setEntries({});
      m_versionId.clear();
      Q_EMIT trailerChanged();
      Q_EMIT versionIdChanged();
      m_seasonId.clear();
      setTarget(std::nullopt);
      m_posterUrl = m_backdropUrl = m_logoUrl = QUrl();
      Q_EMIT itemChanged();
      Q_EMIT externalLinksChanged();
      Q_EMIT userDataChanged();
      Q_EMIT seasonIdChanged();
    }
    begin();
    m_client.itemDetails(m_itemId, this, [this, generation](api::Result<api::Item> result) {
      if (generation != m_generation) return;
      if (!result) {
        const api::ApiError& error = result.error();
        setError(library::errorText(error),
                 error.kind == api::ApiError::Kind::Http && error.httpStatus == 404);
        done();
        return;
      }
      showItem(result.value());
      loadChildren(generation);
      loadExtras(generation);
      done();
    });
  }

  void ItemDetails::showItem(const api::Item& item) {
    m_item = item;
    const qreal dpr = m_options.devicePixelRatio;
    m_posterUrl = cardImageUrl(m_client, item, CardShape::Poster,
                               cardImageSize(CardShape::Poster, m_options.posterWidth, dpr));
    m_backdropUrl = library::backdropUrl(
        m_client, item, cardImageSize(CardShape::Thumb, m_options.backdropWidth, dpr));
    m_logoUrl = library::logoUrl(m_client, item, static_cast<int>(600 * dpr));
    Q_EMIT itemChanged();
    Q_EMIT externalLinksChanged();
    Q_EMIT userDataChanged();
    if (isPlayable(item)) setTarget(item);
  }

  void ItemDetails::loadChildren(quint64 generation) {
    const api::Item& item = *m_item;
    if (is(item, "Movie") || is(item, "Series") || is(item, "Video")) {
      begin();
      m_client.similarItems(item.id, m_options.similarLimit, this,
                            [this, generation](api::Result<api::ItemPage> result) {
                              if (generation != m_generation) return;
                              if (result) m_similar.setEntries(entries(result->items, false));
                              done();
                            });
    }

    if (m_collectionIndex != nullptr && !is(item, "BoxSet") && !is(item, "Person")) {
      begin();
      m_collectionIndex->collectionsOf(item.id, this,
                                       [this, generation](const QList<api::Item>& collections) {
                                         if (generation != m_generation) return;
                                         m_collections.setEntries(entries(collections, false));
                                         done();
                                       });
    }

    const QString seriesId = is(item, "Series") ? item.id : item.seriesId;
    if (seriesId.isEmpty()) return;

    // Seasons for a series, a season or an episode, so the page can switch.
    begin();
    m_client.seasons(seriesId, this, [this, generation](api::Result<api::ItemPage> result) {
      if (generation != m_generation) return;
      if (!result) {
        setError(library::errorText(result.error()));
        done();
        return;
      }
      m_seasons.setEntries(entries(result->items, false));
      const api::Item& shown = *m_item;
      QString season;
      if (is(shown, "Season"))
        season = shown.id;
      else if (is(shown, "Episode"))
        season = shown.seasonId;
      if (season.isEmpty() && m_seasons.count() > 0)
        // A series shows the season of its next-up episode once that is
        // known; until then the one shown before a reload, or the first.
        season = m_seasonId.isEmpty() ? m_seasons.entry(0)->item.id : m_seasonId;
      if (!season.isEmpty()) showSeason(season);
      done();
    });

    if (is(item, "Series")) {
      begin();
      m_client.nextUpForSeries(seriesId, this,
                               [this, generation](api::Result<api::ItemPage> result) {
                                 if (generation != m_generation) return;
                                 if (result && !result->items.isEmpty()) {
                                   const api::Item next = result->items.front();
                                   setTarget(next);
                                   if (!next.seasonId.isEmpty()) selectSeason(next.seasonId);
                                 }
                                 done();
                               });
    }
  }

  void ItemDetails::selectSeason(const QString& seasonId) {
    if (m_seasonId == seasonId) return;
    showSeason(seasonId);
  }

  void ItemDetails::showSeason(const QString& seasonId) {
    if (m_seasonId != seasonId) {
      m_seasonId = seasonId;
      Q_EMIT seasonIdChanged();
    }
    if (m_item) loadEpisodes(m_generation, seasonId);
  }

  void ItemDetails::loadEpisodes(quint64 generation, const QString& seasonId) {
    const QString seriesId = is(*m_item, "Series") ? m_item->id : m_item->seriesId;
    if (seriesId.isEmpty() || seasonId.isEmpty()) return;
    begin();
    m_client.episodes(seriesId, seasonId, this,
                      [this, generation, seasonId](api::Result<api::ItemPage> result) {
                        if (generation != m_generation) return;
                        if (seasonId != m_seasonId) {
                          done();
                          return;
                        }
                        if (result) {
                          m_episodes.setEntries(entries(result->items, true));
                          chooseSeasonTarget();
                        } else {
                          setError(library::errorText(result.error()));
                        }
                        done();
                      });
  }

  void ItemDetails::chooseSeasonTarget() {
    if (!m_item) return;
    // A series without next-up (nothing started) plays its first episode; a
    // season plays its first unwatched one.
    const bool series = is(*m_item, "Series");
    const bool season = is(*m_item, "Season");
    if (!series && !season) return;
    if (series && m_target) return;
    std::optional<api::Item> pick;
    for (int row = 0; row < m_episodes.count(); ++row) {
      const api::Item& episode = m_episodes.entry(row)->item;
      if (!pick) pick = episode;
      if (season && !episode.userData.played) {
        pick = episode;
        break;
      }
    }
    if (pick) setTarget(pick);
  }

  void ItemDetails::setTarget(std::optional<api::Item> target) {
    m_target = std::move(target);
    Q_EMIT playTargetChanged();
  }

  // --- Actions -------------------------------------------------------------

  void ItemDetails::play() {
    if (m_target) Q_EMIT playRequested(m_target->id, 0, targetVersion());
  }

  void ItemDetails::resume() {
    if (m_target) Q_EMIT playRequested(m_target->id, resumePositionTicks(), targetVersion());
  }

  void ItemDetails::playEpisode(int row) {
    const auto* entry = m_episodes.entry(row);
    if (!entry) return;
    Q_EMIT playRequested(entry->item.id, entry->item.userData.playbackPositionTicks, QString());
  }

  QString ItemDetails::targetVersion() const {
    // The picked version belongs to this page's own film or episode, not to
    // the episode a series page plays.
    if (!m_item || !m_target || m_target->id != m_item->id) return {};
    return m_versionId;
  }

  void ItemDetails::loadExtras(quint64 generation) {
    const api::Item& item = *m_item;
    if (item.localTrailerCount + item.specialFeatureCount <= 0) {
      m_extras.setEntries({});
      Q_EMIT trailerChanged();
      return;
    }
    begin();
    m_client.extras(item.id, this, [this, generation](api::Result<api::ItemPage> result) {
      if (generation != m_generation) return;
      // Extras are a bonus: a failure leaves the page as it is.
      m_extras.setEntries(result ? entries(result->items, true) : QList<ItemListModel::Entry>{});
      Q_EMIT trailerChanged();
      done();
    });
  }

  bool ItemDetails::hasTrailer() const {
    if (!m_item) return false;
    if (!m_item->remoteTrailers.isEmpty()) return true;
    for (int row = 0; row < m_extras.count(); ++row)
      if (m_extras.entry(row)->item.extraType == QLatin1String("Trailer")) return true;
    return false;
  }

  QUrl ItemDetails::remoteTrailerUrl() const {
    if (!m_item || m_item->remoteTrailers.isEmpty()) return {};
    return QUrl(m_item->remoteTrailers.front());
  }

  bool ItemDetails::playTrailer() {
    for (int row = 0; row < m_extras.count(); ++row) {
      const api::Item& extra = m_extras.entry(row)->item;
      if (extra.extraType == QLatin1String("Trailer")) {
        Q_EMIT playRequested(extra.id, 0, QString());
        return true;
      }
    }
    return false;
  }

  void ItemDetails::playExtra(int row) {
    if (const auto* entry = m_extras.entry(row)) Q_EMIT playRequested(entry->item.id, 0, QString());
  }

  QVariantList ItemDetails::versions() const {
    QVariantList out;
    if (!m_item || m_item->versions.size() < 2) return out;
    for (const api::NamedId& version : m_item->versions)
      out.append(QVariantMap{{QStringLiteral("id"), version.id},
                             {QStringLiteral("name"), version.name.isEmpty() ? version.id : version.name}});
    return out;
  }

  void ItemDetails::setVersionId(const QString& id) {
    if (id == m_versionId) return;
    m_versionId = id;
    Q_EMIT versionIdChanged();
  }

  void ItemDetails::toggleFavorite() {
    if (!m_item) return;
    const QString id = m_item->id;
    const bool wanted = !m_item->userData.isFavorite;
    m_client.setFavorite(id, wanted, this, [this](api::Result<api::UserItemData> result) {
      if (!result) {
        setError(library::errorText(result.error()));
        return;
      }
      if (m_updates)
        m_updates->publish(result.value());
      else
        applyUserData(result.value());
    });
  }

  void ItemDetails::togglePlayed() {
    if (!m_item) return;
    api::UserItemData data = m_item->userData;
    data.itemId = m_item->id;
    data.played = !data.played;
    data.playbackPositionTicks = 0;
    auto finish = [this, data](api::Result<api::Empty> result) {
      if (!result) {
        setError(library::errorText(result.error()));
        return;
      }
      if (m_updates)
        m_updates->publish(data);
      else
        applyUserData(data);
      // A series' or season's episodes all change; the server sends them,
      // but the page reloads them itself in case the socket is down.
      if (m_item && (is(*m_item, "Series") || is(*m_item, "Season"))) reload();
    };
    if (data.played)
      m_client.markPlayed(data.itemId, this, finish);
    else
      m_client.markUnplayed(data.itemId, this, finish);
  }

  void ItemDetails::applyUserData(const api::UserItemData& data) {
    if (m_item && m_item->id == data.itemId) {
      m_item->userData = mergeUserData(m_item->userData, data);
      Q_EMIT userDataChanged();
    }
    if (m_target && m_target->id == data.itemId) {
      m_target->userData = mergeUserData(m_target->userData, data);
      Q_EMIT playTargetChanged();
    }
    m_seasons.applyUserData(data);
    m_episodes.applyUserData(data);
    m_similar.applyUserData(data);
    m_collections.applyUserData(data);
  }

} // namespace jfd::library
