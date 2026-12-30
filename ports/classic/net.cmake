# SPDX-License-Identifier: GPL-3.0-or-later
set(WESTSTAR_MACSDK "${RETRO68_ROOT}/../../macsdk" CACHE PATH
    "Classic Mac SDK with Open Transport headers in include/ and PowerPC glue in ot.c")
add_library(weststar_net STATIC
    "${CMAKE_CURRENT_LIST_DIR}/net/transport.c"
    "${CMAKE_CURRENT_LIST_DIR}/net/http.c"
    "${WESTSTAR_MACSDK}/ot.c")
target_include_directories(weststar_net PUBLIC "${CMAKE_CURRENT_LIST_DIR}/net"
    PRIVATE "${WESTSTAR_MACSDK}/include")
target_link_libraries(weststar_net PUBLIC OpenTransportLib OpenTptInternetLib ThreadsLib)
