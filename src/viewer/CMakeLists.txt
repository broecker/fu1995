# The renderer and the orbit camera (SceneRenderer.h, OrbitCamera.h) and the FBO's
# room (FboView.h), shared with flight_unlimited.
add_library(fuview_render STATIC SceneRenderer.cpp ShadowMap.cpp FboView.cpp)
target_include_directories(fuview_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fuview_render PUBLIC fuview_core gfx1993)
target_compile_options(fuview_render PRIVATE -Wall -Wextra)

add_executable(fu_viewer
    main.cpp
    Viewer.cpp
    GameCatalog.cpp
)
target_link_libraries(fu_viewer PRIVATE fuview_render fuview_instructor)
target_compile_options(fu_viewer PRIVATE -Wall -Wextra)

if(FUVIEW_WITH_FIXES)
    target_compile_definitions(fu_viewer PRIVATE FUVIEW_HAS_FIXES)
    target_link_libraries(fu_viewer PRIVATE fuview_fixes)
endif()

if(FUVIEW_WITH_AREAS)
    target_compile_definitions(fu_viewer PRIVATE FUVIEW_HAS_AREAS)
    target_link_libraries(fu_viewer PRIVATE fuview_areas)
endif()

if(FUVIEW_WITH_SDL)
    target_compile_definitions(fu_viewer PRIVATE FUVIEW_HAS_SDL)
    if(TARGET SDL2::SDL2main)
        target_link_libraries(fu_viewer PRIVATE SDL2::SDL2main)
    endif()
    target_sources(fu_viewer PRIVATE ViewerPanel.cpp FilesTab.cpp LogbookTab.cpp)
    target_link_libraries(fu_viewer PRIVATE SDL2::SDL2 fuview_imgui)
endif()
