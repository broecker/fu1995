# Human factors: what the g-load and the sun do to the pilot's sight, behind one
# interface as the flight engines are; none at all, the game's own effects, and the
# registry to choose among them. No renderer: it works on a finished picture.
# fuview_core and glm only.
add_library(fuview_human STATIC
    HumanFactors.cpp
    HumanFactorsRegistry.cpp
    NoHumanFactors.cpp
    Fu1995HumanFactors.cpp
)
target_include_directories(fuview_human PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fuview_human PUBLIC fuview_core)
target_compile_options(fuview_human PRIVATE -Wall -Wextra)
