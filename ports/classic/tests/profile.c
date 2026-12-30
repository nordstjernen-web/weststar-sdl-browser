/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "files/hfs.h"
#include "files/dirent.h"
#include <sqlite3.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) return __LINE__; } while (0)

/* Only for a disposable Mac profile. Refuse to reuse a test directory. */
int ws_profile_test(void)
{
    static const char *paths[] = {
        "/ws-test/abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789.sqlite",
        "/ws-test/abcdef0123456789abcdef0123456789abcdef0123456789abcdef012345678a.sqlite",
        "/ws-test/Case", "/ws-test/case"
    };
    CHECK(!ws_mkdir("/ws-test", 0700));
    for (int i = 0; i < 4; ++i) {
        int fd = ws_open(paths[i], O_RDWR | O_CREAT | O_EXCL, 0600);
        CHECK(fd >= 0);
        CHECK(ws_pwrite(fd, &i, sizeof i, 0) == sizeof i);
        CHECK(!close(fd));
    }
    DIR *d = opendir("/ws-test");
    CHECK(d);
    unsigned mask = 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        for (int i = 0; i < 4; ++i)
            if (!strcmp(e->d_name, paths[i] + 9)) mask |= 1u << i;
    }
    closedir(d);
    CHECK(mask == 15);
    CHECK(!ws_rename(paths[1], paths[0]));
    int val = -1, fd = ws_open(paths[0], O_RDONLY);
    CHECK(fd >= 0 && ws_pread(fd, &val, sizeof val, 0) == sizeof val && val == 1);
    CHECK(!close(fd));
    CHECK(!ws_remove(paths[0]) && !ws_remove(paths[2]) && !ws_remove(paths[3]));
    sqlite3 *db;
    CHECK(sqlite3_open(paths[0], &db) == SQLITE_OK);
    CHECK(sqlite3_exec(db, "CREATE TABLE t(v); INSERT INTO t VALUES (42);"
                       "BEGIN; UPDATE t SET v=7; ROLLBACK;", NULL, NULL, NULL) == SQLITE_OK);
    CHECK(sqlite3_close(db) == SQLITE_OK);
    CHECK(sqlite3_open(paths[0], &db) == SQLITE_OK);
    sqlite3_stmt *stmt;
    CHECK(sqlite3_prepare_v2(db, "SELECT v FROM t", -1, &stmt, NULL) == SQLITE_OK);
    CHECK(sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_int(stmt, 0) == 42);
    CHECK(sqlite3_finalize(stmt) == SQLITE_OK);
    CHECK(sqlite3_close(db) == SQLITE_OK);
    CHECK(!ws_remove(paths[0]) && !ws_remove("/ws-test"));
    return 0;
}
