/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <curl/curl.h>
#include <stdio.h>
#include <string.h>
#include "ca_bundle.h"
#include "ws_curl.h"

_Static_assert(sizeof(curl_off_t) == 8, "curl_off_t must match the library");

static size_t receive(char *data, size_t size, size_t n, void *context)
{
    (void)data;
    *(size_t *)context += size * n;
    return size * n;
}

static int transfer(CURLM *multi, const char *url)
{
    struct curl_blob roots = {
        (void *)ns_ca_bundle_pem, sizeof ns_ca_bundle_pem - 1, CURL_BLOB_NOCOPY
    };
    CURL *easy = curl_easy_init();
    size_t bytes = 0;
    long status = 0;
    int failed = 1;
    if (!easy) return 1;
    if (curl_easy_setopt(easy, CURLOPT_URL, url) ||
        curl_easy_setopt(easy, CURLOPT_PROTOCOLS_STR, "http,https") ||
        curl_easy_setopt(easy, CURLOPT_CAINFO_BLOB, &roots) ||
        curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, receive) ||
        curl_easy_setopt(easy, CURLOPT_WRITEDATA, &bytes) ||
        curl_easy_setopt(easy, CURLOPT_TIMEOUT, 60L) ||
        curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L))
        goto done;
    CURLcode result;
    if (multi) {
        if (curl_multi_add_handle(multi, easy)) goto done;
        int running, left;
        do {
            if (curl_multi_perform(multi, &running)) goto remove;
            if (running && curl_multi_poll(multi, NULL, 0, 100, NULL)) goto remove;
        } while (running);
        CURLMsg *msg = curl_multi_info_read(multi, &left);
        if (!msg || msg->msg != CURLMSG_DONE || msg->easy_handle != easy) goto remove;
        result = msg->data.result;
    } else {
        result = curl_easy_perform(easy);
    }
    if (!curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status) &&
        !result && status == 200 && bytes) failed = 0;
    FILE *log = fopen("curl.log", "a");
    if (log) {
        fprintf(log, "%s curl=%d http=%ld bytes=%lu\n",
                multi ? "multi" : "easy", (int)result, status, (unsigned long)bytes);
        fclose(log);
    }
remove:
    if (multi) curl_multi_remove_handle(multi, easy);
done:
    curl_easy_cleanup(easy);
    return failed;
}

int main(void)
{
    int status = 1;
    if (curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK) {
        CURLM *multi = curl_multi_init();
        if (multi) {
            if (!curl_multi_wakeup(multi) && !curl_multi_poll(multi, NULL, 0, 2000, NULL)) {
                status = 2 * transfer(NULL, WS_HTTP_URL);
                status += 4 * transfer(multi, WS_HTTPS_URL);
            }
            curl_multi_cleanup(multi);
        }
        curl_global_cleanup();
        ws_curl_shutdown();
    }
    FILE *out = fopen("probe.status", "w");
    if (out) {
        fprintf(out, "%d\n", status);
        fclose(out);
    }
    return status;
}
