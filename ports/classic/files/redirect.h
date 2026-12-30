/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Redirect only translation units that use Weststar profile paths. */
#pragma once
#include "hfs.h"
#define stat(path, result) ws_stat(path, result)
#define access ws_access
#define mkdir ws_mkdir
#define unlink ws_remove
#define rmdir ws_remove
#define remove ws_remove
#define rename ws_rename
#define chmod ws_chmod
#define open ws_open
#define fopen ws_fopen
#define utime ws_utime
#define fstat ws_fstat
