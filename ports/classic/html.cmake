# SPDX-License-Identifier: GPL-3.0-or-later
set(html_src "${CMAKE_CURRENT_LIST_DIR}/../../src")
set(LEXBOR_SOURCE_DIR "" CACHE PATH "Path to Lexbor from subprojects/lexbor.wrap")
if(NOT LEXBOR_SOURCE_DIR)
    include(FetchContent)
    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/../../subprojects/lexbor.wrap"
        lexbor_revision REGEX "^revision = ")
    string(REPLACE "revision = " "" lexbor_revision "${lexbor_revision}")
    FetchContent_Declare(weststar_lexbor
        URL "https://codeload.github.com/lexbor/lexbor/tar.gz/${lexbor_revision}"
        URL_HASH SHA256=8a941236000c2733550dff676abb624bca97dea2d3ce24502d46f8486c1e6638
        SOURCE_SUBDIR source)
    FetchContent_MakeAvailable(weststar_lexbor)
    set(LEXBOR_SOURCE_DIR "${weststar_lexbor_SOURCE_DIR}")
endif()

set(lexbor "${LEXBOR_SOURCE_DIR}/source/lexbor")
file(GLOB_RECURSE lexbor_sources
    "${lexbor}/core/*.c" "${lexbor}/dom/*.c" "${lexbor}/html/*.c"
    "${lexbor}/ns/*.c" "${lexbor}/tag/*.c")
add_library(weststar_html STATIC
    ${lexbor_sources}
    "${lexbor}/ports/posix/lexbor/core/memory.c"
    "${CMAKE_CURRENT_LIST_DIR}/html_probe.c"
    "${html_src}/dom.c"
    "${html_src}/html_lexbor.c"
    "${html_src}/css.c"
    "${html_src}/core/ns-array.c"
    "${html_src}/core/ns-error.c"
    "${html_src}/core/ns-hash.c"
    "${html_src}/core/ns-list.c"
    "${html_src}/core/ns-log.c"
    "${html_src}/core/ns-mem.c"
    "${html_src}/core/ns-strfuncs.c"
    "${html_src}/core/ns-string.c"
    "${html_src}/core/ns-unicode.c")
target_include_directories(weststar_html PUBLIC "${html_src}/core" "${html_src}"
    PRIVATE "${LEXBOR_SOURCE_DIR}/source")
target_compile_definitions(weststar_html PRIVATE LEXBOR_STATIC)
target_compile_options(weststar_html PRIVATE -Os -ffunction-sections -fdata-sections)
target_link_options(weststar_html INTERFACE -Wl,--gc-sections)

# ns_node_free calls ns_css_forget_node. Compile the CSS engine with
# the SDL headers installed by sdl.cmake.
set_source_files_properties("${html_src}/css.c" PROPERTIES
    COMPILE_DEFINITIONS NS_SDL2
    INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/include/SDL2")

# Give the cooperative thread holding an nscore lock a chance to run.
if(CMAKE_SYSTEM_NAME STREQUAL "RetroPPC")
    set_source_files_properties(
        "${html_src}/core/ns-error.c"
        "${html_src}/core/ns-file.c"
        "${html_src}/core/ns-path.c"
        "${html_src}/core/ns-log.c"
        "${html_src}/core/ns-strfuncs.c"
        PROPERTIES COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/yield.h")
endif()
