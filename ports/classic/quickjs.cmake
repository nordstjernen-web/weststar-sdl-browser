# SPDX-License-Identifier: GPL-3.0-or-later
# Use Weststar's QuickJS-ng patches and bytecode format in the offline test.
set(packages "${CMAKE_CURRENT_LIST_DIR}/../../subprojects")
set(wrap "${packages}/quickjs-ng.wrap")
file(STRINGS "${wrap}" revision REGEX "^revision = ")
string(REPLACE "revision = " "" revision "${revision}")
FetchContent_Declare(weststar_qjs
    URL "https://codeload.github.com/quickjs-ng/quickjs/tar.gz/${revision}"
    URL_HASH SHA256=16bc37c18ded7d78429afe3968748da5754d972d886a3c24e2b7c33e65b2c727
    SOURCE_SUBDIR src)
FetchContent_MakeAvailable(weststar_qjs)
file(STRINGS "${wrap}" patches REGEX "^diff_files = ")
string(REPLACE "diff_files = " "" patches "${patches}")
string(REPLACE ", " ";" patches "${patches}")
list(TRANSFORM patches PREPEND "${packages}/packagefiles/")
list(APPEND patches "${CMAKE_CURRENT_LIST_DIR}/quickjs-classic.patch")
# Retro68 GCC 16.1.0 aligns dynamic alloca() buffers to r1+64/r1+80 while
# locals start 8 bytes earlier (r31+56/r31+72), overlapping QuickJS frames.
list(APPEND patches "${CMAKE_CURRENT_LIST_DIR}/quickjs-stack.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${wrap}" ${patches})
find_program(PATCH_EXECUTABLE patch REQUIRED)
set(q "${CMAKE_CURRENT_BINARY_DIR}/quickjs")
# Keep even a user-provided source tree pristine. Always patch a fresh copy.
set(stage "${CMAKE_CURRENT_BINARY_DIR}/patch-stage/qjs")
file(COPY "${weststar_qjs_SOURCE_DIR}/" DESTINATION "${stage}" PATTERN ".git" EXCLUDE)
foreach(patch IN LISTS patches)
    execute_process(COMMAND "${PATCH_EXECUTABLE}" -s -p1 --batch --forward -i "${patch}"
        WORKING_DIRECTORY "${stage}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()
classic_copy_tree("${stage}" "${q}")
add_library(weststar_js STATIC ${q}/quickjs.c ${q}/dtoa.c ${q}/libregexp.c ${q}/libunicode.c)
target_include_directories(weststar_js PUBLIC "${q}")
target_compile_options(weststar_js PRIVATE -funsigned-char)
target_compile_definitions(weststar_js PRIVATE WESTSTAR_CLASSIC QUICKJS_NG_BUILD
    __STDC_NO_ATOMICS__=1 NDEBUG)
target_link_libraries(weststar_js PUBLIC weststar_sdl m)
