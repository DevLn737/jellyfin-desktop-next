cmake_minimum_required(VERSION 3.24)
project(JellyfinDesktopNext VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(JFD_BUILD_TESTS "Build unit tests" ON)
option(JFD_BUILD_APP "Build the Qt application (needs Qt 6 and libmpv)" OFF)
# The Qt-based modules are built when Qt 6 is found. CI sets JFD_REQUIRE_QT so
# a missing Qt fails the build instead of silently skipping them.
option(JFD_REQUIRE_QT "Fail when Qt 6 is not found" OFF)
# Tests against a live Jellyfin server (see scripts/test-server).
option(JFD_SERVER_TESTS "Build tests that need a Jellyfin server" OFF)
# Gamepad input through SDL3 (cmake/JfdSdl3.cmake downloads the pinned
# release). Without it the application builds without gamepad support.
option(JFD_GAMEPAD "Gamepad input with the pinned SDL3" ${JFD_BUILD_APP})
set(JFD_SIM_SCENARIOS 10000 CACHE STRING "Randomized simulator scenarios run by ctest")

if(MSVC)
  add_compile_options(/W4 /WX /permissive- /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
endif()

if(JFD_BUILD_TESTS)
  enable_testing()
endif()

# nlohmann/json 3.11.3 single header, vendored in third_party/nlohmann (MIT).
add_library(nlohmann_json INTERFACE)
target_include_directories(nlohmann_json SYSTEM INTERFACE ${PROJECT_SOURCE_DIR}/third_party/nlohmann)

include(cmake/JfdModules.cmake)

# Qt's OpenGL dependency is CMake's OpenGL::GL, which with GLVND means
# libOpenGL.so.0 and libGLX.so.0 in every executable linking Qt6::OpenGL. A
# desktop Ubuntu does not install libopengl0, so the AppImage did not start
# there; libGL.so.1 (which Qt Gui needs anyway) is on every desktop.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(OpenGL_GL_PREFERENCE LEGACY)
endif()

add_subdirectory(src/core)
add_subdirectory(src/syncplay)
add_subdirectory(src/diagnostics)

if(JFD_REQUIRE_QT)
  find_package(Qt6 6.4 REQUIRED COMPONENTS Core Network WebSockets)
else()
  find_package(Qt6 6.4 QUIET COMPONENTS Core Network WebSockets)
endif()

if(Qt6_FOUND)
  include(cmake/JfdTranslations.cmake)
  add_subdirectory(src/platform)
  add_subdirectory(src/jellyfin-api)
  add_subdirectory(src/account)
  add_subdirectory(src/library)
  # Qt Core modules without Qt Quick or mpv. Each joins the build once its
  # directory has a CMakeLists.txt (see cmake/JfdModules.cmake).
  jfd_add_module(src/settings)
  jfd_add_module(src/playback)
  jfd_add_module(src/integrations)
  # After integrations: Playstate goes the way of the media controls.
  jfd_add_module(src/remote)
  # Offline downloads: the store, catalog and queue (no screens).
  jfd_add_module(src/offline)
else()
  message(STATUS "Qt 6 with WebSockets not found: skipping the Qt network modules")
endif()

# After the Qt modules: its runtime is built when jellyfin-api is.
add_subdirectory(src/session)

# Headless SyncPlay client for the drift checks, on the session runtime
# (POSIX only).
if(UNIX)
  add_subdirectory(tools/syncplay-agent)
endif()

if(JFD_BUILD_APP)
  include(cmake/JfdDependencies.cmake)
  add_subdirectory(src/media-backend)
  # Stage 1 prototype: the measurement build (scripts/measure).
  add_subdirectory(tools/prototype)
  # Modules that need Qt Quick or mpv, and the application itself.
  jfd_add_module(src/session)
  jfd_add_module(src/music)
  jfd_add_module(src/ui/theme)
  jfd_add_module(src/ui/controls)
  jfd_add_module(src/ui/shell)
  jfd_add_module(src/ui/settings)
  jfd_add_module(src/ui/library)
  jfd_add_module(src/ui/music)
  jfd_add_module(src/ui/player)
  jfd_add_module(src/ui/group)
  # The SyncPlay agent with real playback (headless mpv and the player's model).
  if(UNIX)
    add_subdirectory(tools/syncplay-agent/app)
  endif()
  jfd_add_module(src/desktop)
endif()

if(JFD_BUILD_TESTS)
  add_subdirectory(tests)
endif()

if(Qt6_FOUND)
  # Needs every module's translations, so it comes last.
  jfd_finish_translations()
endif()
