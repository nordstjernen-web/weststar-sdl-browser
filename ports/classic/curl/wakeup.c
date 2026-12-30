/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "socketpair.h"
#include "wakeup.h"

/* One coalescing flag per multi handle. The Thread Manager switches
 * network workers only at explicit yields. */
static unsigned char wake[WS_WAKE_COUNT];

int Curl_wakeup_init(curl_socket_t socks[2], bool nonblocking)
{
    (void)nonblocking;
    for (int i = 0; i < WS_WAKE_COUNT; ++i) {
        if (!wake[i]) {
            wake[i] = 1;
            socks[0] = socks[1] = i;
            return 0;
        }
    }
    socks[0] = socks[1] = CURL_SOCKET_BAD;
    return -1;
}

void Curl_wakeup_destroy(curl_socket_t socks[2])
{
    if (socks[0] != CURL_SOCKET_BAD) wake[socks[0]] = 0;
    socks[0] = socks[1] = CURL_SOCKET_BAD;
}

int Curl_wakeup_signal(curl_socket_t socks[2])
{
    if (socks[1] == CURL_SOCKET_BAD) return EBADF;
    wake[socks[1]] = 2;
    return 0;
}

CURLcode Curl_wakeup_consume(curl_socket_t socks[2], bool all)
{
    (void)all;
    if (socks[0] == CURL_SOCKET_BAD) return CURLE_READ_ERROR;
    wake[socks[0]] = 1;
    return CURLE_OK;
}

int ws_wakeup_ready(int fd)
{
    return wake[fd] - 1;
}
