#include <jfd/integrations/DiscordActivity.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStringList>
#include <QUrlQuery>

#include <cmath>
#include <cstdlib>

namespace jfd::integrations {

  namespace {
    // Kept at this path on the main branch of the public repository.
    const QString Logo = QStringLiteral(
        "https://raw.githubusercontent.com/DevLn737/jellyfin-desktop-next/83cdca40ecc3fb7d868938970999971ff8aac390/packaging/icons/jellyfin-desktop-next.png");
    // Discord refuses longer image addresses; links may be twice as long.
    constexpr int MaxUrl = 256;
    constexpr int MaxLinkUrl = 512;
    constexpr int MaxText = 128;
    constexpr int MaxLabel = 32;
    const QString Separator = QStringLiteral(" · ");

    QString clockText(qint64 ms) {
      const qint64 seconds = std::max<qint64>(0, ms) / 1000;
      const QLatin1Char zero('0');
      return seconds >= 3600 ? QStringLiteral("%1:%2:%3")
                                   .arg(seconds / 3600)
                                   .arg(seconds / 60 % 60, 2, 10, zero)
                                   .arg(seconds % 60, 2, 10, zero)
                             : QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, zero);
    }

    QString kindName(const PresenceInfo& info) {
      if (!info.detailsKnown) return QCoreApplication::translate("DiscordActivity", "Video");
      switch (info.kind) {
      case PresenceInfo::Kind::Episode: return QCoreApplication::translate("DiscordActivity", "Series");
      case PresenceInfo::Kind::Music: return QCoreApplication::translate("DiscordActivity", "Music");
      case PresenceInfo::Kind::LiveTv: return QCoreApplication::translate("DiscordActivity", "TV");
      case PresenceInfo::Kind::Audiobook: return QCoreApplication::translate("DiscordActivity", "Audiobook");
      case PresenceInfo::Kind::MusicVideo: return QCoreApplication::translate("DiscordActivity", "Music video");
      case PresenceInfo::Kind::Video: return QCoreApplication::translate("DiscordActivity", "Video");
      case PresenceInfo::Kind::Movie: break;
      }
      return QCoreApplication::translate("DiscordActivity", "Movie");
    }

    bool listening(PresenceInfo::Kind kind) {
      return kind == PresenceInfo::Kind::Music || kind == PresenceInfo::Kind::Audiobook;
    }

    bool usableUrl(const QUrl& url, int maxLength = MaxUrl) {
      return url.isValid() && url.scheme() == QStringLiteral("https") && !url.host().isEmpty() &&
             url.userInfo().isEmpty() && url.toString(QUrl::FullyEncoded).size() <= maxLength;
    }

    // The head clipped so that the tail parts, which are short and matter
    // (the group, the paused position), always fit after it.
    QString fitted(const QString& head, const QStringList& tail) {
      const QString end = tail.join(Separator);
      if (head.simplified().isEmpty()) return presenceText(end);
      if (end.isEmpty()) return presenceText(head);
      const int room = MaxText - static_cast<int>(end.size() + Separator.size());
      if (room < 2) return presenceText(end);
      return presenceText(head, room) + Separator + end;
    }

    // Up to `count` links: each choice in turn ("auto", "none" or a
    // provider); a provider that does not fit these links' kind is "auto".
    QList<PresenceLink> chosenLinks(const QList<PresenceLink>& links, const QStringList& choices, int count) {
      QList<PresenceLink> chosen;
      QStringList fitting;
      for (const PresenceLink& link : links) fitting << link.provider;
      const bool music = fitting.contains(QStringLiteral("lastfm")) || fitting.contains(QStringLiteral("musicbrainz"));
      auto fits = [music](const QString& provider) {
        const bool musical = provider == QLatin1String("lastfm") || provider == QLatin1String("musicbrainz");
        return musical == music;
      };
      auto usable = [](const PresenceLink& link) {
        return usableUrl(link.url, MaxLinkUrl) && !link.label.trimmed().isEmpty();
      };
      for (const QString& choice : choices) {
        if (chosen.size() >= count) break;
        if (choice == QLatin1String("none")) continue;
        if (choice != QLatin1String("auto") && fits(choice) && !links.isEmpty()) {
          // Chosen, but without an id for this item: no button.
          for (const PresenceLink& link : links)
            if (link.provider == choice && usable(link) && !chosen.contains(link)) {
              chosen.append(link);
              break;
            }
          continue;
        }
        for (const PresenceLink& link : links)
          if (usable(link) && !chosen.contains(link) && !choices.contains(link.provider)) {
            chosen.append(link);
            break;
          }
      }
      return chosen;
    }

