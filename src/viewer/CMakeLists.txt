add_executable(fu_viewer
    main.cpp
    Viewer.cpp
    GameCatalog.cpp
    SceneRenderer.cpp
)
target_link_libraries(fu_viewer PRIVATE fuview_core fuview_audio gfx1993)
target_compile_options(fu_viewer PRIVATE -Wall -Wextra)

if(FUVIEW_WITH_FIXES)
    target_compile_definitions(fu_viewer PRIVATE FUVIEW_HAS_FIXES)
    target_link_libraries(fu_viewer PRIVATE fuview_fixes)
endif()

if(FUVIEW_WITH_SDL)
    target_compile_definitions(fu_viewer PRIVATE FUVIEW_HAS_SDL)
    if(TARGET SDL2::SDL2main)
        target_link_libraries(fu_viewer PRIVATE SDL2::SDL2main)
    endif()
    target_sources(fu_viewer PRIVATE ViewerPanel.cpp)
    target_link_libraries(fu_viewer PRIVATE SDL2::SDL2 fuview_imgui)
endif()
