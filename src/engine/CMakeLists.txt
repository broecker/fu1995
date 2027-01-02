# Flight engines: the pilot's controls and their input mapping, the interface any
# flight model implements, the host that switches models in flight (also on a thread
# of its own), the built-in engines and the harness that scores an engine against the
# game's recordings. No renderer and no window or device code: fuview_core,
# fuview_fixed, fuview_weather and glm only (include/fuengine/SdlInput.h is a header for programs
# that have SDL).
find_package(Threads REQUIRED)
add_library(fuview_engine STATIC
    Controls.cpp
    Input.cpp
    StickSetup.cpp
    AircraftState.cpp
    Envelope.cpp
    EngineRegistry.cpp
    Simulation.cpp
    SimulationThread.cpp
    BallisticEngine.cpp
    ReplayEngine.cpp
    FlightRecorder.cpp
    SimpleEngine.cpp
    Fu1995Engine.cpp
    Fu1995SetUp.cpp
    Validation.cpp
    Wreckage.cpp
)
target_include_directories(fuview_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fuview_engine PUBLIC fuview_core fuview_fixed fuview_weather Threads::Threads)
target_compile_options(fuview_engine PRIVATE -Wall -Wextra)
# Its results are compared with the game's to the bit: no fused multiply-adds.
set_source_files_properties(Fu1995SetUp.cpp PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
