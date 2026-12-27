# Writes ${OUTPUT}, what fuview::version() returns. Run at every build (see
# src/core/CMakeLists.txt), so it names the commit that is built; the file only
# changes when the version does.
#
#   OVERRIDE   the version, if it is given (a release's)
#   SOURCE     the project's folder: else it comes from git's last tag there
#   FALLBACK   without git or a tag: the project's version
cmake_minimum_required(VERSION 3.24) # a script has no policies of its project

set(version "${OVERRIDE}")
if(version STREQUAL "" AND EXISTS "${SOURCE}/.git")
    find_package(Git QUIET)
    if(GIT_FOUND)
        execute_process(COMMAND ${GIT_EXECUTABLE} describe --tags --always --dirty
                        WORKING_DIRECTORY ${SOURCE} OUTPUT_VARIABLE version
                        OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(version MATCHES "^[0-9a-f]+(-dirty)?$") # a commit, no tag
            set(version "${FALLBACK}-g${version}")
        endif()
    endif()
endif()
if(version STREQUAL "")
    set(version "${FALLBACK}")
endif()
string(REGEX REPLACE "^v" "" version "${version}")
file(CONFIGURE OUTPUT "${OUTPUT}" @ONLY CONTENT
"// Written by cmake/Version.cmake.
#include \"fuview/Version.h\"

const char *fuview::version() { return \"@version@\"; }
")
