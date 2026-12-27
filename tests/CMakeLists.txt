add_executable(fuview_core_tests test_core.cpp)
target_link_libraries(fuview_core_tests PRIVATE fuview_core)
target_compile_definitions(fuview_core_tests PRIVATE FUVIEW_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME fuview_core COMMAND fuview_core_tests)

# Model, bitmap and scenery decoders on synthetic data. Set FU_DATA (game folder or CD image)
# in the environment to also decode the real game files.
add_executable(fuview_format_tests test_formats.cpp)
target_link_libraries(fuview_format_tests PRIVATE fuview_core fuview_instructor)
target_compile_options(fuview_format_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_formats COMMAND fuview_format_tests)

add_executable(fuview_audio_tests test_audio.cpp)
target_link_libraries(fuview_audio_tests PRIVATE fuview_core)
target_compile_options(fuview_audio_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_audio COMMAND fuview_audio_tests)

# The game's fixed-point arithmetic: Fixed16, the fix library and the templates over
# the number type.
add_executable(fuview_fixed_tests test_fixed.cpp)
target_link_libraries(fuview_fixed_tests PRIVATE fuview_fixed)
target_compile_options(fuview_fixed_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_fixed COMMAND fuview_fixed_tests)

# The flight engines on made-up flights: controls and input, switching engines, the
# textbook model's manoeuvres, playback, validation, the threaded host and the port
# of the game's flight model.
add_executable(fuview_engine_tests test_engine.cpp)
target_link_libraries(fuview_engine_tests PRIVATE fuview_engine)
target_compile_options(fuview_engine_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_engine COMMAND fuview_engine_tests)

# SDL's joysticks into the pilot's controls, on virtual ones: skipped where SDL has none.
if(FUVIEW_WITH_SDL)
    add_executable(fuview_joystick_tests test_joystick.cpp)
    target_link_libraries(fuview_joystick_tests PRIVATE fuview_engine SDL2::SDL2)
    target_compile_options(fuview_joystick_tests PRIVATE -Wall -Wextra)
    add_test(NAME fuview_joystick COMMAND fuview_joystick_tests)
    set_tests_properties(fuview_joystick PROPERTIES SKIP_RETURN_CODE 77)
endif()

# The lesson analyzers on made-up lessons and flights: the registry, following a
# demo and a student, the maneuver's progress.
add_executable(fuview_instructor_tests test_instructor.cpp)
target_link_libraries(fuview_instructor_tests PRIVATE fuview_instructor fuview_fixed)
target_compile_options(fuview_instructor_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_instructor COMMAND fuview_instructor_tests)

# The human factors: the registry, the game's gray-out and black-out against values from
# its own code, the glare, and a vision laid over a picture.
add_executable(fuview_human_tests test_human.cpp)
target_link_libraries(fuview_human_tests PRIVATE fuview_human)
target_compile_options(fuview_human_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_human COMMAND fuview_human_tests)

# The weather: the registry, the game's thermals and wind over made-up ground.
add_executable(fuview_weather_tests test_weather.cpp)
target_link_libraries(fuview_weather_tests PRIVATE fuview_weather)
target_compile_options(fuview_weather_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_weather COMMAND fuview_weather_tests)

# Head tracking: opentrack's packets, sent to a socket of this machine.
add_executable(fuview_head_tracker_tests test_head_tracker.cpp ${PROJECT_SOURCE_DIR}/src/flight/HeadTracker.cpp)
target_include_directories(fuview_head_tracker_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/flight)
target_link_libraries(fuview_head_tracker_tests PRIVATE fuview_glm)
if(WIN32)
    target_link_libraries(fuview_head_tracker_tests PRIVATE ws2_32)
endif()
target_compile_options(fuview_head_tracker_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_head_tracker COMMAND fuview_head_tracker_tests)

# The renderer on a made-up area: backface culling, mirrored tiles and the sun.
add_executable(fuview_render_tests test_render.cpp)
target_link_libraries(fuview_render_tests PRIVATE fuview_render)
target_compile_options(fuview_render_tests PRIVATE -Wall -Wextra)
add_test(NAME fuview_render COMMAND fuview_render_tests)

