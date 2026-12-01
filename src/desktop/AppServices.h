#pragma once

#include <jfd/platform/CredentialStore.h>
#include <jfd/settings/Settings.h>
#include <jfd/settings/SettingsRegistry.h>

#include <QString>

#include <functional>
#include <memory>
#include <optional>

class QQmlEngine;
class QQuickWindow;

namespace jfd::api {
  class JellyfinClient;
  class SessionSocket;
  struct SessionCapabilities;
} // namespace jfd::api

namespace jfd::account {
  class Account;
  class SignIn;
} // namespace jfd::account

namespace jfd::library {
  class HomeSections;
}

namespace jfd::media {
  class MpvPlayer;
}

namespace jfd::music {
  class MusicPlayer;
}

namespace jfd::ui {
  class MusicUi;
}

namespace jfd::session {
  class GroupModel;
  class RoomsModel;
  class SessionRuntime;
} // namespace jfd::session

namespace jfd::playback {
  class ReportSink;
}

namespace jfd::api {
  struct Lyrics;
}

namespace jfd::ui {
  class AppSettings;
  class LibraryUi;
  class Navigator;
  class PlayerModel;
} // namespace jfd::ui

namespace jfd::desktop {

  struct DownloadServices;
  struct IntegrationServices;
  struct LibraryServices;
  struct RemoteServices;

  // The composition root: every long-lived service of the application,
  // created in startup order and destroyed in reverse.
  //
  // Each module that takes part gives one function, called from main.cpp
  // in the marked places:
  //   bool register<Module>Settings(settings::SettingsRegistry&);   // before settings open
  //   void install<Module>(AppServices&, QQmlEngine&);              // before the window loads
  // An install function creates the module's services, keeps them in its
  // own member here, registers its QML pages with the navigator and its
  // singletons with the engine.
  struct AppServices {
    settings::SettingsRegistry settingsRegistry;
    std::unique_ptr<settings::Settings> settings;

    // QML singletons, owned by the engine.
    ui::Navigator* navigator = nullptr;
    ui::AppSettings* appSettings = nullptr;

    QString logDirectory;
    // The graphics API and GPU Qt renders on; set by startEffects when the
    // scene graph is up, for the diagnostic report.
    QString graphicsDescription;
    // Downloaded images; empty keeps them in memory only.
    QString cacheDirectory;
    // The smoke test's temporary profile: nothing goes to the system
    // credential store.
    bool isolatedProfile = false;
    // The previous session ended without a clean exit (startCrashGuard),
    // and what its marker said (version, start time).
    bool previousSessionCrashed = false;
    QString previousSessionInfo;

    // The server connection as one user (installLibrary): client, socket,
    // saved servers and tokens, sign-in, and the user scope each module
    // registers its per-user state with (account->scope()). Declared before
    // everything that holds the client, so it goes last.
    std::unique_ptr<account::Account> account;
    // The library's models and screens (installLibrary), on the account.
    std::shared_ptr<LibraryServices> library;
    api::JellyfinClient* client = nullptr;
    api::SessionSocket* socket = nullptr;
    account::SignIn* signIn = nullptr;
    // Play and Watch together from the library screens go to the handlers
    // set on it (setPlayHandler, setWatchTogetherHandler).
    ui::LibraryUi* libraryUi = nullptr;
    // The rows of the home screen: modules add theirs with
    // homeSections->add(...) ("music.recent"). The cards'
    // type picks the page they open (LibraryUi::routeFor).
    library::HomeSections* homeSections = nullptr;

    // Playback (installSession): one mpv player and the session on it,
    // on the library's client and socket. The group and player modules
    // use these.
    std::shared_ptr<media::MpvPlayer> player;
    std::shared_ptr<session::SessionRuntime> session;
    // Offline downloads (installDownloads): the catalog, the queue, the
    // copies the launcher plays and the watch journal. The player models
    // report through its journal, so it is declared before them and goes
    // after them.
    std::shared_ptr<DownloadServices> downloads;
    // The player screen's model (installPlayer), on the session above.
    std::unique_ptr<ui::PlayerModel> playerModel;
    // Watching together (installGroup): the group page's model, on the
    // session. Declared after it so it goes first. The rooms list on the
    // group model, declared after it so it goes before it.
    std::unique_ptr<session::GroupModel> group;
    std::unique_ptr<session::RoomsModel> rooms;

