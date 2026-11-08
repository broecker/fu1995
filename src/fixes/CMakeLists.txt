# Bugs found in Flight Unlimited's data and code, and fuview's fixes for them.
# Optional (FUVIEW_WITH_FIXES): without it, fuview shows the game exactly as it
# ships, bugs included.
add_library(fuview_fixes STATIC GameFixes.cpp)
target_include_directories(fuview_fixes PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fuview_fixes PUBLIC fuview_core)
target_compile_options(fuview_fixes PRIVATE -Wall -Wextra)
