# The game's 16.16 fixed-point arithmetic, to the bit: the Fixed16 number type,
# Looking Glass's fix library as FLIGHT.EXE has it (square root, sine and cosine,
# arcsine, atan2) and the templates that build ported code with the game's
# arithmetic or with floats. Header only and with no dependencies, so that
# anything porting the game's code uses the same arithmetic.
add_library(fuview_fixed INTERFACE)
target_include_directories(fuview_fixed INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(fuview_fixed INTERFACE cxx_std_20)
