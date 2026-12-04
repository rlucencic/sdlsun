# sdlsun: Sun's SPARCstation 1 (sun4c) with SDL 3.
#
#   cmake -S . -B build -G Ninja && cmake --build build
#   build/sdlsun --help
#
# The workstation (components/sun4c) and its CPU (components/sparc) are
# this project's own, platform independent (no ESP32 sibling: no board
# runs a 20 MHz SPARC with megabytes of memory); the runtime sdlemu's
# (../sdlemu), cloned beside it with esp32emu (../esp32emu), as for every
# sdl* machine.
cmake_minimum_required(VERSION 3.20)
project(sdlsun C)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../sdlemu" sdlemu)

file(GLOB SUN4C_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/components/sun4c/*.c")
file(GLOB SPARC_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/components/sparc/*.c")
add_executable(sdlsun
    src/main.c
    src/settings.c
    ${SUN4C_SOURCES}
    ${SPARC_SOURCES})
target_include_directories(sdlsun PRIVATE
    src
    "${CMAKE_CURRENT_LIST_DIR}/components/sun4c/include"
    "${CMAKE_CURRENT_LIST_DIR}/components/sparc/include")
target_link_libraries(sdlsun PRIVATE sdlemu)
target_compile_options(sdlsun PRIVATE -Wall -Wextra -Wno-unused-parameter)

install(TARGETS sdlsun)
