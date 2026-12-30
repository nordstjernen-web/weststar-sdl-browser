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

# Apply the platform changes only to build-local copies, including the
# public configuration that Weststar sees through <SDL2/...>.
set(sdl_dir "${CMAKE_CURRENT_BINARY_DIR}/sdl2")
set(sdl_patch "${CMAKE_CURRENT_LIST_DIR}/sdl/threads.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sdl_patch}")
set(stage "${CMAKE_CURRENT_BINARY_DIR}/patch-stage/sdl")
file(COPY "${weststar_sdl2_SOURCE_DIR}/src/" DESTINATION "${stage}/src")
file(COPY "${weststar_sdl2_SOURCE_DIR}/include/"
     DESTINATION "${stage}/include"
     FILES_MATCHING PATTERN "*.h")
find_program(PATCH_EXECUTABLE patch REQUIRED)
execute_process(COMMAND "${PATCH_EXECUTABLE}" -s -p1 --batch --forward -i "${sdl_patch}"
    WORKING_DIRECTORY "${stage}" COMMAND_ERROR_IS_FATAL ANY)
if(WESTSTAR_BROWSER AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/sdl/video.cmake")
    include(sdl/video.cmake)
    classic_video_patch("${stage}")
endif()
classic_copy_tree("${stage}" "${sdl_dir}")
classic_copy_tree("${sdl_dir}/include" "${CMAKE_CURRENT_BINARY_DIR}/include/SDL2")

set(sdl_sources)
foreach(dir IN ITEMS . atomic audio audio/dummy cpuinfo events file filesystem/dummy
        haptic haptic/dummy hidapi joystick joystick/dummy libm loadso/dummy
        locale locale/dummy misc misc/dummy power render render/software
        sensor sensor/dummy stdlib thread thread/generic timer
        video video/dummy video/yuv2rgb)
    file(GLOB units "${sdl_dir}/src/${dir}/*.c")
    list(APPEND sdl_sources ${units})
endforeach()
list(REMOVE_ITEM sdl_sources
    "${sdl_dir}/src/thread/generic/SDL_systhread.c"
    "${sdl_dir}/src/thread/generic/SDL_syssem.c")
add_library(weststar_sdl STATIC ${sdl_sources}
    "${CMAKE_CURRENT_LIST_DIR}/sdl/ticks.c"
    "${CMAKE_CURRENT_LIST_DIR}/sdl/threads.c"
    "${CMAKE_CURRENT_LIST_DIR}/sdl/thread_probe.c")
target_include_directories(weststar_sdl PRIVATE "${sdl_dir}/src"
    PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/include" "${CMAKE_CURRENT_BINARY_DIR}/include/SDL2")
target_compile_definitions(weststar_sdl PRIVATE DYNAPI_NEEDS_DLOPEN HAVE_LIBC
    HAVE_STDLIB_H HAVE_STRING_H HAVE_STDIO_H HAVE_MATH_H HAVE_CTYPE_H
    HAVE_MALLOC HAVE_CALLOC HAVE_REALLOC HAVE_FREE HAVE_MEMCPY HAVE_MEMSET
    HAVE_MEMMOVE HAVE_MEMCMP HAVE_STRLEN HAVE_STRCMP HAVE_STRNCMP HAVE_STRCHR
    HAVE_STRRCHR HAVE_STRSTR HAVE_QSORT HAVE_VSNPRINTF)
target_link_libraries(weststar_sdl PUBLIC m ThreadsLib)
if(WESTSTAR_BROWSER AND COMMAND classic_video_sources)
    classic_video_sources()
endif()
