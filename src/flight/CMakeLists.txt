# flight_unlimited: flies an aircraft over one of the game's areas with a flight
# engine (src/engine), drawn as fu_viewer draws (fuview_render).
add_executable(flight_unlimited main.cpp Flight.cpp FlightLesson.cpp)
target_link_libraries(flight_unlimited PRIVATE fuview_render fuview_engine
                      fuview_instructor fuview_human fuview_weather)
target_compile_options(flight_unlimited PRIVATE -Wall -Wextra)

if(FUVIEW_WITH_FIXES)
    target_compile_definitions(flight_unlimited PRIVATE FUVIEW_HAS_FIXES)
    target_link_libraries(flight_unlimited PRIVATE fuview_fixes)
endif()

if(FUVIEW_WITH_AREAS)
    target_compile_definitions(flight_unlimited PRIVATE FUVIEW_HAS_AREAS)
    target_link_libraries(flight_unlimited PRIVATE fuview_areas)
endif()

if(FUVIEW_WITH_SDL)
    target_compile_definitions(flight_unlimited PRIVATE FUVIEW_HAS_SDL)
    if(TARGET SDL2::SDL2main)
        target_link_libraries(flight_unlimited PRIVATE SDL2::SDL2main)
    endif()
    target_sources(flight_unlimited PRIVATE BoardView.cpp ControlsPage.cpp
                   CpuLoad.cpp FlightMenu.cpp FlightPanel.cpp FrameTimes.cpp
                   GraphicsPreview.cpp LayoutView.cpp MemoryUse.cpp Settings.cpp)
    target_link_libraries(flight_unlimited PRIVATE SDL2::SDL2 fuview_imgui)
endif()
