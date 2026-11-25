add_executable(fu_res fu_res.cpp)
target_link_libraries(fu_res PRIVATE fuview_core)
target_compile_options(fu_res PRIVATE -Wall -Wextra)

# A joystick tester: lists every joystick and shows its axes and buttons live.
if(FUVIEW_WITH_SDL)
    add_executable(fu_joytest fu_joytest.cpp)
    if(TARGET SDL2::SDL2main)
        target_link_libraries(fu_joytest PRIVATE SDL2::SDL2main)
    endif()
    target_link_libraries(fu_joytest PRIVATE SDL2::SDL2 fuview_imgui fuview_engine)
    # The viewer's control sliders (ControlSliders.h, header only).
    target_include_directories(fu_joytest PRIVATE ${PROJECT_SOURCE_DIR}/src/viewer)
    target_compile_options(fu_joytest PRIVATE -Wall -Wextra)
endif()

# The flight engines from the command line: list, fly, validate.
add_executable(fu_engine_cli fu_engine_cli.cpp)
target_link_libraries(fu_engine_cli PRIVATE fuview_engine)
target_compile_options(fu_engine_cli PRIVATE -Wall -Wextra)
