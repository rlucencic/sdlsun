# sdlsun: Sun's SPARCstation 1 (sun4c) with SDL 3.
#
#   cmake -S . -B build -G Ninja && cmake --build build
#   build/sdlsun --help
#
# The workstation and its CPU are esp32sun's (../esp32sun/components/sun4c
# and sparc, platform independent: the Tab5's project, which comes first by
# the user's order), the runtime sdlemu's (../sdlemu), cloned side by side
# with esp32emu (../esp32emu) as for every sdl* machine.
cmake_minimum_required(VERSION 3.21)
project(sdlsun C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

set(ESP32SUN_DIR "${CMAKE_CURRENT_LIST_DIR}/../esp32sun" CACHE PATH "esp32sun checkout: the workstation")
if(NOT EXISTS "${ESP32SUN_DIR}/components/sun4c/include/sun4c.h")
    message(FATAL_ERROR "No esp32sun at ${ESP32SUN_DIR}: clone it beside sdlsun")
endif()

add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../sdlemu" sdlemu)

file(GLOB SUN4C_SOURCES CONFIGURE_DEPENDS "${ESP32SUN_DIR}/components/sun4c/*.c")
file(GLOB SUN4M_SOURCES CONFIGURE_DEPENDS "${ESP32SUN_DIR}/components/sun4m/*.c")
file(GLOB SPARC_SOURCES CONFIGURE_DEPENDS "${ESP32SUN_DIR}/components/sparc/*.c")
add_executable(sdlsun
    src/main.c
    src/settings.c
    ${SUN4C_SOURCES}
    ${SUN4M_SOURCES}
    ${SPARC_SOURCES})
target_include_directories(sdlsun PRIVATE
    src
    "${ESP32SUN_DIR}/components/sun4c/include"
    "${ESP32SUN_DIR}/components/sun4m/include"
    "${ESP32SUN_DIR}/components/sparc/include")
# The serial chip, the terminal on ttya, the SCSI targets and the disks'
# free space: esp32emu's,
# shared with esp32sgi
sdlemu_add_cores(sdlsun z8530 term scsi diskspace usernet am7990)
target_link_libraries(sdlsun PRIVATE sdlemu)
sdlemu_runtime_dlls(sdlsun)
sdlemu_warnings(sdlsun)

install(TARGETS sdlsun)
