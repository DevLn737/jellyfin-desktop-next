#pragma once

#include <jfd/api/Result.h>
#include <jfd/api/ServerTime.h>
#include <jfd/api/ServerVersion.h>

#include <QDateTime>
#include <QHash>
#include <QStringList>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <cstdint>
#include <optional>

// Typed views of the server responses this client uses. Only the fields the
// client reads are kept; parsing fails when a required field is missing and
// leaves optional ones empty, so a newer server with extra fields still works.
namespace jfd::api {

  struct PublicServerInfo {
    QString id;
    QString name;
    QString versionText;
    ServerVersion version;
    bool startupWizardCompleted = true;
  };

  struct UserInfo {
    QString id;
    QString name;
    QString serverId;
    bool hasPassword = true;
    // SyncPlay access policy: "CreateAndJoinGroups", "JoinGroups" or "None".
    QString syncPlayAccess;
    // Policy: may download original files (Items/{id}/Download), and may the
    // server transcode for this user (a compressed download needs that).
    // False when the answer has no Policy.
    bool enableContentDownloading = false;
    bool enableVideoPlaybackTranscoding = false;
    bool enableAudioPlaybackTranscoding = false;
    // Policy: an administrator, and may this user record Live TV (the
    // server's LiveTvManagement check passes for either).
    bool isAdministrator = false;
    bool enableLiveTvManagement = false;
    // The user's own settings on the server (Configuration), as Web sets
    // them. The server applies the rest itself (track languages and
    // subtitle mode through the sources' defaults, library order and
    // hidden libraries in UserViews, played items in Latest).
    // Libraries left out of "Latest" on the home screen.
    QStringList latestItemsExcludes;
    bool enableNextEpisodeAutoPlay = true;
  };

  struct AuthenticationResult {
    QString accessToken;
    QString serverId;
    QString sessionId;
    UserInfo user;
  };

  struct QuickConnectState {
    QString secret;
    QString code;
    bool authenticated = false;
  };

  struct UserItemData {
    // Set on the copies the server sends alone (favorite answers, the
    // UserDataChanged message); empty inside an item.
    QString itemId;
    std::int64_t playbackPositionTicks = 0;
    bool played = false;
    int playCount = 0;
    bool isFavorite = false;
    // Folders only: episodes or items not yet watched.
    std::optional<int> unplayedItemCount;
    std::optional<double> playedPercentage;
  };

  // One trickplay resolution of a media source: tiles of `tileWidth` x
  // `tileHeight` thumbnails, one thumbnail every `intervalMs`. Tile `n` holds
  // thumbnails n * tileWidth * tileHeight onwards, row by row.
  struct TrickplayInfo {
    int width = 0;
    int height = 0;
    int tileWidth = 0;
    int tileHeight = 0;
    int thumbnailCount = 0;
    int intervalMs = 0;
    int bandwidth = 0;

    int thumbnailsPerTile() const { return tileWidth * tileHeight; }
    int tileCount() const {
      const int perTile = thumbnailsPerTile();
      return perTile > 0 ? (thumbnailCount + perTile - 1) / perTile : 0;
    }
  };

  // Where the thumbnail for a playback position sits: tile image `tileIndex`,
  // and the pixel rectangle inside it.
  struct TrickplayFrame {
    int tileIndex = 0;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
  };

  // The frame shown at `positionMs`; nullopt when the info is empty.
  std::optional<TrickplayFrame> trickplayFrame(const TrickplayInfo& info, std::int64_t positionMs);

  // An artist as a track or album names them.
  struct NamedId {
    QString id;
    QString name;
  };

  // A person credited on an item (asked for with the People field).
  struct ItemPerson {
    QString id;
    QString name;
    // "Actor", "Director", "Writer", ...
    QString type;
    // The character, for an actor.
    QString role;
    QString primaryImageTag;
  };

  // A chapter of a video (the Chapters field): where it starts and its name.
  struct ItemChapter {
    std::int64_t startTicks = 0;
    QString name;
    // The chapter's picture (Images/Chapter/<index>), empty when the server
    // has none; index is the chapter's place in the server's list.
    QString imageTag;
    int index = 0;
  };

  // A stream of an item's default version, as an item listing describes it
  // (the MediaStreams field); enough for a details table.
  struct ItemStream {
    // "Video", "Audio", "Subtitle".
    QString type;
    QString codec;
    QString language;
    QString displayTitle;
    std::optional<int> width;
    std::optional<int> height;
    std::optional<int> channels;
    // Video: "SDR", "HDR10", "HDR10Plus", "HLG", "DOVI", "DOVIWithHDR10", ...
    QString videoRangeType;
    // Audio: "None", "DolbyAtmos", "DTSX".
    QString audioSpatialFormat;
    // Audio codec profile ("Dolby TrueHD + Dolby Atmos", "DTS-HD MA").
    QString profile;
  };

