/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "http.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int decimal(const char *p, int limit)
{
    int value = 0;
    if (!*p) return -1;
    while (*p) {
        int digit = *p++ - '0';
        if (digit < 0 || digit > 9 || value > (limit - digit) / 10)
            return -1;
        value = value * 10 + digit;
    }
    return value;
}

static int alphanumeric(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9');
}

int make_request(const char *url, struct request *request)
{
    if (!url || strncmp(url, "http://", 7) || strlen(url) > 2048)
        return -1;
    const char *authority = url + 7;
    size_t n = strcspn(authority, "/?#");
    if (!n || n + sizeof(":80") > sizeof request->destination)
        return -1;
    memcpy(request->destination, authority, n);
    request->destination[n] = 0;

    char *port = strchr(request->destination, ':');
    size_t host_len = port ? (size_t)(port - request->destination) : n;
    if (port) {
        if (strlen(port + 1) > 5 || decimal(port + 1, 65535) <= 0)
            return -1;
    } else {
        strcat(request->destination, ":80");
    }

    /* Accept only ASCII DNS labels and dotted IPv4. */
    size_t label = 0;
    for (size_t i = 0; i < host_len; ++i) {
        char c = authority[i];
        if (c == '.') {
            if (!label || authority[i - 1] == '-') return -1;
            label = 0;
        } else {
            if (!alphanumeric(c) && !(label && c == '-')) return -1;
            if (++label > 63) return -1;
        }
    }
    if (!label || authority[host_len - 1] == '-') return -1;

    const char *path = authority + n;
    if (!*path) path = "/";
    if (*path != '/' && *path != '?') return -1;
    for (const char *p = path; *p; ++p)
        if (*p <= ' ' || *p > '~' || *p == '#' || *p == '\\')
            return -1;

    int written = snprintf(request->message, sizeof request->message,
        "GET %s%s HTTP/1.0\r\nHost: %.*s\r\nAccept: text/html\r\n"
        "Accept-Encoding: identity\r\nConnection: close\r\n\r\n",
        *path == '?' ? "/" : "", path, (int)n, authority);
    return written > 0 && (size_t)written < sizeof request->message ? written : -1;
}

static char *trim(char *p)
{
    p += strspn(p, " \t");
    char *end = p + strlen(p);
    while (end > p && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
    return p;
}

int parse_header(char *header, int *length)
{
    if (strncmp(header, "HTTP/1.0 200 ", 13) &&
        strncmp(header, "HTTP/1.1 200 ", 13))
        return -1;

    /* Reject bare line breaks before interpreting any fields. */
    for (char *p = header; *p; ++p) {
        if (*p == '\r') {
            if (*++p != '\n') return -1;
            if (!strncmp(p + 1, "\r\n", 2)) break;
        } else if (((unsigned char)*p < ' ' && *p != '\t') || *p == 127) {
            return -1;
        } else if (*p >= 'A' && *p <= 'Z') {
            *p += 'a' - 'A';
        }
    }
    int html = 0;
    *length = -1;
    char *end = strstr(header, "\r\n");
    if (!end) return -1;
    for (char *field = end + 2; (end = strstr(field, "\r\n")); field = end + 2) {
        if (field == end) return html ? 0 : -1;
        *end = 0;
        char *value = strchr(field, ':');
        if (!value || value == field) return -1;
        *value++ = 0;
        for (char *p = field; *p; ++p)
            if (!alphanumeric(*p) && !strchr("!#$%&'*+-.^_`|~", *p)) return -1;
        value = trim(value);
        if (!strcmp(field, "content-type")) {
            value[strcspn(value, ";")] = 0;
            if (html || strcmp(trim(value), "text/html")) return -1;
            html = 1;
        } else if (!strcmp(field, "content-length")) {
            if (*length >= 0 || (*length = decimal(value, INT_MAX)) < 0) return -1;
        } else if (!strcmp(field, "transfer-encoding") ||
                   !strcmp(field, "content-encoding")) {
            return -1;
        }
    }
    return -1;
}
