# fu_flight: flies an aircraft over one of the game's areas with a flight engine
# (src/engine), drawn as fu_viewer draws (fuview_render).
add_executable(fu_flight main.cpp Flight.cpp FlightLesson.cpp)
target_link_libraries(fu_flight PRIVATE fuview_render fuview_engine
                      fuview_instructor fuview_human)
target_compile_options(fu_flight PRIVATE -Wall -Wextra)

if(FUVIEW_WITH_FIXES)
    target_compile_definitions(fu_flight PRIVATE FUVIEW_HAS_FIXES)
    target_link_libraries(fu_flight PRIVATE fuview_fixes)
endif()

if(FUVIEW_WITH_SDL)
    target_compile_definitions(fu_flight PRIVATE FUVIEW_HAS_SDL)
    if(TARGET SDL2::SDL2main)
        target_link_libraries(fu_flight PRIVATE SDL2::SDL2main)
    endif()
    target_sources(fu_flight PRIVATE BoardView.cpp ControlsPage.cpp CpuLoad.cpp
                   FlightMenu.cpp FlightPanel.cpp GraphicsPreview.cpp LayoutView.cpp
                   Settings.cpp)
    target_link_libraries(fu_flight PRIVATE SDL2::SDL2 fuview_imgui)
endif()
