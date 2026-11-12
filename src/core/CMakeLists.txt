# Format readers, mesh/image types and exporters. Deliberately independent of gfx1993 so
# the extraction tools build and run without any renderer; glm (header-only) does the
# vector maths.
add_library(fuview_core STATIC
    IsoImage.cpp
    Lzw.cpp
    ResFile.cpp
    Mesh.cpp
    MeshIO.cpp
    LgImage.cpp
    GameData.cpp
    FuModel.cpp
    FuTerrain.cpp
    FuRecording.cpp
    FuHoops.cpp
    FuCockpit.cpp
    FuSound.cpp
    FuStrings.cpp
    FuInstructor.cpp
    FuLessons.cpp
    FuMovie.cpp
    FuBriefing.cpp
)
target_include_directories(fuview_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fuview_core PUBLIC fuview_glm)
target_compile_options(fuview_core PRIVATE -Wall -Wextra)

# The audio mixer: a library of its own, as the format readers above don't need it.
add_subdirectory(FuAudio)
