# Jfd.Ui.Shell: the window's frame. Navigator (routes and the page stack),
# the sidebar, back and full-screen keys, the toast, remembering the
# window's placement in settings, InputRouter (gamepad actions to keys),
# InputMode (whether the last input was a gamepad),
# SpatialNavigation (arrows to the nearest item), GamepadStatus (the
# connected gamepad and the button check) and TextEntry with
# OnScreenKeyboard (typing without a keyboard in TV mode).
# QRhi (<rhi/qrhi.h>) to tell which GPU the window renders on.
find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
qt_add_library(jfd_ui_shell STATIC
  src/GraphicsInfo.cpp
  src/CommandRegistry.cpp
  src/FocusFollowsMouse.cpp
  src/GamepadStatus.cpp
  src/InputMode.cpp
  src/InputRouter.cpp
  src/Navigator.cpp
  src/SpatialNavigation.cpp
  src/TextEntry.cpp
  src/WindowMode.cpp
  src/WindowPlacement.cpp
  src/WindowStateKeeper.cpp
  include/jfd/ui/CommandRegistry.h
  include/jfd/ui/FocusFollowsMouse.h
  include/jfd/ui/GamepadStatus.h
  include/jfd/ui/GraphicsInfo.h
  include/jfd/ui/InputMode.h
  include/jfd/ui/InputRouter.h
  include/jfd/ui/Navigator.h
  include/jfd/ui/SpatialNavigation.h
  include/jfd/ui/TextEntry.h
  include/jfd/ui/WindowMode.h
  include/jfd/ui/WindowPlacement.h
  include/jfd/ui/WindowStateKeeper.h)
target_include_directories(jfd_ui_shell PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
# The generated QML type registration includes the headers by file name.
target_include_directories(jfd_ui_shell PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include/jfd/ui)
qt_add_qml_module(jfd_ui_shell
  URI Jfd.Ui.Shell
  VERSION 1.0
  QML_FILES
    AppShell.qml
    GamepadCheck.qml
    OnScreenKeyboard.qml
    PageTopBar.qml
    PlaceholderPage.qml
    RoutePage.qml
    TopNav.qml
  DEPENDENCIES Jfd.Ui.Theme Jfd.Ui.Controls)
target_link_libraries(jfd_ui_shell
  PUBLIC Qt6::Core Qt6::Gui Qt6::Quick Qt6::Qml jfd::settings jfd::platform
  PRIVATE Qt6::QuickControls2 Qt6::GuiPrivate jfd_ui_theme jfd_ui_controls)
target_compile_definitions(jfd_ui_shell PUBLIC QT_NO_KEYWORDS QT_NO_CAST_FROM_ASCII)
target_compile_options(jfd_ui_shell PUBLIC $<$<CXX_COMPILER_ID:MSVC>:/wd4702>)
jfd_add_translations(jfd_ui_shell)
