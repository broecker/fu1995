# The weather: how the air moves, behind one interface as the flight engines are;
# still air, the game's own thermals and wind, our own, and the registry to choose among them.
# The engines ask it for the air around the aircraft. fuview_fixed and glm only.
add_library(fuview_weather STATIC
    Weather.cpp
    WeatherRegistry.cpp
    Fu1995Weather.cpp
    CustomWeather.cpp
)
target_include_directories(fuview_weather PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(fuview_weather PUBLIC fuview_core fuview_fixed)
target_compile_options(fuview_weather PRIVATE -Wall -Wextra)