if(FUVIEW_WITH_FIXES)
    add_executable(fuview_fixes_tests test_fixes.cpp)
    target_link_libraries(fuview_fixes_tests PRIVATE fuview_fixes)
    target_compile_options(fuview_fixes_tests PRIVATE -Wall -Wextra)
    add_test(NAME fuview_fixes COMMAND fuview_fixes_tests)
    add_test(NAME fuview_flight_no_fixes
             COMMAND flight_unlimited --data none --headless --no-fixes --seconds 1
                     --out ${CMAKE_CURRENT_BINARY_DIR}/no_fixes.png)
    # The level game's note: the game's two targets, and the heading it leaves out.
    add_test(NAME fuview_flight_level_heading
             COMMAND flight_unlimited --data none --headless --lesson 2 --no-demo --seconds 2
                     --out ${CMAKE_CURRENT_BINARY_DIR}/level_heading.png)
    set_tests_properties(fuview_flight_level_heading PROPERTIES
                         PASS_REGULAR_EXPRESSION "Targets: [0-9]+ mph [0-9]+ feet heading [0-3][0-9][0-9]")
    add_test(NAME fuview_flight_level_heading_no_fixes
             COMMAND flight_unlimited --data none --headless --no-fixes --lesson 2 --no-demo --seconds 2
                     --out ${CMAKE_CURRENT_BINARY_DIR}/level_heading_no_fixes.png)
    set_tests_properties(fuview_flight_level_heading_no_fixes PROPERTIES
                         PASS_REGULAR_EXPRESSION "Targets: [0-9]+ mph [0-9]+ feet"
                         FAIL_REGULAR_EXPRESSION "feet heading")
endif()

