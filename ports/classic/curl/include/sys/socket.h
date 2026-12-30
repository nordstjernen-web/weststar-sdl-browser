/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <sys/types.h>
#include <stdint.h>
#include <sys/select.h>

typedef unsigned int socklen_t;
struct sockaddr { uint16_t sa_family; char sa_data[14]; };
struct in_addr { uint32_t s_addr; };
struct sockaddr_in {
    uint16_t sin_family, sin_port;
    struct in_addr sin_addr;
    char sin_zero[8];
};
#define AF_UNSPEC 0
#define AF_INET 2
#define PF_INET AF_INET
#define SOCK_STREAM 1
#define SOCK_DGRAM 2
#define IPPROTO_IP 0
#define IPPROTO_TCP 6
#define IPPROTO_UDP 17
#define SOL_SOCKET 0xffff
#define SO_KEEPALIVE 8
#define SO_ERROR 0x1007
#define SO_NONBLOCK 0x1010
#define INADDR_ANY 0
#define INADDR_NONE 0xffffffff
#define htons(x) ((uint16_t)(x))
#define ntohs(x) ((uint16_t)(x))
#define htonl(x) ((uint32_t)(x))
#define ntohl(x) ((uint32_t)(x))

int socket(int, int, int);
int connect(int, const struct sockaddr *, socklen_t);
int getsockopt(int, int, int, void *, socklen_t *);
int setsockopt(int, int, int, const void *, socklen_t);
ssize_t recv(int, void *, size_t, int);
ssize_t send(int, const void *, size_t, int);
int closesocket(int);
int accept(int, struct sockaddr *, socklen_t *);
