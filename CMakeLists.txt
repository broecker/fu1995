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

option(FUVIEW_WITH_SDL "Build the interactive SDL2 viewer window (headless rendering is always available)" ON)
option(FUVIEW_BUILD_TESTS "Build fuview's unit tests" ON)

include(cmake/Dependencies.cmake)

add_subdirectory(src/core)
add_subdirectory(src/tools)
add_subdirectory(src/viewer)

if(FUVIEW_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
