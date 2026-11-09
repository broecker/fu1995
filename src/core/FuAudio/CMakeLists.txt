# fuview_audio: a small software mixer for the game's sounds. It only mixes
# into a buffer; the viewer hands that to SDL, the tests check it directly.
add_library(fuview_audio STATIC FuAudio.cpp)
target_include_directories(fuview_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fuview_audio PUBLIC fuview_core)
target_compile_options(fuview_audio PRIVATE -Wall -Wextra)
