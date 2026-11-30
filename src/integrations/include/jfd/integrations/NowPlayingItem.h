#pragma once

#include <jfd/api/Models.h>
#include <jfd/integrations/MediaSessionBridge.h>

#include <QObject>
#include <QTimer>

#include <functional>
#include <optional>

namespace jfd::api {
  class JellyfinClient;
}

namespace jfd::integrations {

  // The details of a library item for the media controls and Discord. For an
  // episode the poster is its series'. The queue flags are left false.
  NowPlayingDetails nowPlayingDetails(const api::Item& item, const api::JellyfinClient& client);

  // The item whose poster stands for this one: an episode's series, a
  // track's album, else the item itself.
  QString posterItemId(const api::Item& item);

  // Asks the server for the details of the item that plays and gives them
  // to the bridge: a reply for an item that no longer plays is dropped, a
  // failed request is tried again later, a live TV channel is asked again
  // when its programme ends. What only Discord needs (the library, to hide
  // it; the series' links; a provider's poster) is asked for only while
  // Discord (and its poster) is on, also when it is turned on mid-play.
  // No Q_OBJECT, as MediaSessionBridge.
  class NowPlayingTracker final : public QObject {
  public:
    NowPlayingTracker(api::JellyfinClient& client, MediaSessionBridge& bridge, QObject* parent = nullptr);

    // The snapshot's item; empty (nothing plays) keeps the last details.
    void follow(const QString& itemId);
    void setPresence(bool discord, bool poster);
    // Publishes the details again, after complete would give other answers.
    void refresh();

    // Fills in what only the app knows (the music queue's next and previous).
    std::function<void(NowPlayingDetails&)> complete;

    const std::optional<NowPlayingDetails>& details() const { return m_details; }
    const QString& item() const { return m_item; }

    // The first retry after a failed request; each next one waits twice
    // as long, up to five minutes.
    void setRetryDelay(int ms) { m_retryDelayMs = ms; }
    // The shortest wait before a live channel is asked again.
    void setProgramCheckDelay(int ms) { m_programDelayMs = ms; }

  private:
    void fetch();
    void fetchPresence();
    void refreshProgram();
    void scheduleProgram();
    void amend(const QString& item, const std::function<void(NowPlayingDetails&)>& change);

    api::JellyfinClient& m_client;
    MediaSessionBridge& m_bridge;
    QString m_item;
    std::optional<api::Item> m_source;
    std::optional<NowPlayingDetails> m_details;
    bool m_discord = false;
    bool m_poster = false;
    bool m_presenceAsked = false;
    bool m_posterAsked = false;
    int m_failures = 0;
    int m_retryDelayMs = 10'000;
    int m_programDelayMs = 30'000;
    QTimer m_retry;
    QTimer m_program;
  };

} // namespace jfd::integrations
