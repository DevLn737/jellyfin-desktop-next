#pragma once

#include <jfd/integrations/AppImageUpdater.h>
#include <jfd/integrations/DiscordPresence.h>
#include <jfd/integrations/MediaSessionBridge.h>
#include <jfd/integrations/MsiUpdater.h>
#include <jfd/integrations/NowPlayingItem.h>
#include <jfd/integrations/UpdateChecker.h>
#include <jfd/platform/MediaControls.h>
#include <jfd/platform/SleepInhibitor.h>
#include <jfd/session/SessionHub.h>

#include <QNetworkAccessManager>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

class QQmlEngine;
class QQuickWindow;

namespace jfd::api {
  class JellyfinClient;
}

namespace jfd::desktop {

  struct AppServices;

  // The system media controls (SMTC, MPRIS), sleep inhibition while video
  // plays, Discord Rich Presence, the update check and the in-place update (AppImage, MSI),
  // fed from the session.
  struct IntegrationServices {
    QNetworkAccessManager network;
    std::unique_ptr<platform::MediaControls> mediaControls;
    std::unique_ptr<platform::SleepInhibitor> sleepInhibitor;
    integrations::DiscordPresence presence;
    std::unique_ptr<integrations::UpdateChecker> updates;
    // Linux: the AppImage updater; Windows: the MSI updater. Only one exists.
    std::unique_ptr<integrations::AppImageUpdater> appImage;
    std::unique_ptr<integrations::MsiUpdater> msi;
    // Set by the updater that exists; empty until startIntegrations.
    std::function<bool()> updateSupported;
    std::function<void(const integrations::Release&)> prepareUpdate;
    // The version downloaded and checked, or empty.
    std::function<QString()> readyVersion;
    // Offers the downloaded update again (playback ended).
    std::function<void()> offerReadyUpdate;
    // Something plays or this client is in a group: no update restarts it.
    bool busy = false;
    // A downloaded update waits for playback to end before it is offered.
    bool offerWhenIdle = false;
    // "Check for updates" in the settings: the result is said in the toast,
    // also when there is nothing new or the check failed.
    bool manualCheck = false;
    // Set by connectIntegrations; the controls' commands go nowhere before.
    integrations::MediaSessionBridge::Post post;
    std::unique_ptr<integrations::MediaSessionBridge> bridge;
    // Asks for the details of the item that plays; after the bridge, which
    // it feeds, so it is released first.
    std::unique_ptr<integrations::NowPlayingTracker> nowPlaying;
    // Fills in what only the app knows (the music queue's next and previous).
    std::function<void(integrations::NowPlayingDetails&)> completeDetails;
    // Last: released first, before what its handler uses.
    session::SessionHub::Subscription subscription;
  };

  // Creates the services and follows the Discord setting.
  void installIntegrations(AppServices& services, QQmlEngine& engine);

  // A link the app was opened with (jellyfin-desktop-next://join?...,
  // from the Discord card's "Join" button) among the arguments: joins that
  // room when signed in to its server (waiting for a saved session to sign
  // in), or says why not. False when there is no such link.
  bool openJoinLink(AppServices& services, QQuickWindow& window, const QStringList& arguments);

  // Publishes the details of the item that plays again, after
  // completeDetails would give other answers (the music queue changed).
  void refreshDetails(AppServices& services);

  // Feeds the session's snapshots to the bridge and its commands back to
  // post; asks the server for each new item's details (series, poster).
  void connectIntegrations(AppServices& services, session::SessionHub& hub,
                           integrations::MediaSessionBridge::Post post, api::JellyfinClient& client);

  // After the window loads: media controls belong to it (SMTC needs its
  // handle), and a newer release is shown in its toast. checkForUpdates is
  // false in the smoke test.
  void startIntegrations(AppServices& services, QQuickWindow& window, bool checkForUpdates);

} // namespace jfd::desktop
