# Built from inside the Magenta RealTime tree, which already configures MLX,
# TFLite and SentencePiece:
#   echo 'add_subdirectory(<this dir> ava_magenta)' >> magenta-realtime/CMakeLists.txt
#   cmake --build magenta-realtime/build --target ava_magenta
add_library(ava_magenta SHARED ava_magenta.cpp)
target_link_libraries(ava_magenta PRIVATE magentart::core)
add_executable(ava_magenta_test test.c)
target_link_libraries(ava_magenta_test PRIVATE ava_magenta)

# Magenta RealTime 3 (audio-to-audio): Google's hello_a2a processor behind a C
# surface.   cmake --build magenta-realtime/build --target ava_a2a
set(A2A_DIR ${CMAKE_SOURCE_DIR}/examples/hello_a2a)
add_library(ava_a2a SHARED
  ava_a2a.mm
  ${A2A_DIR}/HelloA2aProcessor.mm
  ${A2A_DIR}/HelloA2aLiveStyle.cc
  ${A2A_DIR}/calibration/sweep_generator.cc
  ${A2A_DIR}/calibration/matched_filter.cc
  ${A2A_DIR}/calibration/calibration_engine.cc
  ${CMAKE_SOURCE_DIR}/examples/common/cpp/magenta_paths.cpp)
target_include_directories(ava_a2a PRIVATE ${A2A_DIR} ${A2A_DIR}/calibration ${CMAKE_SOURCE_DIR}/examples/common/cpp)
set_source_files_properties(${A2A_DIR}/HelloA2aProcessor.mm PROPERTIES COMPILE_OPTIONS "-fno-objc-arc")
set_source_files_properties(ava_a2a.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_link_libraries(ava_a2a PRIVATE magentart::core
  "-framework Accelerate" "-framework Foundation" "-framework AudioToolbox" "-framework AVFoundation" "-framework CoreAudio")
add_executable(ava_a2a_test a2a_test.c)
target_link_libraries(ava_a2a_test PRIVATE ava_a2a)
