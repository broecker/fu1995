cmake_minimum_required(VERSION 3.24)
project(fuview
    VERSION 0.1.0
    DESCRIPTION "Flight Unlimited (1995) asset extractor and software-rendered viewer"
    LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Programs go to <build>/bin and libraries to <build>/lib, instead of next to their
# CMakeLists.txt in the build tree. Set before the dependencies are added, so their
# libraries land in lib/ too. Only when fuview is the top-level project, so a parent project
# keeps control of its own layout.
if(PROJECT_IS_TOP_LEVEL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
endif()

option(FUVIEW_WITH_SDL "Build the interactive SDL2 viewer window (headless rendering is always available)" ON)
option(FUVIEW_BUILD_TESTS "Build fuview's unit tests" ON)
option(FUVIEW_WITH_FIXES "Build the fixes for bugs in the game's data (src/fixes); the programs apply them unless switched off" ON)

option(FUVIEW_WITH_AREAS "Build support for custom areas (src/areas), flown over beside the game's own" ON)

set(FUVIEW_VERSION "" CACHE STRING "The version the programs show (empty: from git describe)")

include(cmake/Dependencies.cmake)

add_subdirectory(src/fixed)
add_subdirectory(src/core)
add_subdirectory(src/weather)
add_subdirectory(src/engine)
add_subdirectory(src/instructor)
add_subdirectory(src/human)
if(FUVIEW_WITH_FIXES)
    add_subdirectory(src/fixes)
endif()
if(FUVIEW_WITH_AREAS)
    add_subdirectory(src/areas)
endif()
add_subdirectory(src/tools)
add_subdirectory(src/viewer)
add_subdirectory(src/flight)

if(FUVIEW_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
