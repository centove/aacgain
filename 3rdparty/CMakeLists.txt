include(ExternalProject)

IF(UNIX)
include(ProcessorCount)
ProcessorCount(N)

# The third-party libraries are built quietly: their own warnings, and the
# autotools' notes about their build scripts, aren't aacgain's to fix.
# With a Makefile generator, $(MAKE) shares the outer make's job slots;
# other generators run make with one job per processor.
if(CMAKE_GENERATOR MATCHES "Makefiles")
  set(SUBMAKE "$(MAKE)")
else()
  set(SUBMAKE make -j ${N})
endif()
set(AUTORECONF autoreconf -fi --warnings=none)
# Extra compiler flags for them, such as a distribution's hardening flags.
set(AACGAIN_3RDPARTY_FLAGS "" CACHE STRING "Extra compiler flags for the bundled third-party libraries")
set(QUIET_FLAGS "CFLAGS=-O2 -w ${AACGAIN_3RDPARTY_FLAGS}" "CXXFLAGS=-O2 -w ${AACGAIN_3RDPARTY_FLAGS}")

IF(AACGAIN_BUNDLED_FAAD2)
ExternalProject_Add(faad2_proj
                    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/faad2"
                    CONFIGURE_COMMAND ${AUTORECONF} && ./configure --prefix=${CMAKE_CURRENT_BINARY_DIR} --disable-shared --enable-static ${QUIET_FLAGS}
                    BUILD_COMMAND ${SUBMAKE}
                    INSTALL_COMMAND ${SUBMAKE} install LIBTOOLFLAGS=--quiet
                    BUILD_IN_SOURCE 1
                   )
ENDIF(AACGAIN_BUNDLED_FAAD2)

ExternalProject_Add(mp4v2_proj
                    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mp4v2"
                    CONFIGURE_COMMAND ${AUTORECONF} && ./configure --prefix=${CMAKE_CURRENT_BINARY_DIR} --disable-shared --enable-static ${QUIET_FLAGS}
                    BUILD_COMMAND ${SUBMAKE}
                    INSTALL_COMMAND ${SUBMAKE} install LIBTOOLFLAGS=--quiet
                    BUILD_IN_SOURCE 1
                   )

set(PREFIX_CLEAN_DIRS bin include lib share)
set_directory_properties(PROPERTIES ADDITIONAL_CLEAN_FILES "${PREFIX_CLEAN_DIRS}")
ENDIF(UNIX)

IF(WIN32)
ExternalProject_Add(faad2_proj
	SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/faad2"
		    CONFIGURE_COMMAND ""
		    BUILD_COMMAND msbuild project/msvc/faad2.sln -t:libfaad -p:Configuration=Release -p:Platform=x64 -maxcpucount
		    INSTALL_COMMAND ""
		    BUILD_IN_SOURCE 1
		   )
ExternalProject_Add(mp4v2_proj
		    SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/mp4v2"
		    CONFIGURE_COMMAND ""
		    BUILD_COMMAND msbuild mp4v2-Win/mp4v2.sln -t:libmp4v2 -p:Configuration=Release -p:Platform=x64 -maxcpucount
		    INSTALL_COMMAND ""
		    BUILD_IN_SOURCE 1
		   )
ENDIF(WIN32)

add_library(mp4v2 STATIC IMPORTED GLOBAL)

IF(UNIX)
set(FAAD_LIB_PATH "${CMAKE_CURRENT_BINARY_DIR}/lib/libfaad.a")
set(MP4V2_LIB_PATH "${CMAKE_CURRENT_BINARY_DIR}/lib/libmp4v2.a")
ENDIF(UNIX)

if(WIN32)
set(FAAD_LIB_PATH "${PROJECT_SOURCE_DIR}/3rdparty/faad2/project/msvc/x64/Release/libfaad.lib")
set(MP4V2_LIB_PATH "${PROJECT_SOURCE_DIR}/3rdparty/mp4v2/mp4v2-Win/bin/x64/Release/libmp4v2.lib")
ENDIF(WIN32)

IF(AACGAIN_BUNDLED_FAAD2)
add_library(faad2 STATIC IMPORTED GLOBAL)
set_target_properties(faad2 PROPERTIES IMPORTED_LOCATION "${FAAD_LIB_PATH}")
ELSE(AACGAIN_BUNDLED_FAAD2)
add_library(faad2 UNKNOWN IMPORTED GLOBAL)
set_target_properties(faad2 PROPERTIES
                      IMPORTED_LOCATION "${FAAD2_LIBRARY}"
                      INTERFACE_INCLUDE_DIRECTORIES "${FAAD2_INCLUDE_DIR}")
ENDIF(AACGAIN_BUNDLED_FAAD2)
set_target_properties(mp4v2 PROPERTIES IMPORTED_LOCATION "${MP4V2_LIB_PATH}")
