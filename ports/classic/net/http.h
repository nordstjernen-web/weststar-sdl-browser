/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WESTSTAR_HTTP_H
#define WESTSTAR_HTTP_H

struct request {
    char destination[256];
    char message[2400];
};

int make_request(const char *url, struct request *request);
/* Destructively parse the complete header. Length -1 means read until EOF. */
int parse_header(char *header, int *length);

#endif
