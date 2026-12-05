#pragma once

#include <jfd/api/Models.h>
#include <jfd/api/Playback.h>
#include <jfd/core/MediaBackend.h>

#include <QList>
#include <QString>
#include <QUrl>

#include <cstdint>
#include <map>
#include <optional>
#include <variant>
#include <vector>

// The audio and subtitle tracks of one playing stream, named by Jellyfin's
// stream index, and what it takes to select one in mpv.
//
// Embedded tracks map to mpv track ids by their order among embedded streams
// of the same type (api::embeddedTrackId). External subtitles and audio are
// added to mpv on first selection; mpv adds asynchronously and selects the
// track it added, so a reply for a selection that was changed in the meantime
// re-asserts the current choice instead of switching to the late track.
// Selecting a track the transcoded stream does not carry needs the stream to
// be reopened with new stream indices.
namespace jfd::playback {

  using core::TrackKind;

  struct TrackInfo {
    int streamIndex = -1;
    TrackKind kind = TrackKind::Audio;
    QString title;
    QString language;
    QString codec;
    bool isDefault = false;
    bool isForced = false;
    bool isExternal = false;
    // Subtitles for the deaf and hard of hearing (SDH).
    bool isHearingImpaired = false;
    // The stream's own name (Title), without the language and codec the
    // server adds to `title` (DisplayTitle); empty when it has none.
    QString name;
    // Audio channels (6 for 5.1), when the server knows them.
    std::optional<int> channels;
  };

  // A track as mpv lists it (track-list): its id, and the stream index in the
  // file when the demuxer gives one (ff-index).
  struct PlayerTrack {
    int id = 0;
    TrackKind kind = TrackKind::Audio;
    std::optional<int> fileIndex;
    QString language;
  };

  namespace command {
    // Select an mpv track, or disable the type.
    struct Select {
      TrackKind kind = TrackKind::Audio;
      std::optional<int> trackId;
    };
    // Add an external file to mpv; reply with trackAdded/trackFailed(key).
    struct Add {
      std::uint64_t key = 0;
      core::ExternalTrack track;
    };
    // The stream must be requested again with these indices (-1: no
    // subtitles), keeping the position.
    struct Reopen {
      std::optional<int> audioStreamIndex;
      int subtitleStreamIndex = -1;
    };
  } // namespace command

  using Command = std::variant<command::Select, command::Add, command::Reopen>;

  class TrackTable {
  public:
    TrackTable() = default;
    TrackTable(const api::MediaSource& source, const api::PlaybackStream& stream);

    QList<TrackInfo> tracks(TrackKind kind) const;

    // The stream index chosen for a type; empty for none (subtitles off).
    std::optional<int> selected(TrackKind kind) const;

    // The server's defaults (DefaultAudioStreamIndex and
    // DefaultSubtitleStreamIndex), or the indices the stream was opened with.
    std::vector<Command> selectInitial(std::optional<int> audio, std::optional<int> subtitle);

    // Selects a track by stream index; empty disables the type. An unknown
    // index changes nothing.
    std::vector<Command> select(TrackKind kind, std::optional<int> streamIndex);

    // Checks the order-based ids of embedded tracks against the file as mpv
    // opened it. A track moves to another id only on clear evidence: mpv's
    // track at the order-based id has another language, and exactly one
    // track of that type has the stream's index in the file and the
    // stream's language. Selects again where the chosen track moved.
    std::vector<Command> verifyEmbedded(const QList<PlayerTrack>& tracks);

    std::vector<Command> trackAdded(std::uint64_t key, int trackId);
    std::vector<Command> trackFailed(std::uint64_t key);
    // The type of a pending add, empty for an unknown key.
    std::optional<TrackKind> pendingKind(std::uint64_t key) const;

    // Tracks that failed to load are left out of menus.
    bool failed(int streamIndex) const;
    // Whether the chosen track of this type is an external file still
    // loading (the server may take minutes to extract a subtitle).
    bool loading(TrackKind kind) const;
    // An external file is asked for this many times before it counts as
    // failed: a server still extracting it, behind a proxy that gave up
    // (504), usually has it the second time.
    static constexpr int MaxAttempts = 2;

  private:
    struct Entry {
      TrackInfo info;
      // mpv track id once known: embedded from the start, external once added.
      std::optional<int> trackId;
      // Embedded only: the stream's index in the file (the server numbers
      // external files before the embedded streams).
      int fileIndex = -1;
      std::optional<QUrl> url;
      QString deliveryMethod;
      // Present in the stream mpv plays (always, unless transcoded).
      bool inStream = true;
      // A transcode's subtitle drawn into the picture by the server.
      bool burnedIn = false;
      bool failed = false;
      int failures = 0;
      std::uint64_t pendingKey = 0;
    };

    Entry* find(TrackKind kind, int streamIndex);
    const Entry* find(TrackKind kind, int streamIndex) const;
    std::vector<Command> apply(TrackKind kind);

    bool m_transcoded = false;
    std::vector<Entry> m_entries;
    std::optional<int> m_audio;
    std::optional<int> m_subtitle;
    std::map<std::uint64_t, std::pair<TrackKind, int>> m_pending;
    std::uint64_t m_nextKey = 1;
  };

} // namespace jfd::playback
