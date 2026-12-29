cmake_minimum_required(VERSION 3.24)
project(AVAOS LANGUAGES C CXX)

# plain `cmake -B build` used to leave the app without any optimisation
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE)
  enable_language(OBJC OBJCXX)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "14.4")   # process-tap API floor
endif()

include(FetchContent)

FetchContent_Declare(glfw
  GIT_REPOSITORY https://github.com/glfw/glfw.git
  GIT_TAG 3.4)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(glfw)

FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG v1.91.8)
FetchContent_MakeAvailable(imgui)

FetchContent_Declare(json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/include.zip)
FetchContent_MakeAvailable(json)

if(WIN32)
  FetchContent_Declare(miniaudio
    URL https://github.com/mackron/miniaudio/archive/refs/tags/0.11.21.zip)
  FetchContent_MakeAvailable(miniaudio)
endif()

add_library(imgui_lib STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
target_include_directories(imgui_lib PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui_lib PUBLIC glfw)

set(AVA_COMMON_SRC
  src/main.cpp
  src/audio_mix.cpp
  src/engine.cpp
  src/analysis.cpp
  src/stem_player.cpp
  src/audio_in_common.cpp
  src/magenta_src.cpp
  src/shaderhost.cpp)

if(APPLE)
  set(AVA_WORKERS magenta/mrt3_worker.py magenta/cue_director.py)
  set_source_files_properties(${AVA_WORKERS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set(AVA_ICON "${CMAKE_SOURCE_DIR}/assets/AVA OS.icns")
  set(AVA_FONT "${CMAKE_SOURCE_DIR}/assets/Coolvetica.ttf")
  set_source_files_properties(${AVA_ICON} ${AVA_FONT} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  add_executable(AVAOS MACOSX_BUNDLE
    ${AVA_COMMON_SRC}
    ${AVA_ICON}
    ${AVA_FONT}
    src/audio_out.cpp
    src/air_out.cpp
    src/mrt3_stream.cpp
    src/a2a_stream.cpp
    ${AVA_WORKERS}
    src/capture_tap.mm
    src/audio_in.mm
    src/jam_net.mm
    src/file_dialog.mm
    src/midi_in.mm
    src/midi_out.mm
    src/mac_fullscreen.mm
    src/spotify_mac.mm
    src/video_src.mm)
  # Re-sign when only a bundled helper changed, including incremental builds.
  foreach(worker IN LISTS AVA_WORKERS)
    set_property(TARGET AVAOS APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/${worker}")
  endforeach()
  set_source_files_properties(src/spotify_mac.mm src/video_src.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
  target_compile_definitions(AVAOS PRIVATE GL_SILENCE_DEPRECATION
    AVA_ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
  target_link_libraries(AVAOS PRIVATE imgui_lib
    "-framework CoreAudio"
    "-framework AVFoundation"
    "-framework CoreMIDI"
    "-framework AudioToolbox"
    "-framework CoreFoundation"
    "-framework Foundation"
    "-framework Accelerate"
    "-framework OpenGL"
    "-framework Cocoa"
    "-framework IOKit"
    "-framework CoreVideo"
    "-framework CoreMedia"
    "-framework QuartzCore"
    "-framework CoreGraphics")
  set_target_properties(AVAOS PROPERTIES
    OUTPUT_NAME "AVA OS"
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/Info.plist.in
    MACOSX_BUNDLE_BUNDLE_NAME "AVA OS"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.avartifacts.os")
  # shader library rides inside the bundle (Contents/Resources/shaders)
  add_custom_command(TARGET AVAOS POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${CMAKE_SOURCE_DIR}/shaders" "$<TARGET_BUNDLE_CONTENT_DIR:AVAOS>/Resources/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${CMAKE_SOURCE_DIR}/assets/nature" "$<TARGET_BUNDLE_CONTENT_DIR:AVAOS>/Resources/nature"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${CMAKE_SOURCE_DIR}/third_party" "$<TARGET_BUNDLE_CONTENT_DIR:AVAOS>/Resources/third_party")
  # Local builds are signed with a self-signed identity that stays the same from build to
  # build ("AVA Dev", in its own keychain ~/Library/Keychains/ava-dev.keychain-db), so macOS
  # keeps the microphone and system-audio permissions instead of asking again after every
  # rebuild. Where that identity does not exist the build stays ad-hoc signed, as before.
  set(AVA_SIGN_IDENTITY "AVA Dev" CACHE STRING "code signing identity for local builds")
  set(AVA_SIGN_KEYCHAIN_PW "" CACHE STRING "password of that keychain, if it has to be unlocked first (kept in your own build cache, not in the repo)")
  add_custom_command(TARGET AVAOS POST_BUILD
    COMMAND /bin/sh -c "security unlock-keychain -p \"${AVA_SIGN_KEYCHAIN_PW}\" \"$HOME/Library/Keychains/ava-dev.keychain-db\" 2>/dev/null; codesign --force --deep --sign \"${AVA_SIGN_IDENTITY}\" \"$<TARGET_BUNDLE_DIR:AVAOS>\" 2>/dev/null || codesign --force --sign - \"$<TARGET_BUNDLE_DIR:AVAOS>\""
    VERBATIM)
elseif(WIN32)
  enable_language(RC)
  add_executable(AVAOS
    ${AVA_COMMON_SRC}
    src/file_dialog_win.cpp
    src/audio_win.cpp
    src/glplat_win.cpp
    assets/ava.rc)   # exe icon (assets/ava.ico)
  # GL declarations come from src/glplat.h, not the system header
  target_compile_definitions(AVAOS PRIVATE GLFW_INCLUDE_NONE NOMINMAX)
  target_include_directories(AVAOS PRIVATE ${miniaudio_SOURCE_DIR})
  target_link_libraries(AVAOS PRIVATE imgui_lib opengl32 winmm ole32)
  if(MINGW)
    # GUI subsystem (no console window), fully static runtime for portability
    target_link_options(AVAOS PRIVATE -mwindows -static -static-libgcc -static-libstdc++)
  endif()
  set_target_properties(AVAOS PROPERTIES OUTPUT_NAME "AVA OS")
  # shader library ships next to the exe (shaders/)
  add_custom_command(TARGET AVAOS POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${CMAKE_SOURCE_DIR}/shaders" "$<TARGET_FILE_DIR:AVAOS>/shaders"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
      "${CMAKE_SOURCE_DIR}/third_party" "$<TARGET_FILE_DIR:AVAOS>/third_party")
endif()

target_include_directories(AVAOS PRIVATE ${json_SOURCE_DIR}/include)
