# To build for Windows on Linux: GCC for Windows, on Debian/Ubuntu from the
# package g++-mingw-w64-x86-64-posix. On Windows itself (MSYS2) it isn't needed.
#
#   cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=packaging/windows/mingw-w64.cmake
#
# With Wine installed, ctest runs the tests in it.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
# The -posix flavour: the other lacks std::thread before GCC 13.
set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)

# Never the libraries of the machine it is built on.
set(CMAKE_FIND_ROOT_PATH /usr/x86_64-w64-mingw32)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# GCC's libraries go into the programs, which then run without its DLLs.
set(CMAKE_EXE_LINKER_FLAGS_INIT -static)

find_program(FUVIEW_WINE wine)
if(FUVIEW_WINE)
    set(CMAKE_CROSSCOMPILING_EMULATOR ${FUVIEW_WINE})
endif()
