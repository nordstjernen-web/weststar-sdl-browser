# SPDX-License-Identifier: GPL-3.0-or-later
include(text.cmake)
include(net.cmake)
set(src "${CMAKE_CURRENT_LIST_DIR}/../../src")
file(GLOB_RECURSE url_sources "${lexbor}/url/*.c" "${lexbor}/unicode/*.c"
     "${lexbor}/punycode/*.c" "${lexbor}/encoding/*.c")
target_sources(weststar_html PRIVATE ${url_sources})
set(engine_sources render layout paint anim css_calc css_media css_prop_syntax css_syntax
    regex svg mathml media_types selection layers forms damage smil netutil quickjs_compat
    html datetime texture spellcheck trace videolayer
    core/ns-base64 core/ns-markup core/ns-uri core/ns-path core/ns-keyfile
    plat/ns_loop plat/ns_plat plat/ns_env plat/ns_fs plat/ns_sys plat/ns_sdl2)
list(TRANSFORM engine_sources PREPEND "${src}/")
list(TRANSFORM engine_sources APPEND ".c")
add_library(weststar_reader STATIC ${engine_sources} limited.c)
target_compile_options(weststar_reader PRIVATE -Os -ffunction-sections -fdata-sections)
target_compile_definitions(weststar_reader PRIVATE NS_SDL2 NS_NO_DIRENT)
target_include_directories(weststar_reader PRIVATE "${LEXBOR_SOURCE_DIR}/source")
target_link_libraries(weststar_reader PUBLIC weststar_html weststar_text weststar_js)
add_application(Weststar reader.c page.c Weststar.r CREATOR WStr)
target_link_libraries(Weststar "-Wl,--start-group" weststar_reader weststar_html
    weststar_text weststar_gfx weststar_net weststar_js weststar_sdl "-Wl,--end-group")
