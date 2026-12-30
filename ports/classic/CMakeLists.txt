# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.24)
project(WeststarClassic C)
if(NOT CMAKE_SYSTEM_NAME STREQUAL "RetroPPC")
    message(FATAL_ERROR "Use the Retro68 PowerPC toolchain")
endif()
option(WESTSTAR_AUTOTEST "Write probe.status and exit for the Mac OS 9 test harness" OFF)
option(WESTSTAR_PROFILE_TEST "Build the Mac OS 9 HFS/SQLite profile probe" OFF)
include(patch.cmake)
option(WESTSTAR_BROWSER "Build the complete SDL browser" OFF)
include(sdl.cmake)
if(WESTSTAR_PROFILE_TEST)
    include(tests/profile.cmake)
    return()
endif()
include(html.cmake)
include(quickjs.cmake)

include(FetchContent)
FetchContent_Declare(weststar_zlib
    URL https://zlib.net/zlib-1.4.tar.xz
        https://github.com/madler/zlib/releases/download/v1.4/zlib-1.4.tar.xz
    URL_HASH SHA256=4f11c512053d7bab8d9e9b89bde3575add3e4c50a383b42ef6cb837035fc5a7c
    SOURCE_SUBDIR contrib)
FetchContent_MakeAvailable(weststar_zlib)
set(z "${weststar_zlib_SOURCE_DIR}")
add_library(weststar_z STATIC
    ${z}/adler32.c ${z}/compress.c ${z}/crc32.c ${z}/deflate.c
    ${z}/trees.c ${z}/zutil.c)
target_include_directories(weststar_z PUBLIC "${z}")

file(GLOB rasterizer ../../src/gfx/*.c)
add_library(weststar_gfx STATIC ${rasterizer})
target_include_directories(weststar_gfx PUBLIC ../../src/gfx)
target_link_libraries(weststar_gfx PUBLIC weststar_z m)

option(WESTSTAR_READER "Build the networked HTML reader" ON)
if(WESTSTAR_BROWSER)
    include(browser.cmake)
elseif(WESTSTAR_READER)
    include(reader.cmake)
else()
    add_application(Weststar main.c js_probe.c ../../src/quickjs_compat.c Weststar.r CREATOR WStr)
    target_link_libraries(Weststar weststar_html weststar_gfx weststar_js)
endif()
if(WESTSTAR_READER OR WESTSTAR_BROWSER)
    include(disk.cmake)
endif()
target_sources(Weststar PRIVATE sdl/compiler_tls.c)
target_compile_definitions(Weststar PRIVATE NS_SDL2)
target_compile_options(Weststar PRIVATE -ffunction-sections -fdata-sections)
if(WESTSTAR_AUTOTEST)
    target_compile_definitions(Weststar PRIVATE WESTSTAR_AUTOTEST)
endif()
