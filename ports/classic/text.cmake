# SPDX-License-Identifier: GPL-3.0-or-later
include(FetchContent)
enable_language(CXX)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(text_root "${CMAKE_CURRENT_LIST_DIR}/../..")
set(text_gen "${CMAKE_CURRENT_BINARY_DIR}/text")
file(MAKE_DIRECTORY "${text_gen}")

# Reuse the source URLs and checksums pinned for the Meson build.
function(text_dependency target wrap subdir)
    set(input "${text_root}/subprojects/${wrap}.wrap")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${input}")
    file(STRINGS "${input}" urls REGEX "^source_([a-z]+_)?url = ")
    list(TRANSFORM urls REPLACE "^.*url = " "")
    file(STRINGS "${input}" hash REGEX "^source_hash = ")
    string(REPLACE "source_hash = " "" hash "${hash}")
    FetchContent_Declare(${target} URL ${urls} URL_HASH "SHA256=${hash}"
        SOURCE_SUBDIR "${subdir}")
endfunction()

text_dependency(weststar_freetype2 freetype2 .)
text_dependency(weststar_harfbuzz harfbuzz src)
text_dependency(weststar_fribidi fribidi lib)
text_dependency(weststar_dejavu dejavu-fonts ttf)
foreach(dep ZLIB BZIP2 PNG HARFBUZZ BROTLI HVF)
    set(FT_DISABLE_${dep} ON)
endforeach()
FetchContent_MakeAvailable(weststar_freetype2 weststar_harfbuzz weststar_fribidi weststar_dejavu)

set(hb "${weststar_harfbuzz_SOURCE_DIR}/src")
add_library(weststar_hb STATIC "${CMAKE_CURRENT_LIST_DIR}/text/hb-sdl.cc")
target_compile_features(weststar_hb PRIVATE cxx_std_17)
target_compile_options(weststar_hb PRIVATE -fno-exceptions -fno-rtti)
target_compile_definitions(weststar_hb PRIVATE
    NDEBUG HB_NO_MMAP HB_NO_SETLOCALE HB_NO_GETENV)
target_include_directories(weststar_hb PUBLIC "${hb}")
target_link_libraries(weststar_hb PRIVATE weststar_sdl)

function(configure_fribidi dir)
    set(PACKAGE fribidi)
    set(PACKAGE_NAME "GNU FriBidi")
    set(PACKAGE_BUGREPORT "https://github.com/fribidi/fribidi/issues/new")
    file(STRINGS "${dir}/meson.build" version REGEX "^project\\(")
    string(REGEX MATCH "[0-9]+\\.[0-9]+\\.[0-9]+" FRIBIDI_VERSION "${version}")
    string(REPLACE "." ";" components "${FRIBIDI_VERSION}")
    list(GET components 0 FRIBIDI_MAJOR_VERSION)
    list(GET components 1 FRIBIDI_MINOR_VERSION)
    list(GET components 2 FRIBIDI_MICRO_VERSION)
    file(STRINGS "${dir}/meson.build" interface REGEX "^interface_version = ")
    string(REGEX MATCH "[0-9]+" FRIBIDI_INTERFACE_VERSION "${interface}")
    set(SIZEOF_INT 4)
    configure_file("${dir}/lib/fribidi-config.h.in" "${text_gen}/fribidi-config.h" @ONLY)
endfunction()
configure_fribidi("${weststar_fribidi_SOURCE_DIR}")
file(GLOB fri_sources "${weststar_fribidi_SOURCE_DIR}/lib/fribidi*.c")
add_library(weststar_bidi STATIC ${fri_sources})
target_include_directories(weststar_bidi PUBLIC "${weststar_fribidi_SOURCE_DIR}/lib" "${text_gen}")
target_compile_definitions(weststar_bidi PRIVATE HAVE_MEMMOVE HAVE_MEMSET HAVE_STDLIB_H
    HAVE_STRING_H HAVE_STRINGIZE HAVE_STRDUP STDC_HEADERS)

set(font "${weststar_dejavu_SOURCE_DIR}/ttf/DejaVuSans.ttf")
set(embed "${text_root}/scripts/embed-text.py")
add_custom_command(OUTPUT "${text_gen}/dejavu.h"
    COMMAND Python3::Interpreter "${embed}" "${font}" "${text_gen}/dejavu.h" dejavu
    DEPENDS "${embed}" "${font}" VERBATIM)
set(BUNDLED_FONT_INCLUDES "#include \"dejavu.h\"")
set(BUNDLED_FONT_ROWS "    { \"DejaVuSans.ttf\", (const unsigned char *)dejavu, sizeof dejavu - 1 },")
configure_file("${text_root}/src/fc/nsfc_bundled_fonts.h.in" "${text_gen}/nsfc_bundled_fonts.h" @ONLY)
file(CONFIGURE OUTPUT "${text_gen}/nstext-config.h" CONTENT "/* No libthai. */\n")

file(GLOB text_sources "${text_root}/src/text/nstext-*.c" "${text_root}/src/fc/nsfc-*.c")
# nstext-emoji.c includes the scanner.
list(FILTER text_sources EXCLUDE REGEX "/nstext-emoji-scanner\\.c$")
add_library(weststar_text STATIC ${text_sources} "${text_gen}/dejavu.h")
target_include_directories(weststar_text PUBLIC "${text_root}/src" "${text_root}/src/text"
    "${text_root}/src/fc" PRIVATE "${text_root}/src/core")
target_compile_definitions(weststar_text PUBLIC NS_SDL2 NS_HAVE_FONTCONFIG=1
    NS_FC_INTREE=1 NS_HAVE_FREETYPE=1 PRIVATE NS_BUNDLED_FONTS_ONLY)
target_link_libraries(weststar_text PUBLIC weststar_sdl weststar_gfx freetype weststar_bidi weststar_hb)
foreach(target freetype weststar_hb weststar_bidi weststar_text)
    target_compile_options(${target} PRIVATE -Os -ffunction-sections -fdata-sections)
endforeach()
