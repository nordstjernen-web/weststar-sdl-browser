# SPDX-License-Identifier: GPL-3.0-or-later
include(FetchContent)
set(sdl_wrap "${CMAKE_CURRENT_LIST_DIR}/../../subprojects/sdl2.wrap")
file(STRINGS "${sdl_wrap}" sdl_archive REGEX "^source_filename = ")
file(STRINGS "${sdl_wrap}" sdl_hash REGEX "^source_hash = ")
string(REPLACE "source_filename = " "" sdl_archive "${sdl_archive}")
string(REPLACE "source_hash = " "" sdl_hash "${sdl_hash}")
FetchContent_Declare(weststar_sdl2
    URL "https://www.libsdl.org/release/${sdl_archive}"
    URL_HASH "SHA256=${sdl_hash}"
    SOURCE_SUBDIR src)
FetchContent_MakeAvailable(weststar_sdl2)

set(sdl_sources)
foreach(dir IN ITEMS . atomic audio audio/dummy cpuinfo events file filesystem/dummy
        haptic haptic/dummy hidapi joystick joystick/dummy libm loadso/dummy
        locale locale/dummy misc misc/dummy power render render/software
        sensor sensor/dummy stdlib thread thread/generic timer
        video video/dummy video/yuv2rgb)
    file(GLOB units "${weststar_sdl2_SOURCE_DIR}/src/${dir}/*.c")
    list(APPEND sdl_sources ${units})
endforeach()
add_library(weststar_sdl STATIC ${sdl_sources} "${CMAKE_CURRENT_LIST_DIR}/sdl/ticks.c")
file(COPY "${weststar_sdl2_SOURCE_DIR}/include/"
     DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/include/SDL2"
     FILES_MATCHING PATTERN "*.h")
target_include_directories(weststar_sdl PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/include"
    "${CMAKE_CURRENT_BINARY_DIR}/include/SDL2")
target_compile_definitions(weststar_sdl PRIVATE DYNAPI_NEEDS_DLOPEN HAVE_LIBC
    HAVE_STDLIB_H HAVE_STRING_H HAVE_STDIO_H HAVE_MATH_H HAVE_CTYPE_H
    HAVE_MALLOC HAVE_CALLOC HAVE_REALLOC HAVE_FREE HAVE_MEMCPY HAVE_MEMSET
    HAVE_MEMMOVE HAVE_MEMCMP HAVE_STRLEN HAVE_STRCMP HAVE_STRNCMP HAVE_STRCHR
    HAVE_STRRCHR HAVE_STRSTR HAVE_QSORT HAVE_VSNPRINTF)
target_link_libraries(weststar_sdl PUBLIC m)
