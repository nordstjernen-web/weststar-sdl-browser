/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

int ws_profile_init(void);
int ws_sqlite_init(void);
int ws_open(const char *, int, ...);
FILE *ws_fopen(const char *, const char *);
int ws_stat(const char *, struct stat *);
int ws_mkdir(const char *, mode_t);
int ws_remove(const char *);
int ws_rename(const char *, const char *);
int ws_utime(const char *, void *);
int ws_chmod(const char *, mode_t);
int ws_access(const char *, int);
int ws_sync(int);
int ws_truncate(int, long);
long ws_size(int);
int ws_pread(int fd, void *data, int n, long offset);
int ws_pwrite(int fd, const void *data, int n, long offset);
int ws_fstat(int fd, struct stat *st);
