# SPDX-License-Identifier: GPL-3.0-or-later
include(text.cmake)
set(src "${CMAKE_CURRENT_LIST_DIR}/../../src")
set(packages "${src}/../subprojects")
set(WESTSTAR_MACSDK "${RETRO68_ROOT}/../../macsdk" CACHE PATH "Retro68-adapted SDK")
file(GLOB_RECURSE url_sources "${lexbor}/url/*.c" "${lexbor}/unicode/*.c"
     "${lexbor}/punycode/*.c" "${lexbor}/encoding/*.c")
target_sources(weststar_html PRIVATE ${url_sources})
target_sources(weststar_z PRIVATE ${z}/inflate.c ${z}/inftrees.c ${z}/inffast.c ${z}/uncompr.c)

text_dependency(weststar_sqlite sqlite3 unused)
text_dependency(weststar_wuffs wuffs unused)
FetchContent_MakeAvailable(weststar_sqlite weststar_wuffs)
add_library(weststar_db STATIC "${weststar_sqlite_SOURCE_DIR}/sqlite3.c")
target_include_directories(weststar_db PUBLIC "${weststar_sqlite_SOURCE_DIR}")
target_compile_definitions(weststar_db PRIVATE SQLITE_OS_OTHER=1 SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_THREADSAFE=1 SQLITE_TEMP_STORE=3 SQLITE_SECURE_DELETE SQLITE_ENABLE_FTS5)
set(wuffs "${CMAKE_CURRENT_BINARY_DIR}/wuffs")
set(wuffs_file "release/c/wuffs-v0.4.c")
set(wuffs_patch "${packages}/packagefiles/wuffs-jpeg-16bit-dqt.patch")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${wuffs_patch}")
set(stage "${CMAKE_CURRENT_BINARY_DIR}/patch-stage/wuffs")
file(MAKE_DIRECTORY "${stage}/release/c" "${wuffs}/release/c")
file(COPY_FILE "${weststar_wuffs_SOURCE_DIR}/${wuffs_file}" "${stage}/${wuffs_file}")
execute_process(COMMAND "${PATCH_EXECUTABLE}" -s -p1 --batch --forward -i "${wuffs_patch}"
    WORKING_DIRECTORY "${stage}" COMMAND_ERROR_IS_FATAL ANY)
file(COPY_FILE "${stage}/${wuffs_file}" "${wuffs}/${wuffs_file}" ONLY_IF_DIFFERENT)
add_library(weststar_images STATIC "${wuffs}/${wuffs_file}")
file(STRINGS "${packages}/packagefiles/wuffs/meson.build" wuffs_defs REGEX "-DWUFFS_")
list(TRANSFORM wuffs_defs REPLACE ".*-D([A-Z0-9_]+).*" "\\1")
target_compile_definitions(weststar_images PRIVATE ${wuffs_defs})
target_include_directories(weststar_images PUBLIC "${wuffs}/release/c")

set(embedded "${CMAKE_CURRENT_BINARY_DIR}/embedded")
file(MAKE_DIRECTORY "${embedded}" "${embedded}-stage")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_LIST_DIR}/compile-browser.py"
    --embed "${embedded}-stage" COMMAND_ERROR_IS_FATAL ANY)
classic_copy_tree("${embedded}-stage" "${embedded}")
file(GLOB units "${src}/*.c" "${src}/core/*.c" "${src}/plat/*.c" "${src}/sdl/*.c")
list(FILTER units EXCLUDE REGEX "/(image_avif|ns_crypto_openssl)\\.c$")
get_target_property(html_units weststar_html SOURCES)
list(REMOVE_ITEM units ${html_units})
list(APPEND units "${packages}/plmpeg/pl_mpeg_impl.c" "${src}/audio/aac.c" "${src}/audio/stub.c")
add_library(weststar_engine STATIC ${units})
target_include_directories(weststar_engine PRIVATE "${embedded}" "${src}/sdl"
    "${packages}/plmpeg" "${packages}/nuklear" "${LEXBOR_SOURCE_DIR}/source")
target_compile_definitions(weststar_engine PRIVATE NS_SDL2 NS_CLASSIC_MAC NS_NO_SIGQUIT
    NS_BUILD_DATE="classic" NS_VERSION="1.0.4-dev" NS_LEXBOR_VERSION="3")
target_compile_options(weststar_engine PRIVATE -include math.h)
foreach(lib weststar_db weststar_images weststar_engine)
    target_compile_options(${lib} PRIVATE -Os -ffunction-sections -fdata-sections)
endforeach()
include(tls/tls.cmake)
include(curl/curl.cmake)
target_compile_definitions(weststar_js PRIVATE WESTSTAR_BROWSER)
target_link_libraries(weststar_js PUBLIC mbedcrypto)
target_link_libraries(weststar_engine PUBLIC weststar_html weststar_text weststar_js
    weststar_images weststar_db weststar_curl mbedtls)
add_application(Weststar browser.c Browser.r CREATOR WStr)
target_link_libraries(Weststar "-Wl,--start-group" weststar_engine weststar_html
    weststar_text weststar_gfx weststar_js weststar_sdl weststar_db weststar_images
    weststar_curl mbedtls "-Wl,--end-group")

set(files "${CMAKE_CURRENT_LIST_DIR}/files")
target_include_directories(weststar_engine PRIVATE "${files}")
target_sources(Weststar PRIVATE files/hfs.c files/sqlite.c)
foreach(unit "${src}/sdl/crashmark.c" "${src}/core/ns-file.c" "${src}/plat/ns_sdl2.c" "${src}/plat/ns_fs.c"
             "${sdl_dir}/src/file/SDL_rwops.c")
    set_property(SOURCE "${unit}" APPEND PROPERTY COMPILE_OPTIONS "-include;${files}/redirect.h")
endforeach()
# libcurl persists these stores in the same profile the engine reads.
foreach(store altsvc cookie hsts curl_fopen)
    set_property(SOURCE "${curl_src}/lib/${store}.c" APPEND PROPERTY
        COMPILE_OPTIONS "-include;${files}/redirect.h")
endforeach()