if(FUVIEW_WITH_AREAS)
    add_executable(fuview_area_tests test_areas.cpp)
    target_link_libraries(fuview_area_tests PRIVATE fuview_areas)
    target_compile_options(fuview_area_tests PRIVATE -Wall -Wextra)
    target_compile_definitions(fuview_area_tests PRIVATE FUVIEW_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
                               FUVIEW_UNPACKED_AREA="${CMAKE_CURRENT_BINARY_DIR}/unpacked")
    file(ARCHIVE_EXTRACT INPUT ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/areas/madeup.zip
         DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/unpacked)
    add_test(NAME fuview_areas COMMAND fuview_area_tests)
    # On the made-up area's runway, 5,000 ft up.
    add_test(NAME fuview_flight_custom_area
             COMMAND flight_unlimited --data none --headless --areas ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/areas
                     --area madeup --start runway --seconds 1 --out ${CMAKE_CURRENT_BINARY_DIR}/custom_area.png)
    set_tests_properties(fuview_flight_custom_area PROPERTIES
                         PASS_REGULAR_EXPRESSION "nobody; made up.*over Madeup, Nowhere: 2 x 1 tiles; on the runway")
    # From where the tow plane waits, recorded into a folder of the test's own.
    set(FU_RECORDED ${CMAKE_CURRENT_BINARY_DIR}/recorded)
    add_test(NAME fuview_flight_record_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${FU_RECORDED})
    add_test(NAME fuview_flight_record
             COMMAND flight_unlimited --data none --headless --areas ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/areas
                     --area madeup --start towplane --record --seconds 5 --out ${CMAKE_CURRENT_BINARY_DIR}/record.png)
    set_tests_properties(fuview_flight_record_clean PROPERTIES FIXTURES_SETUP recorded_folder)
    set_tests_properties(fuview_flight_record PROPERTIES FIXTURES_REQUIRED recorded_folder
                         ENVIRONMENT "FU1995_FLIGHTS=${FU_RECORDED}"
                         PASS_REGULAR_EXPRESSION "as the tow plane.*recorded .*madeup-[0-9]+-[0-9]+[.]rec \\(5 s\\)")
    # That flight in the viewer, found by its area's name in the file's name.
    add_test(NAME fuview_viewer_flight
             COMMAND ${CMAKE_COMMAND} -DVIEWER=$<TARGET_FILE:fu_viewer> -DFLIGHTS=${FU_RECORDED}
                     -DAREAS=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/areas -DOUT=${CMAKE_CURRENT_BINARY_DIR}/viewer_flight.png
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/viewer_flight.cmake)
    set_tests_properties(fuview_flight_record PROPERTIES FIXTURES_SETUP recorded_flight)
    set_tests_properties(fuview_viewer_flight PROPERTIES FIXTURES_REQUIRED recorded_flight
                         ENVIRONMENT "FU1995_FLIGHTS=${FU_RECORDED}")
    # It tows the glider, once it is the area's towplane.rec.
    add_test(NAME fuview_flight_tow
             COMMAND ${CMAKE_COMMAND} -DFLIGHT=$<TARGET_FILE:flight_unlimited> -DVIEWER=$<TARGET_FILE:fu_viewer>
                     -DFLIGHTS=${FU_RECORDED} -DAREA=${CMAKE_CURRENT_BINARY_DIR}/unpacked
                     -DWORK=${CMAKE_CURRENT_BINARY_DIR}/tow -P ${CMAKE_CURRENT_SOURCE_DIR}/tow_flight.cmake)
    set_tests_properties(fuview_flight_tow PROPERTIES FIXTURES_REQUIRED recorded_flight)
    # The viewer: that area, and an unpacked one with a room of its own.
    add_test(NAME fuview_viewer_custom_area
             COMMAND fu_viewer --headless --areas ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/areas --area madeup
                     --out ${CMAKE_CURRENT_BINARY_DIR}/viewer_area.png)
    set(FU_FBO_AREA ${CMAKE_CURRENT_BINARY_DIR}/areas/withroom)
    file(ARCHIVE_EXTRACT INPUT ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/areas/madeup.zip DESTINATION ${FU_FBO_AREA})
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/fixtures/fbo.glb ${FU_FBO_AREA}/fbo.glb COPYONLY)
    add_test(NAME fuview_viewer_custom_fbo
             COMMAND fu_viewer --headless --areas ${CMAKE_CURRENT_BINARY_DIR}/areas --fbo withroom
                     --out ${CMAKE_CURRENT_BINARY_DIR}/viewer_fbo.png)
endif()

# The tool that makes custom areas, where there is a Python with its packages.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND AND NOT Python3_VERSION VERSION_LESS 3.11)
    execute_process(COMMAND ${Python3_EXECUTABLE} -c "import numpy, PIL, rasterio, scipy"
                    RESULT_VARIABLE FU_AREA_PACKAGES_MISSING OUTPUT_QUIET ERROR_QUIET)
    if(FU_AREA_PACKAGES_MISSING EQUAL 0)
        add_test(NAME fu_area_tool
                 COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/src/tools/fu_area/test_fu_area.py)
    endif()
endif()

# Smoke tests for the command-line programs. --data none: without the game even if
# its CD image lies next to the program.
add_test(NAME fuview_res_list COMMAND fu_res list ${CMAKE_CURRENT_SOURCE_DIR}/fixtures/lgwriter.res)
add_test(NAME fuview_engine_cli_engines COMMAND fu_engine_cli engines)
add_test(NAME fuview_engine_cli_fly
         COMMAND fu_engine_cli fly --engine simple --seconds 20 --switch 10:ballistic)
add_test(NAME fuview_viewer_headless
         COMMAND fu_viewer --headless --out ${CMAKE_CURRENT_BINARY_DIR}/demo.png)
add_test(NAME fuview_flight_headless
         COMMAND flight_unlimited --data none --headless --seconds 2 --out ${CMAKE_CURRENT_BINARY_DIR}/flight.png)
add_test(NAME fuview_flight_lesson
         COMMAND flight_unlimited --data none --headless --lesson 0 --no-demo --seconds 12 --out ${CMAKE_CURRENT_BINARY_DIR}/lesson.png)
