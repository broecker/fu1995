add_executable(fu_res fu_res.cpp)
target_link_libraries(fu_res PRIVATE fuview_core)
target_compile_options(fu_res PRIVATE -Wall -Wextra)
