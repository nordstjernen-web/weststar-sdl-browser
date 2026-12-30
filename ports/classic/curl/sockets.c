/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Outbound IPv4 TCP for libcurl. Cooperative workers, no preemptive calls. */
#include <sys/socket.h>
#include <netdb.h>
#include <errno.h>
#include <string.h>
#include <MacMemory.h>
#include <OpenTransportProviders.h>
#include <Threads.h>
#include <Timer.h>
#include "wakeup.h"
#include "ws_curl.h"

typedef struct {
    EndpointRef ep;
    TCall call;
    InetAddress destination;
    volatile int connected, disconnected, blocked;
    int pending, error, eof;
} Socket;

typedef struct {
    InetSvcRef dns;
    InetHostInfo info;
    InetDomainName query;
    volatile int done;
    int abandoned;
} Lookup;

/* The notifier and the provider keep references to this memory. Even
 * an expired lookup must retain its result buffer until completion. */
static struct {
    Socket sockets[FD_SETSIZE - WS_WAKE_COUNT];
    Lookup lookups[WS_WAKE_COUNT];
} transport;
static int initialized;

static int fail(int error)
{
    errno = error;
    return -1;
}

static int start(void)
{
    if (initialized) return 0;
    if (InitOpenTransport()) return fail(ENETDOWN);
    if (HoldMemory(&transport, sizeof transport)) {
        CloseOpenTransport();
        return fail(ENOMEM);
    }
    initialized = 1;
    return 0;
}

void ws_curl_shutdown(void)
{
    if (!initialized) return;
    for (int fd = WS_WAKE_COUNT; fd < FD_SETSIZE; ++fd)
        if (transport.sockets[fd - WS_WAKE_COUNT].ep) closesocket(fd);
    for (int i = 0; i < WS_WAKE_COUNT; ++i)
        if (transport.lookups[i].dns) OTCloseProvider(transport.lookups[i].dns);
    CloseOpenTransport();
    memset(&transport, 0, sizeof transport);
    UnholdMemory(&transport, sizeof transport);
    initialized = 0;
}

static uint64_t micros(void);

static pascal void resolved(void *context, OTEventCode code, OTResult result, void *cookie)
{
    Lookup *lookup = context;
    (void)cookie;
    if (code == T_DNRSTRINGTOADDRCOMPLETE) lookup->done = result ? -1 : 1;
}

struct hostent *gethostbyname(const char *name)
{
    static InetHostInfo result;
    static char *addresses[11], *aliases[1];
    static struct hostent host = { result.name, aliases, AF_INET, 4, addresses };
    Lookup *request = NULL;
    if (!name || strlen(name) >= sizeof request->query || start()) return NULL;
    for (int i = 0; i < WS_WAKE_COUNT; ++i) {
        Lookup *slot = &transport.lookups[i];
        if (slot->abandoned && slot->done && !OTCloseProvider(slot->dns))
            memset(slot, 0, sizeof *slot);
        if (!slot->dns && !request) request = slot;
    }
    if (!request) return NULL;
    OSStatus status;
    request->dns = OTOpenInternetServices(kDefaultInternetServicesPath, 0, &status);
    if (!request->dns) return NULL;
    strcpy(request->query, name);
    if (!OTInstallNotifier(request->dns, resolved, request) &&
        !OTSetAsynchronous(request->dns) &&
        !OTInetStringToAddress(request->dns, request->query, &request->info)) {
        uint64_t end = micros() + 12000000;
        while (!request->done && micros() < end) YieldToAnyThread();
        if (!request->done) {
            request->abandoned = 1;
            return NULL;
        }
    }
    if (OTCloseProvider(request->dns)) return NULL;
    int ok = request->done == 1 && request->info.addrs[0];
    if (ok) result = request->info;
    memset(request, 0, sizeof *request);
    if (!ok) return NULL;
    result.name[sizeof result.name - 1] = 0;
    int i = 0;
    for (; i < 10 && result.addrs[i]; ++i)
        addresses[i] = (char *)&result.addrs[i];
    addresses[i] = NULL;
    return &host;
}

static pascal void notify(void *context, OTEventCode code, OTResult result, void *cookie)
{
    Socket *s = context;
    (void)cookie;
    switch (code) {
    case T_CONNECT: s->connected = result ? -1 : 1; break;
    case T_DISCONNECT:
    case T_ERROR: s->disconnected = 1; break;
    case T_GODATA: s->blocked = 0; break;
    }
}

static Socket *lookup(int fd)
{
    if (fd < WS_WAKE_COUNT || fd >= FD_SETSIZE) return NULL;
    Socket *s = &transport.sockets[fd - WS_WAKE_COUNT];
    return s->ep ? s : NULL;
}

int closesocket(int fd)
{
    Socket *s = lookup(fd);
    if (!s) return fail(EBADF);
    OTRemoveNotifier(s->ep);
    OSStatus status = OTCloseProvider(s->ep);
    memset(s, 0, sizeof *s);
    return status ? fail(EIO) : 0;
}

int socket(int family, int type, int protocol)
{
    if (family != AF_INET || type != SOCK_STREAM || (protocol && protocol != IPPROTO_TCP))
        return fail(EPROTONOSUPPORT);
    if (start()) return -1;
    int fd = WS_WAKE_COUNT;
    while (fd < FD_SETSIZE && lookup(fd)) ++fd;
    if (fd == FD_SETSIZE) return fail(EMFILE);
    Socket *s = &transport.sockets[fd - WS_WAKE_COUNT];
    OTConfigurationRef config = OTCreateConfiguration("tcp");
    if (!config) return fail(ENOMEM);
    OSStatus status;
    s->ep = OTOpenEndpoint(config, 0, NULL, &status);
    if (!s->ep) return fail(ENETDOWN);
    if (OTBind(s->ep, NULL, NULL) || OTSetNonBlocking(s->ep) ||
        OTInstallNotifier(s->ep, notify, s) || OTSetAsynchronous(s->ep)) {
        closesocket(fd);
        return fail(EIO);
    }
    return fd;
}