    // Music (installMusic): the queue and player on the session above, and
    // the screens' lists. Declared after the session so they go first.
    std::unique_ptr<music::MusicPlayer> music;
    std::unique_ptr<ui::MusicUi> musicUi;
    // Remote control from the server and --command (installSession);
    // released before the session it posts to.
    std::shared_ptr<RemoteServices> remote;

    // installIntegrations; complete in main.cpp, which destroys it.
    std::unique_ptr<IntegrationServices> integrations;
  };

  // The shell and settings screen: connects AppSettings to the store,
  // registers the settings page and the placeholder, and handles the
  // diagnostics actions.
  void installShell(AppServices& services, QQmlEngine& engine);

  // The Ctrl+K commands of the shell itself: Go back and one "Open <name>"
  // for each sidebar destination (kept in step with the sidebar). Needs
  // installShell.
  void installCommands(AppServices& services, QQmlEngine& engine);

  // After the window loads: starts the frame and process statistics and
  // saves a diagnostic report when Settings > Save diagnostic report is
  // pressed (reports go to <logDirectory>/reports, the last five are kept).
  void installDiagnostics(AppServices& services, QQuickWindow& window);

  // Right after the log file starts: writes the "running" marker (a marker
  // left by the previous session means it did not exit cleanly: that is
  // logged, its log is kept in <logDirectory>/crashes and the report says
  // so) and installs the crash handler, which writes a minidump (Windows)
  // or a backtrace (Linux) into <logDirectory>/crashes. The newest five
  // crashes keep their files.
  void startCrashGuard(AppServices& services);
  // At a clean exit: removes the marker.
  void endCrashGuard(const AppServices& services);

  // After the window loads: sets Theme.reducedEffects from the "Simplified
  // effects" setting; on automatic, from the GPU the window renders on.
  void startEffects(AppServices& services, QQmlEngine& engine, QQuickWindow& window);

  // The device id the server knows this installation by.
  bool registerLibrarySettings(settings::SettingsRegistry& registry);
  // Sign-in, home, library, item and search pages, the image provider, and
  // the server connection. Signs in with the saved session when there is
  // one; otherwise the navigator is left empty for the login page.
  void installLibrary(AppServices& services, QQmlEngine& engine);

  // The mpv player and the playback session. Reports this client's
  // capabilities (SyncPlay playback rates, the device profile) whenever
  // a sign-in completes, so the session socket registers with them.
  // Needs installLibrary.
  void installSession(AppServices& services);

  // Remote control (RemoteInstall.cpp): the server's Play, Playstate and
  // GeneralCommand messages and the second start's --command, on the
  // session, the player, the music player and the group model, which may be
  // installed later. installSession installs it, so the capabilities it
  // reports already say what the client can be asked to do.
  void installRemote(AppServices& services);
  // SupportsMediaControl and SupportedCommands; nothing before installRemote.
  void applyRemoteCapabilities(const AppServices& services, api::SessionCapabilities& capabilities);
  // remote/allowServerControl changed.
  void setRemoteEnabled(AppServices& services, bool enabled);
  // After the window loads: DisplayMessage's toasts, ToggleFullscreen, and
  // MoveUp ... Back and SendString through a ui::InputRouter on the window.
  void startRemote(AppServices& services, QQuickWindow& window);
  // After the window loads: the server's notices on the session socket
  // (restarting, this user's rights changed or the user deleted).
  void startServerNotices(AppServices& services, QQuickWindow& window);
  // A second start's arguments: runs its --command and returns true, or
  // returns false when it has none (the window is raised instead).
  bool runCommand(AppServices& services, const QStringList& arguments);

