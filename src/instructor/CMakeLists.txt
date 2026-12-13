# Lesson analyzers: the flight instructor's judgement of a maneuver (where the
# pilot is along it, what the instructor says and shows, the grade) behind one
# interface, as the flight engines are; the game's own (as far as it is decoded)
# and the registry to choose among them. fuview_core and fuview_engine only.
add_library(fuview_instructor STATIC
    LessonAnalyzer.cpp
    AnalyzerRegistry.cpp
    Fu1995Analyzer.cpp
)
target_include_directories(fuview_instructor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fuview_instructor PUBLIC fuview_core fuview_engine)
target_compile_options(fuview_instructor PRIVATE -Wall -Wextra)
