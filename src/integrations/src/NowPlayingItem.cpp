#include <jfd/integrations/NowPlayingItem.h>

#include <jfd/api/JellyfinClient.h>

#include <QLoggingCategory>

#include <algorithm>

namespace jfd::integrations {

  namespace {
    // Large enough for the Windows overlay and desktop widgets.
    constexpr int PosterWidth = 512;
  } // namespace

  QString posterItemId(const api::Item& item) {
    if (item.type == QLatin1String("Episode") && !item.seriesId.isEmpty()) return item.seriesId;
    if (item.type == QLatin1String("Audio") && !item.albumId.isEmpty()) return item.albumId;
    return item.id;
  }

  NowPlayingDetails nowPlayingDetails(const api::Item& item, const api::JellyfinClient& client) {
    NowPlayingDetails details;
    details.item = core::ItemId(item.id.toStdString());
    details.name = item.name;
    details.year = item.productionYear.value_or(0);
    details.genres = item.genres;
    details.rating = item.communityRating;

    QString posterItem = item.id;
    QString posterTag = item.primaryImageTag;
    if (item.type == QLatin1String("Episode")) {
      details.kind = PresenceInfo::Kind::Episode;
      details.seriesName = item.seriesName;
      details.season = item.parentIndexNumber;
      details.episode = item.indexNumber;
      if (!item.seriesId.isEmpty() && !item.seriesPrimaryImageTag.isEmpty()) {
        posterItem = item.seriesId;
        posterTag = item.seriesPrimaryImageTag;
      }
    }

    const bool audiobook = item.type == QLatin1String("AudioBook");
    if (item.type == QLatin1String("Audio") || audiobook) {
      details.kind = audiobook ? PresenceInfo::Kind::Audiobook : PresenceInfo::Kind::Music;
      details.artist = item.artists.isEmpty() ? item.albumArtist : item.artists.join(QStringLiteral(", "));
      details.album = item.album;
      // The cover is the album's.
      if (!item.albumId.isEmpty() && !item.albumPrimaryImageTag.isEmpty()) {
        posterItem = item.albumId;
        posterTag = item.albumPrimaryImageTag;
      }
    }

    if (item.type == QLatin1String("MusicVideo")) {
      details.kind = PresenceInfo::Kind::MusicVideo;
      details.artist = item.artists.isEmpty() ? item.albumArtist : item.artists.join(QStringLiteral(", "));
    }
    // Home videos, trailers and recordings: not a movie on the card.
    if (item.type == QLatin1String("Video") || item.type == QLatin1String("Trailer") ||
        item.type == QLatin1String("Recording"))
      details.kind = PresenceInfo::Kind::Video;

    if (item.type == QLatin1String("TvChannel")) {
      details.kind = PresenceInfo::Kind::LiveTv;
      details.program = item.currentProgramName;
      details.programEnd = item.currentProgramEnd;
    }

    for (const api::ItemChapter& chapter : item.chapters)
      details.chapters.append({chapter.startTicks / 10'000, 0, QString(), chapter.name});

    // An episode's links are its series'; the app fills them in later.
    if (details.kind != PresenceInfo::Kind::Episode)
      details.links = presenceLinks(details.kind, item.providerIds, details.artist, item.name);

    if (!posterTag.isEmpty()) {
      api::ImageRequest poster;
      poster.itemId = posterItem;
      poster.tag = posterTag;
      poster.maxWidth = PosterWidth;
      details.artUrl = client.imageUrl(poster);
      details.publicPoster = publicPosterUrl(client.serverUrl(), posterItem, posterTag);
    }
    return details;
  }

} // namespace jfd::integrations

namespace jfd::integrations {

  namespace {
    Q_LOGGING_CATEGORY(lcNowPlaying, "jfd.integrations.nowplaying")

    constexpr int MaxRetryMs = 5 * 60 * 1000;
    // A channel without a guide is asked again this often.
    constexpr int ProgramUnknownMs = 5 * 60 * 1000;
    constexpr qint64 ProgramMaxMs = 6LL * 60 * 60 * 1000;
  } // namespace

  NowPlayingTracker::NowPlayingTracker(api::JellyfinClient& client, MediaSessionBridge& bridge, QObject* parent)
      : QObject(parent), m_client(client), m_bridge(bridge) {
    m_retry.setSingleShot(true);
    m_program.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &NowPlayingTracker::fetch);
    connect(&m_program, &QTimer::timeout, this, &NowPlayingTracker::refreshProgram);
  }

  void NowPlayingTracker::follow(const QString& itemId) {
    if (itemId.isEmpty() || itemId == m_item) return;
    m_item = itemId;
    m_failures = 0;
    m_retry.stop();
    m_program.stop();
    fetch();
  }

  void NowPlayingTracker::setPresence(bool discord, bool poster) {
    m_discord = discord;
    m_poster = poster;
    fetchPresence();
  }

  void NowPlayingTracker::refresh() {
    if (!m_details) return;
    if (complete) complete(*m_details);
    m_bridge.setDetails(*m_details);
  }

  void NowPlayingTracker::fetch() {
    const QString id = m_item;
    if (id.isEmpty()) return;
    m_client.item(id, this, [this, id](api::Result<api::Item> result) {
      // Another item plays now: its own request answers for it.
      if (id != m_item) return;
      if (!result) {
        qCInfo(lcNowPlaying) << "No details for the item that plays:" << result.error().message;
        const qint64 delay = std::min<qint64>(MaxRetryMs, qint64(m_retryDelayMs) << std::min(m_failures, 16));
        ++m_failures;
        m_retry.start(static_cast<int>(delay));
        return;
      }
      m_failures = 0;
      m_source = *result;
      NowPlayingDetails details = nowPlayingDetails(*result, m_client);
      if (complete) complete(details);
      m_details = details;
      m_presenceAsked = false;
      m_posterAsked = false;
      m_bridge.setDetails(std::move(details));
      fetchPresence();
      scheduleProgram();
    });
  }

  void NowPlayingTracker::amend(const QString& item, const std::function<void(NowPlayingDetails&)>& change) {
    if (!m_details || m_item != item || m_details->item != core::ItemId(item.toStdString())) return;
    change(*m_details);
    m_bridge.setDetails(*m_details);
  }

  void NowPlayingTracker::fetchPresence() {
    if (!m_discord || !m_source || m_source->id != m_item) return;
    const api::Item item = *m_source;
    const QString id = item.id;
    if (!m_presenceAsked) {
      m_presenceAsked = true;
      m_client.ancestors(id, this, [this, id](api::Result<api::ItemPage> result) {
        if (!result) {
          qCInfo(lcNowPlaying) << "No library for the item that plays:" << result.error().message;
          return;
        }
        QStringList ids;
        for (const api::Item& folder : result->items) ids.append(folder.id);
        amend(id, [&ids](NowPlayingDetails& details) {
          details.libraryIds = ids;
          details.librariesKnown = true;
        });
      });
      if (item.type == QLatin1String("Episode") && !item.seriesId.isEmpty())
        m_client.item(item.seriesId, this, [this, id](api::Result<api::Item> series) {
          if (!series) return;
          const auto links = presenceLinks(PresenceInfo::Kind::Episode, series->providerIds);
          amend(id, [&links](NowPlayingDetails& details) { details.links = links; });
        });
      // "Episode 5 of 12": the season's number of episodes.
      if (item.type == QLatin1String("Episode") && !item.seasonId.isEmpty())
        m_client.item(item.seasonId, this, [this, id](api::Result<api::Item> season) {
          if (!season || !season->childCount || *season->childCount <= 0) return;
          const int count = *season->childCount;
          amend(id, [count](NowPlayingDetails& details) { details.seasonEpisodeCount = count; });
        });
      // The opening, the credits: named on the card while they play.
      if (item.type != QLatin1String("TvChannel"))
        m_client.mediaSegments(id, this, [this, id](api::Result<QList<api::MediaSegment>> result) {
          if (!result) return;
          QList<PresencePart> segments;
          for (const api::MediaSegment& segment : *result)
            if (segment.endTicks > segment.startTicks)
              segments.append({segment.startTicks / 10'000, segment.endTicks / 10'000, segment.type, QString()});
          amend(id, [&segments](NowPlayingDetails& details) { details.segments = segments; });
        });
    }
    if (m_poster && !m_posterAsked && item.type != QLatin1String("TvChannel")) {
      m_posterAsked = true;
      m_client.remoteImage(posterItemId(item), QStringLiteral("Primary"), this, [this, id](api::Result<QUrl> poster) {
        if (!poster || poster->isEmpty()) return;
        const QUrl url = *poster;
        amend(id, [&url](NowPlayingDetails& details) { details.externalPoster = url; });
      });
    }
  }

  void NowPlayingTracker::scheduleProgram() {
    m_program.stop();
    if (!m_details || m_details->kind != PresenceInfo::Kind::LiveTv) return;
    qint64 delay = ProgramUnknownMs;
    if (m_details->programEnd.isValid())
      // A little after the end, so the guide has moved on.
      delay = QDateTime::currentDateTimeUtc().msecsTo(m_details->programEnd) + 5000;
    m_program.start(static_cast<int>(std::clamp<qint64>(delay, m_programDelayMs, ProgramMaxMs)));
  }

  void NowPlayingTracker::refreshProgram() {
    const QString id = m_item;
    m_client.item(id, this, [this, id](api::Result<api::Item> result) {
      if (id != m_item) return;
      if (result) {
        const QString program = result->currentProgramName;
        const QDateTime end = result->currentProgramEnd;
        amend(id, [&program, &end](NowPlayingDetails& details) {
          details.program = program;
          details.programEnd = end;
        });
      }
      scheduleProgram();
    });
  }

} // namespace jfd::integrations