    QString encodedUrl(const QUrl& url) {
      return url.toString(QUrl::FullyEncoded);
    }

    bool publicHost(const QString& host) {
      QHostAddress address;
      return !host.isEmpty() && !address.setAddress(host) && host.contains(QLatin1Char('.')) &&
             !host.endsWith(QStringLiteral(".localhost")) && !host.endsWith(QStringLiteral(".local")) &&
             !host.endsWith(QStringLiteral(".lan")) && !host.endsWith(QStringLiteral(".internal")) &&
             !host.endsWith(QStringLiteral(".home.arpa"));
    }
  } // namespace

  QString presenceText(const QString& text, int maxUnits) {
    QString clipped = text.simplified();
    // Discord counts characters; a UTF-16 limit holds for code points too.
    while (clipped.size() > maxUnits) clipped.chop(clipped.back().isLowSurrogate() ? 2 : 1);
    return clipped.trimmed();
  }

  bool presenceTextFits(const QString& text) {
    return text.toUcs4().size() >= 2 && text.size() <= MaxText;
  }

  QUrl publicPosterUrl(const QUrl& serverUrl, const QString& itemId, const QString& imageTag) {
    static const QRegularExpression identifier(QStringLiteral("^[A-Za-z0-9-]+$"));
    if (serverUrl.scheme() != QStringLiteral("https") || !publicHost(serverUrl.host().toLower())) return {};
    if (!identifier.match(itemId).hasMatch() || !identifier.match(imageTag).hasMatch()) return {};
    // Keeps reverse-proxy subpaths such as /jellyfin.
    QUrl url = serverUrl.adjusted(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment |
                                  QUrl::StripTrailingSlash);
    url.setPath(url.path() + QStringLiteral("/Items/%1/Images/Primary").arg(itemId));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("tag"), imageTag);
    query.addQueryItem(QStringLiteral("maxHeight"), QStringLiteral("512"));
    query.addQueryItem(QStringLiteral("quality"), QStringLiteral("90"));
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded).size() <= 256 ? url : QUrl();
  }

  QList<PresenceLink> presenceLinks(PresenceInfo::Kind kind, const QHash<QString, QString>& providerIds,
                                    const QString& artist, const QString& track) {
    static const QRegularExpression identifier(QStringLiteral("^[A-Za-z0-9-]+$"));
    static const QRegularExpression imdb(QStringLiteral("^tt[0-9]+$"));
    auto id = [&providerIds](const char* key) {
      // Provider names are compared without case: plugins differ.
      for (auto it = providerIds.begin(); it != providerIds.end(); ++it)
        if (it.key().compare(QLatin1String(key), Qt::CaseInsensitive) == 0) return it.value().trimmed();
      return QString();
    };
    QList<PresenceLink> links;
    auto add = [&links](const char* provider, const QString& label, const QString& url) {
      const QUrl parsed(url);
      if (usableUrl(parsed, MaxLinkUrl)) links.append({label, parsed, QLatin1String(provider)});
    };
    if (kind == PresenceInfo::Kind::Music) {
      if (const QString album = id("MusicBrainzAlbum"); identifier.match(album).hasMatch())
        add("musicbrainz", QStringLiteral("MusicBrainz"), QStringLiteral("https://musicbrainz.org/release/") + album);
      else if (const QString group = id("MusicBrainzReleaseGroup"); identifier.match(group).hasMatch())
        add("musicbrainz", QStringLiteral("MusicBrainz"),
            QStringLiteral("https://musicbrainz.org/release-group/") + group);
      if (!artist.trimmed().isEmpty() && !track.trimmed().isEmpty()) {
        // Last.fm writes spaces as "+" and escapes the rest.
        auto part = [](const QString& text) {
          return QString::fromLatin1(QUrl::toPercentEncoding(text.simplified(), " ")).replace(QLatin1Char(' '), QLatin1Char('+'));
        };
        add("lastfm", QStringLiteral("Last.fm"),
            QStringLiteral("https://www.last.fm/music/%1/_/%2").arg(part(artist), part(track)));
      }
      return links;
    }
    if (kind == PresenceInfo::Kind::LiveTv || kind == PresenceInfo::Kind::Audiobook ||
        kind == PresenceInfo::Kind::MusicVideo)
      return links;
    static const QRegularExpression number(QStringLiteral("^[0-9]+$"));
    const bool series = kind == PresenceInfo::Kind::Episode;
    const QString type = series ? QStringLiteral("show") : QStringLiteral("movie");
    const QString imdbId = id("Imdb");
    const bool hasImdb = imdb.match(imdbId).hasMatch();
    const QString tmdbId = id("Tmdb");
    const bool hasTmdb = number.match(tmdbId).hasMatch();
    if (const QString shikimori = id("Shikimori"); identifier.match(shikimori).hasMatch())
      add("shikimori", QStringLiteral("Shikimori"), QStringLiteral("https://shikimori.one/animes/") + shikimori);
    if (hasImdb) add("imdb", QStringLiteral("IMDb"), QStringLiteral("https://www.imdb.com/title/%1/").arg(imdbId));
    if (hasTmdb)
      add("tmdb", QStringLiteral("TMDB"),
          QStringLiteral("https://www.themoviedb.org/%1/%2").arg(series ? QStringLiteral("tv") : QStringLiteral("movie"), tmdbId));
    if (const QString anilist = id("AniList"); number.match(anilist).hasMatch())
      add("anilist", QStringLiteral("AniList"), QStringLiteral("https://anilist.co/anime/") + anilist);
    if (const QString mal = id("MyAnimeList"); number.match(mal).hasMatch())
      add("myanimelist", QStringLiteral("MyAnimeList"), QStringLiteral("https://myanimelist.net/anime/") + mal);
    // Letterboxd has films only, and finds them by their IMDb or TMDB id.
    if (!series && hasImdb)
      add("letterboxd", QStringLiteral("Letterboxd"), QStringLiteral("https://letterboxd.com/imdb/%1/").arg(imdbId));
    else if (!series && hasTmdb)
      add("letterboxd", QStringLiteral("Letterboxd"), QStringLiteral("https://letterboxd.com/tmdb/%1/").arg(tmdbId));
    // Trakt's search goes straight to the title for an IMDb or TMDB id.
    if (hasImdb)
      add("trakt", QStringLiteral("Trakt"), QStringLiteral("https://trakt.tv/search/imdb/%1?id_type=%2").arg(imdbId, type));
    else if (hasTmdb)
      add("trakt", QStringLiteral("Trakt"), QStringLiteral("https://trakt.tv/search/tmdb/%1?id_type=%2").arg(tmdbId, type));
    return links;
  }

  QStringList linkProviders() {
    return {QStringLiteral("shikimori"), QStringLiteral("imdb"), QStringLiteral("tmdb"),
            QStringLiteral("anilist"), QStringLiteral("myanimelist"), QStringLiteral("letterboxd"),
            QStringLiteral("trakt"), QStringLiteral("musicbrainz"), QStringLiteral("lastfm")};
  }

  QString joinScheme() {
    return QStringLiteral("jellyfin-desktop-next");
  }

  namespace {
    bool validId(const QString& id) {
      static const QRegularExpression guid(QStringLiteral("^[0-9A-Fa-f]{8}-?[0-9A-Fa-f]{4}-?[0-9A-Fa-f]{4}-?[0-9A-Fa-f]{4}-?[0-9A-Fa-f]{12}$"));
      return guid.match(id).hasMatch();
    }
  } // namespace

  QUrl joinPageUrl(const QString& serverId, const QString& groupId) {
    if (!validId(serverId) || !validId(groupId)) return {};
    // After "#": the page's host never sees the ids.
    return QUrl(QStringLiteral("https://devln737.github.io/jellyfin-plugins/join.html#server=%1&room=%2")
                    .arg(serverId.toLower(), groupId.toLower()));
  }

  std::optional<JoinLink> parseJoinLink(const QString& text) {
    const QUrl url(text.trimmed());
    if (url.scheme() != joinScheme() || url.host() != QLatin1String("join")) return std::nullopt;
    const QUrlQuery query(url);
    JoinLink link{query.queryItemValue(QStringLiteral("server")), query.queryItemValue(QStringLiteral("room"))};
    if (!validId(link.serverId) || !validId(link.groupId)) return std::nullopt;
    return link;
  }

  QString presencePart(const PresenceInfo& info) {
    using Kind = PresenceInfo::Kind;
    if (!info.detailsKnown || !info.playing) return {};
    const qint64 at = info.positionMs;
    for (const PresencePart& part : info.segments) {
      if (part.segment.isEmpty() || at < part.startMs || at >= part.endMs) continue;
      if (part.segment == QLatin1String("Intro")) return QCoreApplication::translate("DiscordActivity", "Opening");
      if (part.segment == QLatin1String("Outro")) return QCoreApplication::translate("DiscordActivity", "Credits");
      if (part.segment == QLatin1String("Recap")) return QCoreApplication::translate("DiscordActivity", "Recap");
      if (part.segment == QLatin1String("Preview")) return QCoreApplication::translate("DiscordActivity", "Preview");
    }
    if (info.kind != Kind::Movie) return {};
    // Chapters by start; the one that started last before the position.
    QString name;
    for (const PresencePart& part : info.chapters) {
      if (part.startMs > at) break;
      name = part.name.simplified();
    }
    // Names a file gives every chapter say nothing: "Chapter 3", "Глава 3",
    // "03", "00:12:30.000".
    static const QRegularExpression generic(
        QStringLiteral("^(?:(?:chapter|chap\\.?|глава|ch\\.?)\\s*)?[0-9]+$|^[0-9:.]+$"),
        QRegularExpression::CaseInsensitiveOption);
    return generic.match(name).hasMatch() ? QString() : name;
  }

  qint64 presenceStart(qint64 previousStart, qint64 positionMs, bool playing, qint64 nowMs, double rate) {
    if (!playing && previousStart > 0) return previousStart;
    if (!(rate > 0)) rate = 1.0;
    const double startMs = static_cast<double>(nowMs) - static_cast<double>(std::max<qint64>(0, positionMs)) / rate;
    const qint64 start = std::max<qint64>(1, std::llround(startMs / 1000.0));
    // Rounding and the position's own jitter move it by a second now and then.
    return previousStart > 0 && std::abs(start - previousStart) <= 2 ? previousStart : start;
  }

  QString presenceLogoUrl() {
    return Logo;
  }

  QJsonObject buildActivity(const PresenceInfo& info, qint64 start, const PresenceStyle& style) {
    using Kind = PresenceInfo::Kind;
    const bool known = info.detailsKnown;
    const bool episode = known && info.kind == Kind::Episode;
    const bool music = known && info.kind == Kind::Music;
    const bool audiobook = known && info.kind == Kind::Audiobook;
    const bool musicVideo = known && info.kind == Kind::MusicVideo;
    const bool live = known && info.kind == Kind::LiveTv;
    const bool listens = known && listening(info.kind);
    const QString title = (episode && !info.seriesName.trimmed().isEmpty() ? info.seriesName : info.title).simplified();
    if (title.isEmpty()) return {};

    const QString status = info.buffering ? QCoreApplication::translate("DiscordActivity", "Loading") : info.playing ? (listens ? QCoreApplication::translate("DiscordActivity", "Listening") : QCoreApplication::translate("DiscordActivity", "Watching")) : QCoreApplication::translate("DiscordActivity", "Paused");
    QString head; // The main part of the second line, clipped first.
    QString details = title;
    QString largeText = title;
    const QString kind = kindName(info);
    if (!style.showTitle) {
      details = kind;
      largeText = QStringLiteral("Jellyfin Desktop");
    } else if (!known) {
      // Not known yet what it is: only the title.
    } else if (episode) {
      QStringList number;
      if (info.season) number << QStringLiteral("S%1").arg(*info.season);
      if (info.episode) {
        QString e = QStringLiteral("E%1").arg(*info.episode);
        if (info.episodeEnd && *info.episodeEnd > *info.episode) e += QStringLiteral("–%1").arg(*info.episodeEnd);
        number << e;
      }
      QStringList line;
      line << (number.isEmpty() ? QCoreApplication::translate("DiscordActivity", "Series") : number.join(QLatin1Char(' ')));
      // The episode's own name, unless it only repeats the series. The
      // playing title can be "Series – Episode", so it is used only when the
      // item's own name is not known.
      QString name = info.episodeName.simplified();
      if (name.isEmpty() && !info.seriesName.isEmpty()) {
        name = info.title.simplified();
        const QString series = info.seriesName.simplified();
        for (const QString& dash : {QStringLiteral(" – "), QStringLiteral(" — "), QStringLiteral(" - ")})
          if (name.startsWith(series + dash)) {
            name = name.mid(series.size() + dash.size()).trimmed();
            break;
          }
      }
      if (!name.isEmpty() && name != title && !info.seriesName.isEmpty()) line << name;
      head = line.join(Separator);
      // The picture's tooltip: where the episode is in its season.
      if (info.episode && info.seasonEpisodeCount > 0 && *info.episode <= info.seasonEpisodeCount)
        largeText = QCoreApplication::translate("DiscordActivity", "Episode %1 of %2")
                        .arg(*info.episode)
                        .arg(info.seasonEpisodeCount);
    } else if (music || audiobook || musicVideo) {
      QStringList line;
      if (!info.artist.trimmed().isEmpty()) line << info.artist;
      if (!musicVideo && !info.album.trimmed().isEmpty()) line << info.album;
      head = line.isEmpty() ? kind : line.join(Separator);
      if (music && !info.album.trimmed().isEmpty()) largeText = info.album;
    } else if (live) {
      head = info.program.trimmed().isEmpty() ? QCoreApplication::translate("DiscordActivity", "Live") : info.program;
    } else {
      head = info.year > 0 ? kind + Separator + QString::number(info.year) : kind;
      QStringList more;
      if (info.year > 0) largeText += QStringLiteral(" (%1)").arg(info.year);
      if (!info.genres.isEmpty()) more << info.genres.mid(0, 2).join(QStringLiteral(", "));
      if (info.rating && *info.rating > 0) more << QStringLiteral("★ %1").arg(*info.rating, 0, 'f', 1);
      if (!more.isEmpty()) largeText += Separator + more.join(Separator);
    }
    QStringList tail;
    // The opening, the credits, a movie's chapter: changes a few times per item.
    if (style.showTitle)
      if (const QString part = presencePart(info); !part.isEmpty()) tail << part;
    // Discord adds "(3 of 10)" from the party.
    const bool together = info.groupSize > 1 && !listens;
    if (together) tail << QCoreApplication::translate("DiscordActivity", "Watching together");
    // Discord's timer cannot stop: when paused there is no timer, and the
    // position is in the text.
    const bool paused = !info.playing && !info.buffering;
    if (!info.playing) tail << (live ? status : status + Separator + clockText(info.positionMs));

    // Discord rejects a details line under two characters ("M", "9").
    details = presenceText(details);
    if (!presenceTextFits(details)) details = presenceText(details + Separator + kind);
    if (!presenceTextFits(details)) details = QStringLiteral("Jellyfin Desktop");

    QString image = Logo;
    if (style.showTitle) {
      if (usableUrl(info.externalPoster))
        image = encodedUrl(info.externalPoster);
      else if (usableUrl(info.poster))
        image = encodedUrl(info.poster);
    }
    QJsonObject assets{{QStringLiteral("large_image"), image}};
    largeText = presenceText(largeText);
    if (presenceTextFits(largeText)) assets.insert(QStringLiteral("large_text"), largeText);
    // With the app's icon as the picture, the same icon as a badge would
    // only repeat it.
    if (image != Logo) {
      assets.insert(QStringLiteral("small_image"), Logo);
      assets.insert(QStringLiteral("small_text"),
                    presenceText(QStringLiteral("Jellyfin Desktop") + Separator + status));
    }
    QJsonObject activity{{QStringLiteral("type"), listens ? 2 : 3},
                         {QStringLiteral("details"), details},
                         {QStringLiteral("assets"), assets},
                         {QStringLiteral("instance"), false}};
    const QString stateText = fitted(head, tail);
    if (presenceTextFits(stateText)) activity.insert(QStringLiteral("state"), stateText);
    if (!paused) {
      QJsonObject timestamps{{QStringLiteral("start"), static_cast<double>(start)}};
      const double rate = info.rate > 0 ? info.rate : 1.0;
      if (info.durationMs >= 1000 && !live) {
        const qint64 length = std::llround(static_cast<double>(info.durationMs) / 1000.0 / rate);
        timestamps.insert(QStringLiteral("end"), static_cast<double>(start + length));
      }
      activity.insert(QStringLiteral("timestamps"), timestamps);
    }
    if (together) {
      // The room's id, hashed: Discord only compares it.
      const QByteArray id =
          QCryptographicHash::hash("jfd-room:" + info.groupId.toUtf8(), QCryptographicHash::Sha256).toHex().left(32);
      activity.insert(QStringLiteral("party"),
                      QJsonObject{{QStringLiteral("id"), QString::fromLatin1(id)},
                                  {QStringLiteral("size"), QJsonArray{info.groupSize, std::max(info.groupSize, PartyMax)}}});
    }
    QJsonArray buttons;
    if (style.joinButton && info.groupSize >= 1)
      if (const QUrl join = joinPageUrl(style.serverId, info.groupId); join.isValid())
        buttons.append(QJsonObject{{QStringLiteral("label"), QCoreApplication::translate("DiscordActivity", "Join the room")},
                                   {QStringLiteral("url"), encodedUrl(join)}});
    if (style.showTitle) {
      // The member list says "Watching <title>" instead of the app's name.
      activity.insert(QStringLiteral("status_display_type"), 2);
      for (const PresenceLink& link : chosenLinks(info.links, style.links, 2 - static_cast<int>(buttons.size()))) {
        // Discord's limit for a button's label.
        const QString label = presenceText(link.label, MaxLabel);
        buttons.append(QJsonObject{{QStringLiteral("label"), label}, {QStringLiteral("url"), encodedUrl(link.url)}});
      }
      if (!buttons.isEmpty()) {
        // The title's link: the first link to the title, not "Join".
        for (const QJsonValue& button : buttons)
          if (!button.toObject().value(QStringLiteral("url")).toString().startsWith(QStringLiteral("https://devln737.github.io/"))) {
            activity.insert(QStringLiteral("details_url"), button.toObject().value(QStringLiteral("url")));
            break;
          }
      }
    }
    if (!buttons.isEmpty()) activity.insert(QStringLiteral("buttons"), buttons);
    return activity;
  }

} // namespace jfd::integrations