  // The "Downloads" settings section (folder, space, playing from disk).
  bool registerDownloadSettings(settings::SettingsRegistry& registry);
  // Offline downloads (DownloadsInstall.cpp): the download folder's catalog
  // and queue, the subtitles, images, lyrics and segments of finished
  // items, playing downloaded copies (the launcher's LocalSource), the
  // offline watch journal and its sync with the server when the session
  // socket is Ready (and every 30 minutes). Needs installSession; before
  // installPlayer and installMusic, which report through the journal.
  // uninstallDownloads, after the player models are gone and before the
  // session, unsets the launcher's local source.
  void installDownloads(AppServices& services);
  // The download screens (the `Downloads` singleton, the "downloads"
  // route and its sidebar entry, downloaded tracks to the music player).
  // After installMusic.
  void installDownloadScreens(AppServices& services, QQmlEngine& engine);
  void uninstallDownloads(AppServices& services);
  // The playback reports of a player model, with the offline journal
  // behind them; empty before installDownloads (straight to the server).
  std::unique_ptr<playback::ReportSink> downloadsReportSink(AppServices& services);
  // Lyrics of downloaded tracks, for the music screens.
  std::function<std::optional<api::Lyrics>(const QString&)> downloadsLyrics(AppServices& services);

  // The playback settings section (auto-skip of intros and credits, HDR10
  // output).
  bool registerPlayerSettings(settings::SettingsRegistry& registry);
  // Before QGuiApplication: asks for an HDR10 swap chain when the setting is
  // on (Windows).
  void requestHdrOutput(const settings::Settings& settings);
  // The player page ("player" route) and the PlayerSession singleton; Play
  // on the library screens opens it. Needs installSession.
  void installPlayer(AppServices& services, QQmlEngine& engine);
  // The watch-together settings section (speed correction, seek threshold).
  bool registerGroupSettings(settings::SettingsRegistry& registry);
  // The watch-together page (route "group": the rooms, and the room we are
  // in), the GroupSession and RoomsSession singletons for it and the
  // player's group indicator, all within the user's SyncPlayAccess; in a
  // room, a group item opens the player. Needs installSession. uninstallGroup,
  // after the QML engine is gone, drops the models before the session they
  // read.
  void installGroup(AppServices& services, QQmlEngine& engine);
  // After the window loads, after installMiniPlayer: the room's Return bar
  // in the shell's strip, under the mini player.
  void installRoomBar(QQmlEngine& engine);
  void uninstallGroup(AppServices& services);

  // The music settings section (volume, normalization, keeping the queue).
  bool registerMusicSettings(settings::SettingsRegistry& registry);
  // The music screens' routes (music, album, artist, playlist, genre,
  // nowplaying), the player and its saved queue. Needs installSession.
  // uninstallMusic, before the session goes, drops them.
  void installMusic(AppServices& services, QQmlEngine& engine);
  // After the window loads: the mini-player in the shell's strip.
  void installMiniPlayer(AppServices& services, QQmlEngine& engine);
  void uninstallMusic(AppServices& services);
  // Data that features removed from the app left behind: the Seerr
  // section of the settings file and its session cookie in the system
  // credential store (not touched for an isolated profile). Once; does
  // nothing when there is nothing left.
  void forgetRemovedFeatures(const QString& settingsFile, bool isolatedProfile);

  // The gamepad settings section (on/off, in the background, the button
  // check).
  bool registerInputSettings(settings::SettingsRegistry& registry);
  // After the window loads: gamepads (SDL3, polled on the GUI thread) drive
  // the window through ui::InputRouter while it is active; PlayPause and the
  // seek triggers go through the media controls' bridge (installIntegrations).
  // The shell's GamepadStatus shows the connected gamepad and runs the
  // button check.
  void installInput(AppServices& services, QQmlEngine& engine, QQuickWindow& window);

  // After the window loads: Theme.tvMode and Theme.tvSafeArea from
  // Settings > Interface, and the "TV mode" command of Ctrl+K, which turns
  // it on and off. forcedOn (--tv): on for this run without changing the
  // setting, until the setting or the command is used.
  void installTvMode(AppServices& services, QQmlEngine& engine, bool forcedOn);

  // Before quitting: reports the playing file (and music track) stopped and
  // leaves a SyncPlay group; calls done when the server answered all of
  // them or after a short timeout, so quitting never hangs on the network.
  void prepareExit(AppServices& services, std::function<void()> done);

} // namespace jfd::desktop
