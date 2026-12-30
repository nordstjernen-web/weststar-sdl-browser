# SPDX-License-Identifier: GPL-3.0-or-later
include_guard(GLOBAL)
include(FetchContent)
set(curl_wrap "${CMAKE_CURRENT_LIST_DIR}/../../../subprojects/curl.wrap")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${curl_wrap}")
file(STRINGS "${curl_wrap}" curl_urls REGEX "^source_([a-z]+_)?url = ")
list(TRANSFORM curl_urls REPLACE "^.*url = " "")
file(STRINGS "${curl_wrap}" curl_hash REGEX "^source_hash = ")
string(REPLACE "source_hash = " "" curl_hash "${curl_hash}")
FetchContent_Declare(weststar_curl URL ${curl_urls} URL_HASH "SHA256=${curl_hash}"
    SOURCE_SUBDIR include)
FetchContent_MakeAvailable(weststar_curl)
set(curl_src "${weststar_curl_SOURCE_DIR}")
file(GLOB curl_sources "${curl_src}/lib/*.c" "${curl_src}/lib/*/*.c")
list(REMOVE_ITEM curl_sources "${curl_src}/lib/socketpair.c")
list(APPEND curl_sources "${CMAKE_CURRENT_LIST_DIR}/wakeup.c")
add_library(weststar_curl STATIC ${curl_sources}
    "${CMAKE_CURRENT_LIST_DIR}/sockets.c" "${WESTSTAR_MACSDK}/ot.c")
# Build the curl sources using the GCC ABI. Keep curl_off_t at 64 bits
# for clients including curl/system.h with the macintosh macro defined.
set_source_files_properties(${curl_sources} PROPERTIES COMPILE_OPTIONS "-Umacintosh")
target_include_directories(weststar_curl
    PUBLIC "${curl_src}/include" "${CMAKE_CURRENT_LIST_DIR}/include"
    PRIVATE "${curl_src}/lib" "${CMAKE_CURRENT_LIST_DIR}" "${WESTSTAR_MACSDK}/include")
target_compile_definitions(weststar_curl PUBLIC CURL_STATICLIB TYPE_LONGLONG=1
    PRIVATE HAVE_CONFIG_H BUILDING_LIBCURL)
target_compile_options(weststar_curl PRIVATE -ffunction-sections -fdata-sections)
target_link_libraries(weststar_curl PUBLIC mbedtls OpenTransportLib OpenTptInternetLib ThreadsLib)

option(WESTSTAR_CURL_TEST "Build the Mac OS 9 curl probe" OFF)
if(WESTSTAR_CURL_TEST)
    if(NOT WESTSTAR_HTTP_TEST_URL MATCHES "^http://" OR NOT WESTSTAR_HTTPS_TEST_URL MATCHES "^https://")
        message(FATAL_ERROR "Set WESTSTAR_HTTP_TEST_URL and WESTSTAR_HTTPS_TEST_URL to HTTP and HTTPS test pages")
    endif()
    add_application(CurlProbe "${CMAKE_CURRENT_LIST_DIR}/probe.c"
        "${CMAKE_CURRENT_LIST_DIR}/../Weststar.r" CREATOR WStr)
    target_compile_definitions(CurlProbe PRIVATE
        WS_HTTP_URL="${WESTSTAR_HTTP_TEST_URL}" WS_HTTPS_URL="${WESTSTAR_HTTPS_TEST_URL}")
    target_link_libraries(CurlProbe weststar_curl)
endif()
