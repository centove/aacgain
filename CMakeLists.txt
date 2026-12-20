cmake_minimum_required(VERSION 3.10)
project(aacgain VERSION 2.0.0)

# aacgain uses only libfaad's public API, so by default it links the faad2
# library the system provides. Windows has no system faad2: there, and when
# asked for, the faad2 submodule in 3rdparty/faad2 is built instead.
option(AACGAIN_BUNDLED_FAAD2 "Build the faad2 submodule instead of using the system libfaad" OFF)
if(WIN32)
  set(AACGAIN_BUNDLED_FAAD2 ON)
endif()

# Turn compiler warnings in aacgain's own code into errors. CI builds with
# this on, so that the build stays free of warnings.
option(AACGAIN_WERROR "Treat compiler warnings in aacgain's own sources as errors" OFF)

if(NOT AACGAIN_BUNDLED_FAAD2)
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(PC_FAAD2 QUIET faad2)
  endif()
  find_path(FAAD2_INCLUDE_DIR neaacdec.h HINTS ${PC_FAAD2_INCLUDE_DIRS})
  find_library(FAAD2_LIBRARY NAMES faad HINTS ${PC_FAAD2_LIBRARY_DIRS})
  if(NOT FAAD2_INCLUDE_DIR OR NOT FAAD2_LIBRARY)
    message(FATAL_ERROR "libfaad (faad2) was not found. Install its development "
                        "package (libfaad-dev, faad2-devel or faad2), or configure with "
                        "-DAACGAIN_BUNDLED_FAAD2=ON to build the faad2 submodule.")
  endif()
  message(STATUS "Using system libfaad: ${FAAD2_LIBRARY} ${PC_FAAD2_VERSION}")
endif()

add_subdirectory(3rdparty)

add_definitions(-DHAVE_CONFIG_H -DAACGAIN)

include(CheckIncludeFile)
include(CheckIncludeFiles)
check_include_file("inttypes.h" HAVE_INTTYPES_H)
check_include_file("stdint.h" HAVE_STDINT_H)
check_include_files("stdlib.h;stdarg.h;string.h;float.h" STDC_HEADERS)

configure_file("${PROJECT_SOURCE_DIR}/config.h.in"
               "${PROJECT_BINARY_DIR}/config.h"
              )
include_directories("${PROJECT_BINARY_DIR}")
include_directories("${PROJECT_SOURCE_DIR}/aacgain")

add_subdirectory(mp3gain)
add_subdirectory(aacgain)