int connect(int fd, const struct sockaddr *address, socklen_t len)
{
    Socket *s = lookup(fd);
    if (!s) return fail(EBADF);
    struct sockaddr_in peer;
    if (!address || len < sizeof peer || address->sa_family != AF_INET)
        return fail(EINVAL);
    if (s->pending || s->connected) return fail(EALREADY);
    memcpy(&peer, address, sizeof peer);
    OTInitInetAddress(&s->destination, peer.sin_port, peer.sin_addr.s_addr);
    s->call.addr.buf = (UInt8 *)&s->destination;
    s->call.addr.maxlen = s->call.addr.len = sizeof s->destination;
    OSStatus status = OTConnect(s->ep, &s->call, NULL);
    if (status && status != kOTNoDataErr) return fail(ECONNREFUSED);
    s->pending = 1;
    return fail(EINPROGRESS);
}

static void update(Socket *s)
{
    if (s->error) return;
    if (s->disconnected || s->connected < 0)
        s->error = s->pending ? ECONNREFUSED : ECONNRESET;
    else if (s->pending && s->connected) {
        if (OTRcvConnect(s->ep, NULL)) s->error = ECONNREFUSED;
        s->pending = 0;
    }
}

int getsockopt(int fd, int level, int key, void *value, socklen_t *len)
{
    Socket *s = lookup(fd);
    if (!s) return fail(EBADF);
    if (level != SOL_SOCKET || key != SO_ERROR) return fail(ENOPROTOOPT);
    if (*len < sizeof(int)) return fail(EINVAL);
    update(s);
    *(int *)value = s->error ? s->error : s->pending ? EINPROGRESS : 0;
    *len = sizeof(int);
    return 0;
}

int setsockopt(int fd, int level, int key, const void *value, socklen_t len)
{
    if (!lookup(fd)) return fail(EBADF);
    if (level == SOL_SOCKET && key == SO_NONBLOCK && len == sizeof(long) &&
        *(const long *)value) return 0;
    return fail(ENOPROTOOPT);
}

int accept(int fd, struct sockaddr *address, socklen_t *len)
{
    (void)fd; (void)address; (void)len;
    return fail(EOPNOTSUPP);
}

ssize_t send(int fd, const void *data, size_t size, int flags)
{
    Socket *s = lookup(fd);
    if (!s) return fail(EBADF);
    if (flags) return fail(EOPNOTSUPP);
    if (!size) return 0;
    update(s);
    if (s->error) return fail(s->error);
    s->blocked = 1;
    OTResult count = OTSnd(s->ep, (void *)data, size, 0);
    if (count == kOTFlowErr || !count) return fail(EAGAIN);
    s->blocked = 0;
    return count < 0 ? fail(EPIPE) : count;
}

ssize_t recv(int fd, void *data, size_t size, int flags)
{
    Socket *s = lookup(fd);
    if (!s) return fail(EBADF);
    if (flags) return fail(EOPNOTSUPP);
    if (!size || s->eof) return 0;
    OTFlags options = 0;
    OTResult count = OTRcv(s->ep, data, size, &options);
    if (count > 0) return count;
    if (count == kOTLookErr && OTLook(s->ep) == T_ORDREL &&
        !OTRcvOrderlyDisconnect(s->ep)) {
        s->eof = 1;
        return 0;
    }
    if (!s->disconnected && (count == kOTNoDataErr || !count)) return fail(EAGAIN);
    return fail(ECONNRESET);
}

static uint64_t micros(void)
{
    UnsignedWide now;
    Microseconds(&now);
    return ((uint64_t)now.hi << 32) | now.lo;
}

int select(int n, fd_set *readers, fd_set *writers, fd_set *except, struct timeval *tv)
{
    if (n < 0 || n > FD_SETSIZE) return fail(EINVAL);
    if (tv && (tv->tv_sec < 0 || tv->tv_usec < 0 || tv->tv_usec >= 1000000))
        return fail(EINVAL);
    uint64_t end = tv ? micros() + (uint64_t)tv->tv_sec * 1000000 + tv->tv_usec : 0;
    for (;;) {
        fd_set r, w, e;
        FD_ZERO(&r);
        FD_ZERO(&w);
        FD_ZERO(&e);
        int count = 0;
        for (int fd = 0; fd < n; ++fd) {
            int rd = readers && FD_ISSET(fd, readers);
            int wr = writers && FD_ISSET(fd, writers);
            if (!rd && !wr && !(except && FD_ISSET(fd, except))) continue;
            if (fd < WS_WAKE_COUNT) {
                int ready = ws_wakeup_ready(fd);
                if (ready < 0) return fail(EBADF);
                if (rd && ready) { FD_SET(fd, &r); ++count; }
                continue;
            }
            Socket *s = lookup(fd);
            if (!s) return fail(EBADF);
            update(s);
            if (rd && (s->error || s->eof || OTLook(s->ep) != 0)) {
                FD_SET(fd, &r);
                ++count;
            }
            if (wr && (s->error || (s->connected && !s->pending && !s->blocked))) {
                FD_SET(fd, &w);
                ++count;
            }
        }
        if (count || (tv && micros() >= end)) {
            if (readers) *readers = r;
            if (writers) *writers = w;
            if (except) *except = e;
            return count;
        }
        YieldToAnyThread();
    }
}