  struct Item {
    QString id;
    QString name;
    // Jellyfin BaseItemKind: "Movie", "Series", "Season", "Episode", ...
    QString type;
    QString mediaType;
    bool isFolder = false;
    QString seriesId;
    QString seriesName;
    QString seasonId;
    QString seasonName;
    std::optional<int> indexNumber;
    std::optional<int> parentIndexNumber;
    std::optional<int> productionYear;
    std::optional<std::int64_t> runTimeTicks;
    QString overview;
    QStringList genres;
    std::optional<double> communityRating;
    QString officialRating;
    // Views only: "movies", "tvshows", "music", "boxsets", ...
    QString collectionType;
    std::optional<int> childCount;
    // Series only: "Continuing" or "Ended", and when it ended (invalid:
    // unknown or still running).
    QString status;
    QDateTime endDate;
    // Detail pages: the film's taglines, and the critics' score (0..100,
    // Rotten Tomatoes on most servers).
    QStringList taglines;
    std::optional<double> criticRating;
    std::optional<double> primaryImageAspectRatio;
    // Image tags by type ("Primary", "Thumb", "Logo", "Banner"); backdrops
    // are a list of their own.
    QHash<QString, QString> imageTags;
    // BlurHashes by image tag, of every image type the item lists (its
    // parents' and series' images included): a blurred picture to show
    // while the image loads.
    QHash<QString, QString> blurHashes;
    QStringList backdropImageTags;
    QString primaryImageTag;
    // Images an episode or season borrows from its series.
    QString seriesPrimaryImageTag;
    QString parentBackdropItemId;
    QStringList parentBackdropImageTags;
    QString parentThumbItemId;
    QString parentThumbImageTag;
    // An episode's or season's series logo.
    QString parentLogoItemId;
    QString parentLogoImageTag;
    // Music: tracks carry their album and artists; artists and genres their
    // counts (the server leaves them out for other types).
    QString album;
    QString albumId;
    QString albumArtist;
    QString albumPrimaryImageTag;
    QStringList artists;
    QList<NamedId> artistItems;
    QList<NamedId> albumArtists;
    // ReplayGain-style gain in dB the server read from the file's tags.
    std::optional<double> normalizationGain;
    std::optional<int> songCount;
    std::optional<int> albumCount;
    // The entry of a playlist's item list (Playlists/{id}/Items); removing
    // an entry names it, not the track.
    QString playlistItemId;
    // Asked for with the Trickplay field: resolutions by media source id.
    QHash<QString, QList<TrickplayInfo>> trickplay;
    // Asked for on a detail page only (People, Studios, MediaStreams,
    // RecursiveItemCount).
    QList<ItemPerson> people;
    QStringList studios;
    QList<ItemStream> streams;
    std::optional<int> recursiveItemCount;
    QList<ItemChapter> chapters;
    // A detail page's versions of a film or episode (MediaSources: id and
    // name, such as "1080p" and "2160p"), its trailers on the web
    // (RemoteTrailers) and how many trailers and extras the server has.
    QList<NamedId> versions;
    QStringList remoteTrailers;
    int localTrailerCount = 0;
    int specialFeatureCount = 0;
    // What kind of extra this item is ("Trailer", "BehindTheScenes", ...).
    QString extraType;
    UserItemData userData;
    // IDs in other databases ("Imdb", "Tmdb", "MusicBrainzAlbum", ...); the
    // single-item request carries them.
    QHash<QString, QString> providerIds;
    // A live TV channel: what is on now (the single-item request), and
    // when it ends (invalid when the guide does not say).
    QString currentProgramName;
    QDateTime currentProgramEnd;
  };

  struct ItemPage {
    QList<Item> items;
    int totalRecordCount = 0;
    int startIndex = 0;
  };

  struct ItemFilters {
    QStringList genres;
    QList<int> years;
    QStringList officialRatings;
  };

  // A skippable part of an item (MediaSegments API, Jellyfin 10.10+).
  struct MediaSegment {
    QString id;
    QString itemId;
    // "Intro", "Outro", "Recap", "Preview", "Commercial", "Unknown".
    QString type;
    std::int64_t startTicks = 0;
    std::int64_t endTicks = 0;
  };

  struct MediaStream {
    // Index in the source's MediaStreams list (not an mpv track id).
    int index = -1;
    // "Video", "Audio", "Subtitle", ...
    QString type;
    QString codec;
    QString language;
    QString title;
    QString displayTitle;
    bool isDefault = false;
    bool isForced = false;
    bool isExternal = false;
    // Subtitles for the deaf and hard of hearing (SDH).
    bool isHearingImpaired = false;
    // "Encode", "Embed", "External", "Hls", "Drop" for subtitles.
    QString deliveryMethod;
    QString deliveryUrl;
    bool isExternalUrl = false;
    std::optional<double> realFrameRate;
    std::optional<double> averageFrameRate;
    std::optional<int> channels;
  };

  // A file attached to the source's container (MKV fonts for its ASS
  // subtitles). DeliveryUrl is server-relative.
  struct MediaAttachment {
    int index = -1;
    QString codec;
    QString fileName;
    QString mimeType;
    QString deliveryUrl;

