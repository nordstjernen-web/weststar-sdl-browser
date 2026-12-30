/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WESTSTAR_NET_H
#define WESTSTAR_NET_H

#include <stddef.h>

enum ws_net_error {
    WS_NET_INVALID = -1,
    WS_NET_INIT = -2,
    WS_NET_BUSY = -3,
    WS_NET_OPEN = -4,
    WS_NET_BIND = -5,
    WS_NET_CONNECT = -6, /* Includes DNS resolution. */
    WS_NET_SEND = -7,
    WS_NET_READ = -8,
    WS_NET_TIMEOUT = -9,
    WS_NET_RESPONSE = -10,
    WS_NET_LIMIT = -11
};

/* Initialize on the main thread. Quit after joining the worker. */
int ws_net_init(void);
void ws_net_quit(void);

/* One cooperative worker at a time. Returns NUL-terminated HTML's byte
 * length, or a negative error with an empty output buffer. */
int ws_fetch(const char *url, char *html, size_t capacity);

#endif
