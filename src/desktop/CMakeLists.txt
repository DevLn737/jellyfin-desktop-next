# The application: jellyfin-desktop. Wires the modules together (AppServices),
# opens the main window and handles startup and shutdown order.
qt_add_executable(jellyfin-desktop WIN32 MACOSX_BUNDLE
  main.cpp
  AppServices.cpp AppServices.h
  CommandsInstall.cpp
  DiagnosticsInstall.cpp
  DownloadsInstall.cpp
  FlowCheck.cpp FlowCheck.h
  IntegrationServices.cpp IntegrationServices.h
  InputInstall.cpp
  GroupInstall.cpp
  LegacyInstall.cpp LegacyInstall.h
  LibraryInstall.cpp
  MusicInstall.cpp
  RemovedFeatures.cpp
  SessionInstall.cpp
  ThemeInstall.cpp ThemeInstall.h
  TvModeInstall.cpp
  PlayerInstall.cpp
  RemoteInstall.cpp
  ServerNoticesInstall.cpp
  Logging.cpp Logging.h
  SmokeTest.cpp SmokeTest.h
  Translations.cpp Translations.h)
# Release builds of pre-release tags add the tag's suffix (-beta.1), so the
# update check compares pre-releases with each other. A build without a tag is
# -0.dev, which sorts below every pre-release of the same version
# (packaging/release-version.sh); a release passes "" for none.
# The app's own mark: the window's and taskbar's icon, and the executable's
# on Windows.
qt_add_resources(jellyfin-desktop jellyfin-desktop_icon PREFIX "/icons" BASE "${PROJECT_SOURCE_DIR}/packaging/icons"
  FILES "${PROJECT_SOURCE_DIR}/packaging/icons/jellyfin-desktop-next.png")
if(WIN32)
  target_sources(jellyfin-desktop PRIVATE app.rc)
endif()
set(JFD_VERSION_SUFFIX "-0.dev" CACHE STRING "Pre-release suffix of the version, such as -beta.1")
target_compile_definitions(jellyfin-desktop PRIVATE JFD_VERSION="${PROJECT_VERSION}${JFD_VERSION_SUFFIX}")
set_target_properties(jellyfin-desktop PROPERTIES AUTOMOC ON)

qt_add_qml_module(jellyfin-desktop
  URI Jfd.Desktop
  VERSION 1.0
  NO_PLUGIN
  QML_FILES Main.qml
  DEPENDENCIES Jfd.Ui.Theme Jfd.Ui.Controls Jfd.Ui.Shell Jfd.Ui.Settings Jfd.Ui.Library Jfd.Ui.Group Jfd.Ui.Player Jfd.Ui.Music)

# Static QML modules: link each one's plugin (Q_IMPORT_QML_PLUGIN in
# main.cpp) as well as the module itself.
target_link_libraries(jellyfin-desktop PRIVATE
  Qt6::Core Qt6::Gui Qt6::Quick Qt6::Qml Qt6::QuickControls2 Qt6::Network
  jfd::settings jfd::integrations jfd::platform jfd::session jfd::jellyfin_api
  jfd::account jfd::library jfd::music jfd::offline jfd::remote jfd::session_runtime jfd::media_backend jfd::diagnostics
  jfd_ui_theme jfd_ui_themeplugin
  jfd_ui_controls jfd_ui_controlsplugin
  jfd_ui_shell jfd_ui_shellplugin
  jfd_ui_settings jfd_ui_settingsplugin
  jfd_ui_library jfd_ui_libraryplugin
  jfd_ui_group jfd_ui_groupplugin
  jfd_ui_player jfd_ui_playerplugin
  jfd_ui_music jfd_ui_musicplugin)
jfd_add_translations(jellyfin-desktop PLURALS)
# Qt6::OpenGL brings the GLVND libraries libOpenGL.so.0 and libGLX.so.0 along;
# the executable calls none of them (Qt resolves GL itself), and a desktop
# Ubuntu does not install libopengl0, so the AppImage did not start there.
# Only the libraries the executable really uses are recorded.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_link_options(jellyfin-desktop PRIVATE "LINKER:--as-needed")
endif()

# Qt's own strings (network errors, standard buttons) in the interface
# language: Qt's .qm files are embedded next to ours as :/i18n/qtbase_ru.qm
# and so on, and load with them. A Qt without its translations builds
# without (the strings stay English).
if(TARGET Qt6::lrelease AND DEFINED QT6_INSTALL_PREFIX AND DEFINED QT6_INSTALL_TRANSLATIONS)
  set(jfd_qt_qm_dir "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_TRANSLATIONS}")
  set(jfd_qt_qm_files "")
  foreach(language IN LISTS JFD_LANGUAGES)
    foreach(module IN ITEMS qtbase qtdeclarative)
      if(EXISTS "${jfd_qt_qm_dir}/${module}_${language}.qm")
        list(APPEND jfd_qt_qm_files "${jfd_qt_qm_dir}/${module}_${language}.qm")
      endif()
    endforeach()
  endforeach()
  if(jfd_qt_qm_files)
    qt_add_resources(jellyfin-desktop jellyfin-desktop_qt_i18n PREFIX "/i18n" BASE "${jfd_qt_qm_dir}"
      FILES ${jfd_qt_qm_files})
  else()
    message(STATUS "Qt's translations not found in ${jfd_qt_qm_dir}: Qt's own strings stay English")
  endif()
endif()

if(JFD_BUILD_TESTS)
  # Opens the window, checks the login page, visits every route and back,
  # quits, and fails if shutdown takes a second or more.
  add_test(NAME desktop_smoke COMMAND jellyfin-desktop --smoke)
  set_tests_properties(desktop_smoke PROPERTIES TIMEOUT 60)
  # First start next to a 2.x profile: its settings and server come over.
  add_test(NAME desktop_smoke_legacy COMMAND jellyfin-desktop --smoke)
  set_tests_properties(desktop_smoke_legacy PROPERTIES TIMEOUT 60
    ENVIRONMENT "JFD_LEGACY_PROFILE=${PROJECT_SOURCE_DIR}/tests/settings/legacy-2x")
  # A second start while the app runs hands over and leaves the running
  # copy's log and settings alone (profile paths set by environment: Linux).
  find_program(JFD_BASH bash)
  if(UNIX AND NOT APPLE AND JFD_BASH)
    add_test(NAME desktop_second_start
      COMMAND "${JFD_BASH}" "${PROJECT_SOURCE_DIR}/tests/desktop/second-start-test.sh" $<TARGET_FILE:jellyfin-desktop>)
    set_tests_properties(desktop_second_start PROPERTIES TIMEOUT 90)
  endif()
  if(WIN32)
    # The HDR10 setting on a runner without an HDR display: Qt Quick falls
    # back to SDR and the app has to work as without it.
    add_test(NAME desktop_smoke_hdr_fallback COMMAND jellyfin-desktop --smoke)
    set_tests_properties(desktop_smoke_hdr_fallback PROPERTIES TIMEOUT 60 ENVIRONMENT "QSG_RHI_HDR=hdr10")
  endif()
  if(JFD_SERVER_TESTS)
    # Against scripts/test-server: sign in, series, episode, play, switch
    # audio and subtitles, quit (checkpoint 1).
    add_test(NAME desktop_flow COMMAND jellyfin-desktop --flow)
    set_tests_properties(desktop_flow PROPERTIES TIMEOUT 240)
  endif()
endif()
