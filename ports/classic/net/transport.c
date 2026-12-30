/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "weststar_net.h"
#include "http.h"

#include <Events.h>
#include <MacMemory.h>
#include <OpenTransportProviders.h>
#include <Threads.h>

#include <limits.h>
#include <string.h>

enum { timeout_ticks = 15 * 60 };

/* Hold the notifier's context until shutdown, including after a timeout
 * while opening. Only the worker manipulates providers. */
static struct {
    EndpointRef volatile endpoint;
    volatile int opened, bound, connected, disconnected;
    DNSAddress address;
    TCall call;
} tcp;
static int initialized, opening, busy;
static UInt32 started;

static pascal void notify(void *context, OTEventCode code, OTResult result, void *cookie)
{
    (void)context;
    switch (code) {
    case T_OPENCOMPLETE:
        if (!result) tcp.endpoint = cookie;
        tcp.opened = result ? -1 : 1;
        break;
    case T_BINDCOMPLETE: tcp.bound = result ? -1 : 1; break;
    case T_CONNECT: tcp.connected = result ? -1 : 1; break;
    case T_DISCONNECT: tcp.disconnected = 1; break;
    }
}

static int timed_out(void)
{
    return (UInt32)(TickCount() - started) >= timeout_ticks;
}

static int waiting(void)
{
    return !tcp.disconnected && !timed_out();
}

static int completed(volatile int *event)
{
    while (!*event && waiting()) YieldToAnyThread();
    return *event == 1;
}

static int close_endpoint(void)
{
    if (opening && !tcp.opened) return -1;
    opening = 0;
    if (tcp.endpoint && OTCloseProvider(tcp.endpoint)) return -1;
    memset(&tcp, 0, sizeof tcp);
    return 0;
}

int ws_net_init(void)
{
    if (initialized) return 0;
    if (InitOpenTransport()) return WS_NET_INIT;
    if (HoldMemory(&tcp, sizeof tcp)) {
        CloseOpenTransport();
        return WS_NET_INIT;
    }
    initialized = 1;
    return 0;
}

void ws_net_quit(void)
{
    if (!initialized) return;
    close_endpoint();
    CloseOpenTransport();
    UnholdMemory(&tcp, sizeof tcp);
    initialized = 0;
    opening = 0;
    memset(&tcp, 0, sizeof tcp);
}

static int connect_to(char *destination)
{
    OTConfigurationRef config = OTCreateConfiguration("tcp");
    if (!config || OTAsyncOpenEndpoint(config, 0, NULL, notify, NULL)) return WS_NET_OPEN;
    opening = 1;
    if (!completed(&tcp.opened) || !tcp.endpoint) return WS_NET_OPEN;
    opening = 0;
    EndpointRef ep = tcp.endpoint;
    if (OTSetNonBlocking(ep) || OTBind(ep, NULL, NULL) || !completed(&tcp.bound))
        return WS_NET_BIND;

    tcp.call.addr.buf = (UInt8 *)&tcp.address;
    tcp.call.addr.maxlen = sizeof tcp.address;
    tcp.call.addr.len = OTInitDNSAddress(&tcp.address, destination);
    OSStatus status = OTConnect(ep, &tcp.call, NULL);
    if (status && status != kOTNoDataErr) return WS_NET_CONNECT;
    if (!completed(&tcp.connected)) return WS_NET_CONNECT;
    return OTRcvConnect(ep, NULL) ? WS_NET_CONNECT : 0;
}

static int send_request(char *message, int count)
{
    while (count > 0 && waiting()) {
        OTResult n = OTSnd(tcp.endpoint, message, count, 0);
        if (n == kOTFlowErr || n == 0) {
            YieldToAnyThread();
        } else if (n < 0) {
            return -1;
        } else {
            message += n;
            count -= n;
        }
    }
    return count ? -1 : 0;
}

static int receive(char *buffer, size_t capacity)
{
    while (waiting()) {
        OTFlags flags = 0;
        OTResult n = OTRcv(tcp.endpoint, buffer, capacity, &flags);
        if (n > 0) return n;
        if (n == kOTLookErr && OTLook(tcp.endpoint) == T_ORDREL)
            return OTRcvOrderlyDisconnect(tcp.endpoint) ? -1 : 0;
        if (n != kOTNoDataErr && n != 0) return -1;
        YieldToAnyThread();
    }
    return -1;
}

static int read_response(char *html, size_t capacity)
{
    static char header[8193];
    size_t used = 0;
    char *body = NULL;
    while (!body && used < sizeof header - 1) {
        int n = receive(header + used, sizeof header - 1 - used);
        if (n <= 0) return WS_NET_READ;
        if (memchr(header + used, 0, n)) return WS_NET_RESPONSE;
        header[used + n] = 0;
        body = strstr(header + (used > 3 ? used - 3 : 0), "\r\n\r\n");
        used += n;
    }
    if (!body) return WS_NET_LIMIT;
    body += 4;
    int length;
    if (parse_header(header, &length)) return WS_NET_RESPONSE;
    if (length >= 0 && (size_t)length >= capacity) return WS_NET_LIMIT;

    size_t bytes = used - (body - header);
    if (bytes >= capacity) return WS_NET_LIMIT;
    if (length >= 0 && bytes > (size_t)length) return WS_NET_RESPONSE;
    memcpy(html, body, bytes);
    while (length < 0 || bytes < (size_t)length) {
        /* For an unknown length, use the terminator slot to detect overflow. */
        size_t remaining = (length < 0 ? capacity : (size_t)length) - bytes;
        int n = receive(html + bytes, remaining > 16384 ? 16384 : remaining);
        if (!n && length < 0) break;
        if (n <= 0) return WS_NET_READ;
        if (memchr(html + bytes, 0, n)) return WS_NET_RESPONSE;
        bytes += n;
        if (bytes >= capacity) return WS_NET_LIMIT;
    }
    html[bytes] = 0;
    return (int)bytes;
}

int ws_fetch(const char *url, char *html, size_t capacity)
{
    static struct request request;
    if (!html || !capacity) return WS_NET_INVALID;
    html[0] = 0;
    if (!initialized) return WS_NET_INIT;
    if (busy) return WS_NET_BUSY;
    if (capacity > INT_MAX) return WS_NET_LIMIT;
    int count = make_request(url, &request);
    if (count < 0) return WS_NET_INVALID;
    if (close_endpoint()) return WS_NET_OPEN;

    busy = 1;
    started = TickCount();
    int result = connect_to(request.destination);
    if (!result) {
        if (send_request(request.message, count)) result = WS_NET_SEND;
        else result = read_response(html, capacity);
    }
    if (result < 0 && timed_out()) result = WS_NET_TIMEOUT;
    close_endpoint();
    busy = 0;
    if (result < 0) html[0] = 0;
    return result;
}
