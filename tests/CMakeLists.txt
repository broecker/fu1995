add_executable(fuview_core_tests test_core.cpp)
target_link_libraries(fuview_core_tests PRIVATE fuview_core)
target_compile_definitions(fuview_core_tests PRIVATE FUVIEW_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME fuview_core COMMAND fuview_core_tests)

# Smoke tests for the command-line programs.
add_test(NAME fuview_res_list COMMAND fu_res list ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/lgwriter.res)
add_test(NAME fuview_viewer_headless
         COMMAND fu_viewer --headless --demo-plane --out ${CMAKE_CURRENT_BINARY_DIR}/demo_plane.png)
