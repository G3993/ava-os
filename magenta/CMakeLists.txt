# Built from inside the Magenta RealTime tree, which already configures MLX,
# TFLite and SentencePiece:
#   echo 'add_subdirectory(<this dir> ava_magenta)' >> magenta-realtime/CMakeLists.txt
#   cmake --build magenta-realtime/build --target ava_magenta
add_library(ava_magenta SHARED ava_magenta.cpp)
target_link_libraries(ava_magenta PRIVATE magentart::core)
add_executable(ava_magenta_test test.c)
target_link_libraries(ava_magenta_test PRIVATE ava_magenta)
