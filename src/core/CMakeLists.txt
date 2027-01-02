# Format readers, mesh/image types and exporters. Deliberately independent of gfx1993 so
# the extraction tools build and run without any renderer; glm (header-only) does the
# vector maths, fuview_fixed (header-only) the game's 16.16 arithmetic.
add_library(fuview_core STATIC
    Aircraft.cpp
    ConfigFile.cpp
    FindGame.cpp
    IsoImage.cpp
    LeImage.cpp
    PeImage.cpp
    Lzw.cpp
    ResFile.cpp
    Mesh.cpp
    MeshIO.cpp
    LgImage.cpp
    LgFont.cpp
    FuContents.cpp
    GameData.cpp
    FuModel.cpp
    FuTerrain.cpp
    FuRecording.cpp
    FuHoops.cpp
    FuCockpit.cpp
    FuAudio.cpp
    FuSound.cpp
    FuStrings.cpp
    FuInstructor.cpp
    FuFlightTrail.cpp
    FuWheels.cpp
    FuLessonArrow.cpp
    FuLessons.cpp
    FuNotepad.cpp
    FuScreens.cpp
    FuLayout.cpp
    Logbook.cpp
    LogbookPage.cpp
    FuMovie.cpp
    FuBriefing.cpp
    FuArcade.cpp
    FuFbo.cpp
    FboWalk.cpp
    FuParticles.cpp
    FuSmoke.cpp
    FuThermals.cpp
)
# The version, looked up at every build.
set(version_source ${CMAKE_CURRENT_BINARY_DIR}/Version.cpp)
add_custom_target(fuview_version BYPRODUCTS ${version_source}
    COMMAND ${CMAKE_COMMAND} -DOUTPUT=${version_source} -DOVERRIDE=${FUVIEW_VERSION}
            -DSOURCE=${PROJECT_SOURCE_DIR} -DFALLBACK=${PROJECT_VERSION}
            -P ${PROJECT_SOURCE_DIR}/cmake/Version.cmake
    COMMENT "" VERBATIM)
set_source_files_properties(${version_source} PROPERTIES GENERATED TRUE)
target_sources(fuview_core PRIVATE ${version_source})
add_dependencies(fuview_core fuview_version)
target_include_directories(fuview_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fuview_core PUBLIC fuview_glm PRIVATE fuview_fixed)
if(WIN32)
    # The user's folders (ConfigFile.cpp).
    target_link_libraries(fuview_core PRIVATE shell32 ole32 uuid)
endif()
target_compile_options(fuview_core PRIVATE -Wall -Wextra)
