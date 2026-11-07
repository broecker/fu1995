# Third-party dependencies.
#
# gfx1993 is used strictly as a library: it is fetched at a pinned commit and only its
# `gfx1993` target is built (its examples and tests are excluded from the build).
# To build against a local checkout instead, configure with
#   -DFETCHCONTENT_SOURCE_DIR_GFX1993=/path/to/gfx1993

include(FetchContent)

# SDL2 is resolved first so that gfx1993's own example setup reuses the same copy.
if(FUVIEW_WITH_SDL)
    find_package(SDL2 CONFIG QUIET)
    if(NOT SDL2_FOUND)
        message(STATUS "fuview: SDL2 not found on the system, fetching it "
                       "(install libsdl2-dev to use the system copy)")
        set(SDL_TEST OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(SDL2
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG        release-2.30.0
            GIT_SHALLOW    TRUE)
        FetchContent_MakeAvailable(SDL2)
    endif()
endif()

# A viewer doesn't need gfx1993's Tracy profiling zones (an always-on Tracy client also
# buffers every event in memory until a profiler connects).
set(GFX1993_ENABLE_TRACY OFF CACHE BOOL "" FORCE)

# Needs gfx1993 at or after 3610070: earlier revisions don't declare their glm/OpenMP
# dependencies, can't build with Tracy off, and drop back faces even with culling off.
# The pin lives outside the cache so updating it here takes effect in existing build trees;
# set FUVIEW_GFX1993_TAG to override it.
set(FUVIEW_GFX1993_TAG "" CACHE STRING "gfx1993 git commit/tag to build against (empty: fuview's pin)")
# Build trees configured by the first fuview snapshot cached its pin (1d13133) here; that
# revision needs workarounds fuview no longer has, so treat it as unset.
if(FUVIEW_GFX1993_TAG STREQUAL "1d131336b4804dbb5a2b46974d3674279f4ca623")
    set(FUVIEW_GFX1993_TAG "" CACHE STRING "gfx1993 git commit/tag to build against (empty: fuview's pin)" FORCE)
endif()
set(_fuview_gfx1993_tag "3610070fb0df9894f74adf8abdd3398e5e1c6dad")
if(FUVIEW_GFX1993_TAG)
    set(_fuview_gfx1993_tag "${FUVIEW_GFX1993_TAG}")
endif()

if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
    FetchContent_Declare(gfx1993
        GIT_REPOSITORY https://github.com/broecker/gfx1993.git
        GIT_TAG        ${_fuview_gfx1993_tag}
        EXCLUDE_FROM_ALL)
    FetchContent_MakeAvailable(gfx1993)
else()
    FetchContent_Declare(gfx1993
        GIT_REPOSITORY https://github.com/broecker/gfx1993.git
        GIT_TAG        ${_fuview_gfx1993_tag})
    FetchContent_GetProperties(gfx1993)
    if(NOT gfx1993_POPULATED)
        FetchContent_Populate(gfx1993)
        add_subdirectory(${gfx1993_SOURCE_DIR} ${gfx1993_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif()
endif()

# gfx1993 registers CTest tests for executables that are excluded from our build; tell
# ctest to skip them so `ctest` in this build tree only runs fuview's tests.
get_directory_property(_gfx1993_tests DIRECTORY ${gfx1993_SOURCE_DIR}/tests TESTS)
if(_gfx1993_tests)
    list(JOIN _gfx1993_tests " " _gfx1993_tests_str)
    file(WRITE ${CMAKE_BINARY_DIR}/CTestCustom.cmake
        "set(CTEST_CUSTOM_TESTS_IGNORE \${CTEST_CUSTOM_TESTS_IGNORE} ${_gfx1993_tests_str})\n")
endif()
