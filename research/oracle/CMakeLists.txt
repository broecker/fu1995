# The oracle: FLIGHT.EXE's own code, run natively on a DOSBox memory dump.
# Linux on x86-64 only, and not part of the project's build: configure it on
# its own, pointing at a build of the project (for glm and the engine):
#
#   cmake -S research/oracle -B build-oracle -DFUVIEW_BUILD=build
#   cmake --build build-oracle
#
# See README.md.
cmake_minimum_required(VERSION 3.20)
project(fu1995_oracle CXX)

if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
        CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64"))
  message(FATAL_ERROR "the oracle runs 32-bit code natively: Linux x86-64 only")
endif()

set(FUVIEW_BUILD "${CMAKE_CURRENT_SOURCE_DIR}/../../build" CACHE PATH
    "a build directory of the project (glm and the engine library)")
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# The dump is mapped at low addresses and the 32-bit code returns into this
# program, so the program must sit below 4 GB and not be position-independent.
set(CMAKE_POSITION_INDEPENDENT_CODE OFF)
add_compile_options(-O1)
add_link_options(-no-pie -Wl,-Ttext-segment=0x60000000)
include_directories(${ROOT}/src/engine/include ${ROOT}/src/weather/include ${ROOT}/src/core/include
                    ${ROOT}/src/fixed/include ${ROOT}/src/instructor/include
                    ${FUVIEW_BUILD}/_deps/glm-src)

foreach(tool mathtest aerotest steptest groundtest towtest wrecktest trace fu1995_params lessontest)
  add_executable(${tool} ${tool}.cpp oracle.cpp)
endforeach()
# The weather, with fuview's build of it.
add_executable(weathertest weathertest.cpp oracle.cpp)
target_link_libraries(weathertest ${FUVIEW_BUILD}/lib/libfuview_weather.a
                      ${FUVIEW_BUILD}/lib/libfuview_core.a)
add_executable(gradetest gradetest.cpp oracle.cpp)
target_link_libraries(gradetest ${FUVIEW_BUILD}/lib/libfuview_core.a)
add_executable(frametest frametest.cpp oracle.cpp)
target_link_libraries(frametest ${FUVIEW_BUILD}/lib/libfuview_engine.a
                      ${FUVIEW_BUILD}/lib/libfuview_core.a)
# The aircraft's set-up as fuview makes it from FLIGHT.EXE, against the game's.
add_executable(setuptest setuptest.cpp oracle.cpp)
target_link_libraries(setuptest ${FUVIEW_BUILD}/lib/libfuview_engine.a
                      ${FUVIEW_BUILD}/lib/libfuview_core.a)
# The lesson's arrow, its shape, colours and turn, against the game's drawing.
add_executable(arrowtest arrowtest.cpp oracle.cpp)
target_link_libraries(arrowtest ${FUVIEW_BUILD}/lib/libfuview_core.a)
# The port of the lesson checks against the game's, frame by frame.
add_executable(checktest checktest.cpp oracle.cpp
               ${ROOT}/src/instructor/Fu1995Checks.cpp)
# The lesson analyzer, fed the fu1995 engine's state, against the game's
# lesson code on the same flights (needs fuview's build of it).
add_executable(analyzertest analyzertest.cpp oracle.cpp)
target_link_libraries(analyzertest ${FUVIEW_BUILD}/lib/libfuview_instructor.a
                      ${FUVIEW_BUILD}/lib/libfuview_engine.a
                      ${FUVIEW_BUILD}/lib/libfuview_core.a)
