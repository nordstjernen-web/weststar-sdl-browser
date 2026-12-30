/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Host test: cc -std=c99 http.c test_http.c -o test_http && ./test_http */
#include "http.h"

#include <assert.h>
#include <string.h>

#define HTML "HTTP/1.0 200 OK\r\nContent-Type: Text/HTML ; charset=utf-8\r\n"

static void check_header(const char *response, int expected)
{
    char header[256];
    int length;
    assert(strlen(response) < sizeof header);
    strcpy(header, response);
    int result = parse_header(header, &length);
    if (expected == -2) assert(result < 0);
    else assert(result == 0 && length == expected);
}

int main(void)
{
    struct request request;
    int n = make_request("http://example.com", &request);
    assert(n > 0 && (size_t)n == strlen(request.message));
    assert(!strcmp(request.destination, "example.com:80"));
    assert(strstr(request.message, "GET / HTTP/1.0\r\nHost: example.com\r\n"));
    assert(make_request("http://10.0.2.2:8000/foo?q=1", &request) > 0);
    assert(!strcmp(request.destination, "10.0.2.2:8000"));
    assert(strstr(request.message, "GET /foo?q=1 HTTP/1.0\r\nHost: 10.0.2.2:8000\r\n"));

    assert(make_request("http://example.com?q=1", &request) > 0);
    assert(strstr(request.message, "GET /?q=1 HTTP/1.0\r\n"));

    const char *invalid[] = {
        "https://example.com/", "http://example.com:0", "http://:7",
        "http://user@example.com", "http://a/\r\nx-h: 2", "http://x:/",
        "http://a:65536", "http://a..b", "http://a/#", "http://a/x y",
        "ftp://example", "http://a:-1/", "http://a-.b/"
    };
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i)
        assert(make_request(invalid[i], &request) < 0);

    check_header(HTML "\r\n", -1);
    check_header(HTML "content-length: 2217\r\n\r\n", 2217);
    check_header("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n", -1);
    check_header(HTML "Content-Length: 2147483648\r\n\r\n", -2);
    check_header(HTML "Content-Length: 5\r\nContent-Length: 5\r\n\r\n", -2);
    check_header(HTML "Content-Encoding: gzip\r\n\r\n", -2);
    check_header(HTML "Transfer-Encoding: chunked\r\n\r\n", -2);
    check_header("HTTP/1.1 301 Moved\r\nContent-Type: text/html\r\n\r\n", -2);
    check_header("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\n", -2);
    check_header("HTTP/1.1 200 OK\nContent-Type: text/html\r\n\r\n", -2);
}
