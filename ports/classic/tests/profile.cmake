# SPDX-License-Identifier: GPL-3.0-or-later
include(FetchContent)
set(classic_dir "${CMAKE_CURRENT_LIST_DIR}/..")
set(packages "${classic_dir}/../../subprojects")
set(WESTSTAR_MACSDK "${RETRO68_ROOT}/../../macsdk" CACHE PATH "Retro68-adapted SDK")

file(STRINGS "${packages}/sqlite3.wrap" sqlite_url REGEX "^source_url = ")
string(REPLACE "source_url = " "" sqlite_url "${sqlite_url}")
file(STRINGS "${packages}/sqlite3.wrap" sqlite_hash REGEX "^source_hash = ")
string(REPLACE "source_hash = " "" sqlite_hash "${sqlite_hash}")
FetchContent_Declare(weststar_sqlite URL "${sqlite_url}" URL_HASH "SHA256=${sqlite_hash}"
    SOURCE_SUBDIR contrib)
FetchContent_MakeAvailable(weststar_sqlite)

add_library(weststar_db STATIC "${weststar_sqlite_SOURCE_DIR}/sqlite3.c")
target_include_directories(weststar_db PUBLIC "${weststar_sqlite_SOURCE_DIR}")
target_compile_definitions(weststar_db PRIVATE SQLITE_OS_OTHER=1 SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_THREADSAFE=1 SQLITE_TEMP_STORE=3 SQLITE_SECURE_DELETE SQLITE_ENABLE_FTS5)

include("${classic_dir}/tls/tls.cmake")
add_application(ProfileProbe
    "${CMAKE_CURRENT_LIST_DIR}/profile_main.c"
    "${CMAKE_CURRENT_LIST_DIR}/profile.c"
    "${classic_dir}/files/hfs.c"
    "${classic_dir}/files/sqlite.c"
    "${classic_dir}/sdl/compiler_tls.c"
    "${classic_dir}/Weststar.r"
    CREATOR WStr)
target_include_directories(ProfileProbe PRIVATE "${classic_dir}" "${classic_dir}/files")
target_compile_options(ProfileProbe PRIVATE -ffunction-sections -fdata-sections)
target_link_libraries(ProfileProbe "-Wl,--start-group" weststar_db weststar_sdl mbedcrypto "-Wl,--end-group")
