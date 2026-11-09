add_executable(fuview_core_tests test_core.cpp)
target_link_libraries(fuview_core_tests PRIVATE fuview_core)
target_compile_definitions(fuview_core_tests PRIVATE FUVIEW_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME fuview_core COMMAND fuview_core_tests)

# Model, bitmap and scenery decoders on synthetic data. Set FU_DATA (game folder or CD image)
# in the environment to also decode the real game files.
add_executable(fuview_format_tests test_formats.cpp)
target_link_libraries(fuview_format_tests PRIVATE fuview_core)
target_compile_options(fuview_format_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_formats COMMAND fuview_format_tests)

add_executable(fuview_audio_tests test_audio.cpp)
target_link_libraries(fuview_audio_tests PRIVATE fuview_audio)
target_compile_options(fuview_audio_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_audio COMMAND fuview_audio_tests)

if(FUVIEW_WITH_FIXES)
    add_executable(fuview_fixes_tests test_fixes.cpp)
    target_link_libraries(fuview_fixes_tests PRIVATE fuview_fixes)
    target_compile_options(fuview_fixes_tests PRIVATE -Wall -Wextra)
    add_test(NAME fuview_fixes COMMAND fuview_fixes_tests)
endif()

# Smoke tests for the command-line programs.
add_test(NAME fuview_res_list COMMAND fu_res list ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/lgwriter.res)
add_test(NAME fuview_viewer_headless
         COMMAND fu_viewer --headless --out ${CMAKE_CURRENT_BINARY_DIR}/demo.png)