set_tests_properties(fuview_flight_lesson PROPERTIES PASS_REGULAR_EXPRESSION "Welcome.*Score [0-9.]+ of 10.*Press T to restart lesson")
# It is a line in the logbook; without $FU1995_LOGBOOK no test writes one.
add_test(NAME fuview_flight_logbook
         COMMAND ${CMAKE_COMMAND} -DFLIGHT=$<TARGET_FILE:flight_unlimited>
                 -DLOGBOOK=${CMAKE_CURRENT_BINARY_DIR}/logbook.csv -DOUT=${CMAKE_CURRENT_BINARY_DIR}/logbook.png
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/logbook.cmake)
# Lessons are flown in the instructor's airplane unless another is asked for.
add_test(NAME fuview_flight_lesson_aircraft
         COMMAND flight_unlimited --data none --headless --lesson 0 --no-demo --seconds 1 --out ${CMAKE_CURRENT_BINARY_DIR}/lesson_aircraft.png)
set_tests_properties(fuview_flight_lesson_aircraft PROPERTIES PASS_REGULAR_EXPRESSION "flies as the Bellanca Decathlon")
add_test(NAME fuview_flight_version COMMAND flight_unlimited --version)
set_tests_properties(fuview_flight_version PROPERTIES PASS_REGULAR_EXPRESSION "flight_unlimited [0-9]+[.][0-9]+[.][0-9]+")
# On Christmas the first lesson starts with a greeting.
add_test(NAME fuview_flight_greeting
         COMMAND flight_unlimited --data none --headless --lesson 0 --no-demo --seconds 1 --out ${CMAKE_CURRENT_BINARY_DIR}/greeting.png)
set_tests_properties(fuview_flight_greeting PROPERTIES ENVIRONMENT "FU_DATE=12-25"
                     PASS_REGULAR_EXPRESSION "Merry Christmas")
# The level game notes its targets.
add_test(NAME fuview_flight_level_game
         COMMAND flight_unlimited --data none --headless --lesson 2 --seconds 8 --out ${CMAKE_CURRENT_BINARY_DIR}/level_game.png)
set_tests_properties(fuview_flight_level_game PROPERTIES PASS_REGULAR_EXPRESSION "Targets: 1[0-9][0-9] mph [0-9]+ feet")
# The instructor shows it first, then the student's try follows by itself.
add_test(NAME fuview_flight_demo
         COMMAND flight_unlimited --data none --headless --lesson 6 --seconds 5 --out ${CMAKE_CURRENT_BINARY_DIR}/demo.png)
set_tests_properties(fuview_flight_demo PROPERTIES PASS_REGULAR_EXPRESSION "the instructor flies")
add_test(NAME fuview_flight_after_demo
         COMMAND flight_unlimited --data none --headless --lesson 0 --seconds 26 --out ${CMAKE_CURRENT_BINARY_DIR}/after_demo.png)
set_tests_properties(fuview_flight_after_demo PROPERTIES PASS_REGULAR_EXPRESSION "Now it's your turn.*Score [0-9.]+ of 10"
                     FAIL_REGULAR_EXPRESSION "the instructor flies")
# The introduction comes before the demo, over the student's own flight.
add_test(NAME fuview_flight_welcome
         COMMAND flight_unlimited --data none --headless --lesson 6 --seconds 2.5 --out ${CMAKE_CURRENT_BINARY_DIR}/welcome.png)
set_tests_properties(fuview_flight_welcome PROPERTIES PASS_REGULAR_EXPRESSION "Welcome.*I'll show you first"
                     FAIL_REGULAR_EXPRESSION "the instructor flies;step  0")
# Without its parameters fu1995 can't fly: said so, not taken for a crash.
add_test(NAME fuview_flight_no_parameters
         COMMAND flight_unlimited --data none --headless --engine fu1995 --lesson 0
                 --out ${CMAKE_CURRENT_BINARY_DIR}/no_parameters.png)
set_tests_properties(fuview_flight_no_parameters PROPERTIES ENVIRONMENT "FU1995_PARAMS="
                     PASS_REGULAR_EXPRESSION "can't fly without its parameters")
