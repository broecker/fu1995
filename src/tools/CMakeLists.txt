add_executable(fu_res fu_res.cpp)
target_link_libraries(fu_res PRIVATE fuview_core)
target_compile_options(fu_res PRIVATE -Wall -Wextra)

# The flight engines from the command line: list, fly, validate.
add_executable(fu_engine_cli fu_engine_cli.cpp)
target_link_libraries(fu_engine_cli PRIVATE fuview_engine)
target_compile_options(fu_engine_cli PRIVATE -Wall -Wextra)
