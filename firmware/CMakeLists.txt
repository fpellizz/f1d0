cmake_minimum_required(VERSION 3.16)

# firmware version from the firmware tags only (vX.Y.Z): the Android app has its own tags (app-vX.Y.Z)
execute_process(COMMAND git describe --tags --match "v[0-9]*" --always --dirty
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE PROJECT_VER OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(f1d0)
