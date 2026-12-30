# Custom areas: terrains that don't come from the game, one zip file each, made by
# src/tools/fu_area. Optional (FUVIEW_WITH_AREAS): without it, only the game's own
# areas can be flown over.
add_library(fuview_areas STATIC CustomAreas.cpp AreaFiles.cpp GltfFbo.cpp StbImage.cpp)
target_include_directories(fuview_areas PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(fuview_areas SYSTEM PRIVATE ${tinygltf_SOURCE_DIR})
target_link_libraries(fuview_areas PUBLIC fuview_core)
target_compile_options(fuview_areas PRIVATE -Wall -Wextra)
# stb_image.h is as its author ships it.
set_source_files_properties(StbImage.cpp PROPERTIES COMPILE_OPTIONS "-w")
