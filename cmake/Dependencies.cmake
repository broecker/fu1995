# Third-party dependencies.
#
# gfx1993 is used strictly as a library: it is fetched at a pinned commit and only its
# `gfx1993` target is configured and built (not its examples and tests, so their
# dependencies aren't downloaded either).
# To build against a local checkout instead, configure with
#   -DFETCHCONTENT_SOURCE_DIR_GFX1993=/path/to/gfx1993

include(FetchContent)

# SDL2 for the viewer window. Not 2.30.0 on Windows: it doesn't compile with current
# MinGW-w64 headers (XINPUT_CAPABILITIES_EX).
if(FUVIEW_WITH_SDL)
    find_package(SDL2 CONFIG QUIET)
    if(NOT SDL2_FOUND)
        message(STATUS "fuview: SDL2 not found on the system, fetching it "
                       "(install libsdl2-dev to use the system copy)")
        set(SDL_TEST OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(SDL2
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG        release-2.30.12
            GIT_SHALLOW    TRUE)
        FetchContent_MakeAvailable(SDL2)
    endif()
endif()

# Dear ImGui for the viewer's control panel (same release as gfx1993's examples).
# It has no CMake package, so its core and the SDL2 + SDL_Renderer backends are
# built here as a static library.
if(FUVIEW_WITH_SDL)
    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG        v1.92.9b
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(imgui)
    add_library(fuview_imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer2.cpp)
    target_include_directories(fuview_imgui SYSTEM PUBLIC
        ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
    target_link_libraries(fuview_imgui PUBLIC SDL2::SDL2)
endif()

# tinygltf reads the custom areas' FBOs (src/areas). It is one header, used without
# its own CMake project; SOURCE_SUBDIR names a folder without one, so none is added.
if(FUVIEW_WITH_AREAS)
    FetchContent_Declare(tinygltf
        GIT_REPOSITORY https://github.com/syoyo/tinygltf.git
        GIT_TAG        v2.9.7
        GIT_SHALLOW    TRUE
        SOURCE_SUBDIR  cmake)
    FetchContent_MakeAvailable(tinygltf)
endif()

# glm for vectors and matrices, in the format readers as well as the viewer. gfx1993 uses
# the same release and looks for it the same way; declared here first, so both share one
# copy. fuview_glm carries its headers (as system headers) without gfx1993, so the
# readers and tools still build without the renderer.
find_package(glm CONFIG QUIET)
if(NOT glm_FOUND)
    FetchContent_Declare(glm
        GIT_REPOSITORY https://github.com/g-truc/glm.git
        GIT_TAG        1.0.1
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(glm)
endif()
add_library(fuview_glm INTERFACE)
# The gtx extensions (ray-triangle intersection, vector rotation) need this; gfx1993 sets
# it too.
target_compile_definitions(fuview_glm INTERFACE GLM_ENABLE_EXPERIMENTAL)
if(DEFINED glm_SOURCE_DIR)
    target_include_directories(fuview_glm SYSTEM INTERFACE ${glm_SOURCE_DIR})
else()
    target_link_libraries(fuview_glm INTERFACE glm::glm)
endif()

# A viewer doesn't need gfx1993's Tracy profiling zones (an always-on Tracy client also
# buffers every event in memory until a profiler connects).
set(GFX1993_ENABLE_TRACY OFF CACHE BOOL "" FORCE)
# Only the library: gfx1993's examples and tests would download Dear ImGui and GUnit (with
# submodules, ~0.5 GB) at configure time. These are also gfx1993's defaults when it isn't
# the top-level project; set here so they can't be switched on by accident.
set(GFX1993_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GFX1993_BUILD_TESTS OFF CACHE BOOL "" FORCE)
# None of our shaders has varyings of its own, and every fragment carries them all: the
# fewest there can be.
set(GFX1993_SHADER_VARYING_COUNT 1 CACHE STRING "" FORCE)

# Needs gfx1993 at or after 5086b82:
# - 3610070 declares the glm dependency, builds with Tracy off, and keeps back faces when
#   culling is off;
# - 5086b82 skips the examples and tests as a subproject, and shades small triangles on
#   the calling thread (about 9x faster on terrain).
# The pin is newer than that:
# - 938f6b7 drops OpenMP, whose second set of threads cost more than it saved;
# - dcc1b90 names the pool's threads ("gfx-worker"), which flight_unlimited's CPU display shows;
# - edb16ae interpolates colours and texture coordinates perspective-correctly;
# - fea831d draws triangles about 12 to 15 times faster, with the same images;
# - 4dc7514 keeps lines inside the screen; they could write past the depth buffer and crash
#   (wireframe);
# - 0f67533 adds TiledRasterizer, which draws by tiles of the screen;
# - 9af854d keeps textures in 8 bits a channel, so the photos are drawn without a copy;
# - 4fdd0bb lets us choose the number of varyings (below);
# - f2ce3d2 closes cracks between triangles that are clipped at the edge of the screen.
# The pin lives outside the cache so updating it here takes effect in existing build trees;
# set FUVIEW_GFX1993_TAG to override it.
set(FUVIEW_GFX1993_TAG "" CACHE STRING "gfx1993 git commit/tag to build against (empty: fuview's pin)")
# Build trees configured by the first fuview snapshot cached its pin (1d13133) here; that
# revision needs workarounds fuview no longer has, so treat it as unset.
if(FUVIEW_GFX1993_TAG STREQUAL "1d131336b4804dbb5a2b46974d3674279f4ca623")
    set(FUVIEW_GFX1993_TAG "" CACHE STRING "gfx1993 git commit/tag to build against (empty: fuview's pin)" FORCE)
endif()
set(_fuview_gfx1993_tag "f2ce3d2c9a1f14a4e3d94a7c7f7f156d8a7a3e1c")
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

# Build trees configured with an older pin still hold gfx1993's test registrations, and
# CMake doesn't regenerate those files once gfx1993 stops adding its tests directory, so
# ctest would list 11 gfx1993 tests that were never built. Remove the leftovers, and the
# CTestCustom.cmake that used to hide them.
file(REMOVE ${CMAKE_BINARY_DIR}/CTestCustom.cmake
            ${gfx1993_BINARY_DIR}/tests/CTestTestfile.cmake
            ${gfx1993_BINARY_DIR}/examples/CTestTestfile.cmake)
