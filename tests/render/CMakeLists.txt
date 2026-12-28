# Renders mpv video inside a Qt Quick window with a QML overlay and checks the
# pixels: orientation, placement in a sub-rectangle, blending over video, Qt
# state after mpv has drawn, and ordered teardown. Runs on software OpenGL
# (Mesa under Xvfb on Linux, Qt's opengl32sw on Windows).
qt_add_executable(jfd_render_test RenderTest.cpp)
qt_add_qml_module(jfd_render_test
  URI JellyfinDesktop.RenderTest
  VERSION 1.0
  NO_PLUGIN
  QML_FILES RenderScene.qml)
target_link_libraries(jfd_render_test PRIVATE Qt6::Gui Qt6::Quick Qt6::Qml jfd::media_backend jfd::playback)
add_test(NAME jfd_render_test COMMAND jfd_render_test)
set_tests_properties(jfd_render_test PROPERTIES TIMEOUT 90)
if(WIN32 AND TARGET jfd_media_backend)
  get_target_property(_jfd_media_definitions jfd_media_backend INTERFACE_COMPILE_DEFINITIONS)
  if("JFD_HAVE_D3D11_VIDEO=1" IN_LIST _jfd_media_definitions)
    # The same checks with Qt Quick and mpv on Direct3D 11 (WARP on CI).
    add_test(NAME jfd_render_test_d3d11 COMMAND jfd_render_test d3d11)
    set_tests_properties(jfd_render_test_d3d11 PROPERTIES TIMEOUT 90)
  endif()
endif()

# Picture in picture moves the one video item between two windows; the render
# context must be created again in the second window on the same mpv core.
qt_add_executable(jfd_pip_move_test PipMoveTest.cpp)
target_link_libraries(jfd_pip_move_test PRIVATE Qt6::Gui Qt6::Quick jfd::media_backend jfd::playback)
add_test(NAME jfd_pip_move_test COMMAND jfd_pip_move_test)
set_tests_properties(jfd_pip_move_test PROPERTIES TIMEOUT 90)
if(WIN32 AND "JFD_HAVE_D3D11_VIDEO=1" IN_LIST _jfd_media_definitions)
  # The same move with Qt Quick and mpv on Direct3D 11 (WARP on CI), where a
  # retried render context used to leave the second window black.
  add_test(NAME jfd_pip_move_test_d3d11 COMMAND jfd_pip_move_test d3d11)
  set_tests_properties(jfd_pip_move_test_d3d11 PROPERTIES TIMEOUT 90)
endif()

# The simple picture in picture: mpv's own window on the same core and back
# to the Qt window. Linux only for now: on Windows CI mpv's own window would
# have to start Direct3D 11 on WARP, which nobody has tried yet.
if(NOT WIN32)
  qt_add_executable(jfd_pip_mpv_window_test PipMpvWindowTest.cpp)
  target_link_libraries(jfd_pip_mpv_window_test PRIVATE Qt6::Gui Qt6::Quick jfd::media_backend jfd::playback)
  add_test(NAME jfd_pip_mpv_window_test COMMAND jfd_pip_mpv_window_test)
  set_tests_properties(jfd_pip_mpv_window_test PROPERTIES TIMEOUT 90)
endif()
