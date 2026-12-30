/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
typedef struct WsDir DIR;
struct dirent { char d_name[256]; };
DIR *opendir(const char *);
struct dirent *readdir(DIR *);
int closedir(DIR *);
