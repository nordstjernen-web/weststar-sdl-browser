/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
struct hostent {
    char *h_name, **h_aliases;
    int h_addrtype, h_length;
    char **h_addr_list;
};
struct hostent *gethostbyname(const char *);