    bool isFont() const;
  };

  struct MediaSource {
    QString id;
    // "File", "Http", ...
    QString protocol;
    QString path;
    QString container;
    QString eTag;
    bool supportsDirectPlay = false;
    bool supportsDirectStream = false;
    bool supportsTranscoding = false;
    QString transcodingUrl;
    // "http" or "hls".
    QString transcodingSubProtocol;
    std::optional<std::int64_t> runTimeTicks;
    // The file's size in bytes and its overall bitrate in bits per second,
    // when the server knows them (estimates for downloads).
    std::optional<std::int64_t> size;
    std::optional<std::int64_t> bitrate;
    std::optional<int> defaultAudioStreamIndex;
    std::optional<int> defaultSubtitleStreamIndex;
    // Headers the source needs. Not forwarded (see the contract's
    // authentication.requiredSourceHeaders), so a source with any is not
    // played directly.
    QJsonObject requiredHttpHeaders;
    QList<MediaStream> mediaStreams;
    QList<MediaAttachment> attachments;
    // Live TV: the stream PlaybackInfo opened (AutoOpenLiveStream). Reports
    // name it, and the server closes it when the Stopped report does.
    QString liveStreamId;
    // A live channel: no end, no seeking.
    bool isInfiniteStream = false;

    bool isLive() const { return isInfiniteStream || !liveStreamId.isEmpty(); }
  };

  struct PlaybackInfo {
    QList<MediaSource> mediaSources;
    QString playSessionId;
    // Set when the server refuses playback: "NotAllowed", "NoCompatibleStream",
    // "RateLimitExceeded".
    QString errorCode;
  };

  struct SyncPlayGroup {
    QString groupId;
    QString groupName;
    // "Idle", "Waiting", "Paused", "Playing".
    QString state;
    QStringList participants;
    std::optional<core::ServerInstant> lastUpdatedAt;
  };

  // GET RoomMembers, from the Room Members server plugin
  // (github.com/DevLn737/jellyfin-plugins): the members of our SyncPlay group, one per session,
  // with what each last reported. Stock Jellyfin has no such route.
  struct RoomMember {
    QString userName;
    QString deviceName;
    QString client;
    // Our own session.
    bool self = false;
    // The round trip the member last reported to the group (SyncPlay/Ping).
    std::int64_t pingMs = 0;
    // The group waits for this member.
    bool buffering = false;
    // What the member plays; empty and unset when it plays nothing.
    QString itemId;
    // The server's copy of the position. Between the member's reports the
    // server moves it on by itself, a second every second, so it is about
    // where the member was when the answer was made.
    std::optional<std::int64_t> positionTicks;
    // The position the member itself reported at positionUpdatedAt (Room
    // Members 1.1 and later).
    std::optional<std::int64_t> reportedPositionTicks;
    bool paused = true;
    std::optional<core::ServerInstant> positionUpdatedAt;
  };

  struct RoomMembers {
    // Empty when we are in no group (as the server sees it).
    QString groupId;
    // When the server made the answer, to age the positions with.
    std::optional<core::ServerInstant> serverTime;
    QList<RoomMember> members;
  };

  // One GetUtcTime round trip. Local monotonic times are taken immediately
  // before the request is sent and when the reply arrives; TimeSync in the
  // syncplay module turns samples into a core::ClockOffset.
  struct UtcTimeSample {
    core::LocalInstant requestSent;
    core::ServerInstant requestReception;
    core::ServerInstant responseTransmission;
    core::LocalInstant responseReceived;
  };

  namespace json {
    Result<PublicServerInfo> publicServerInfo(const QJsonObject& object);
    Result<UserInfo> user(const QJsonObject& object);
    Result<AuthenticationResult> authenticationResult(const QJsonObject& object);
    Result<QuickConnectState> quickConnectState(const QJsonObject& object);
    Result<Item> item(const QJsonObject& object);
    Result<ItemPage> itemPage(const QJsonObject& object);
    // A bare JSON array of items, as Items/Latest answers.
    Result<ItemPage> itemArray(const QJsonArray& array);
    // Items/{id}/RemoteImages: the first image's address, empty when none.
    Result<QUrl> firstRemoteImage(const QJsonObject& o);
    Result<UserItemData> userItemData(const QJsonObject& object);
    Result<ItemFilters> itemFilters(const QJsonObject& object);
    Result<QList<MediaSegment>> mediaSegments(const QJsonObject& object);
    Result<MediaStream> mediaStream(const QJsonObject& object);
    Result<MediaSource> mediaSource(const QJsonObject& object);
    Result<PlaybackInfo> playbackInfo(const QJsonObject& object);
    Result<SyncPlayGroup> syncPlayGroup(const QJsonObject& object);
    Result<RoomMembers> roomMembers(const QJsonObject& object);
  } // namespace json

} // namespace jfd::api
