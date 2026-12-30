/* SPDX-License-Identifier: GPL-3.0-or-later */
/* SQLite rollback-journal VFS. Hold one Mac file fork open per database.
 * Each SQLite connection has a separate lock level. No callback yields
 * between the absolute seek and its read or write. */
#include "hfs.h"
#include "classic_random.h"
#include <sqlite3.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL_timer.h>

typedef struct Handle Handle;
struct Handle {
    sqlite3_file base;
    Handle *next;
    int fd, level, flags;
    char name[1025];
};
static Handle *handles;

static int close_db(sqlite3_file *f)
{
    Handle *h = (Handle *)f;
    Handle **slot = &handles;
    while (*slot != h) slot = &(*slot)->next;
    *slot = h->next;
    for (Handle *p = handles; p; p = p->next)
        if (p->fd == h->fd) return SQLITE_OK;
    if (close(h->fd)) return SQLITE_IOERR_CLOSE;
    if ((h->flags & SQLITE_OPEN_DELETEONCLOSE) && ws_remove(h->name))
        return SQLITE_IOERR_DELETE;
    return SQLITE_OK;
}

static int valid_offset(sqlite3_int64 offset, int n)
{
    return offset >= 0 && offset <= INT32_MAX - n;
}

static int read_db(sqlite3_file *f, void *data, int n, sqlite3_int64 offset)
{
    Handle *h = (Handle *)f;
    long size = ws_size(h->fd);
    if (size < 0) return SQLITE_IOERR_FSTAT;
    int amount = offset >= size ? 0 : offset + n > size ? (int)(size - offset) : n;
    if (amount && (!valid_offset(offset, amount) || ws_pread(h->fd, data, amount, offset) != amount))
        return SQLITE_IOERR_READ;
    if (amount == n) return SQLITE_OK;
    memset((char *)data + amount, 0, n - amount);
    return SQLITE_IOERR_SHORT_READ;
}

static int write_db(sqlite3_file *f, const void *data, int n, sqlite3_int64 offset)
{
    Handle *h = (Handle *)f;
    if (h->flags & SQLITE_OPEN_READONLY) return SQLITE_READONLY;
    if (!valid_offset(offset, n)) return SQLITE_IOERR_SEEK;
    return ws_pwrite(h->fd, data, n, offset) == n ? SQLITE_OK : SQLITE_IOERR_WRITE;
}

static int truncate_db(sqlite3_file *f, sqlite3_int64 size)
{
    return size >= 0 && size <= INT32_MAX && !ws_truncate(((Handle *)f)->fd, size)
        ? SQLITE_OK : SQLITE_IOERR_TRUNCATE;
}

static int sync_db(sqlite3_file *f, int flags)
{
    return ws_sync(((Handle *)f)->fd) ? SQLITE_IOERR_FSYNC : SQLITE_OK;
}

static int size_db(sqlite3_file *f, sqlite3_int64 *size)
{
    *size = ws_size(((Handle *)f)->fd);
    return *size < 0 ? SQLITE_IOERR_FSTAT : SQLITE_OK;
}

static int lock_db(sqlite3_file *f, int level)
{
    Handle *h = (Handle *)f;
    if (level <= h->level) return SQLITE_OK;
    for (Handle *p = handles; p; p = p->next) {
        if (p == h || p->fd != h->fd) continue;
        if (p->level >= SQLITE_LOCK_PENDING ||
            (level >= SQLITE_LOCK_RESERVED && p->level >= SQLITE_LOCK_RESERVED) ||
            (level == SQLITE_LOCK_EXCLUSIVE && p->level >= SQLITE_LOCK_SHARED))
            return SQLITE_BUSY;
    }
    h->level = level;
    return SQLITE_OK;
}

static int unlock_db(sqlite3_file *f, int level)
{
    ((Handle *)f)->level = level;
    return SQLITE_OK;
}

static int reserved(sqlite3_file *f, int *out)
{
    *out = 0;
    for (Handle *p = handles; p; p = p->next)
        if (p->fd == ((Handle *)f)->fd && p->level >= SQLITE_LOCK_RESERVED) *out = 1;
    return SQLITE_OK;
}

static int control(sqlite3_file *f, int op, void *data) { return SQLITE_NOTFOUND; }
static int sector(sqlite3_file *f) { return 4096; }
static int caps(sqlite3_file *f) { return 0; }

static const sqlite3_io_methods methods = {
    .iVersion = 1, .xClose = close_db, .xRead = read_db, .xWrite = write_db,
    .xTruncate = truncate_db, .xSync = sync_db, .xFileSize = size_db,
    .xLock = lock_db, .xUnlock = unlock_db, .xCheckReservedLock = reserved,
    .xFileControl = control, .xSectorSize = sector, .xDeviceCharacteristics = caps
};

static int open_db(sqlite3_vfs *v, const char *name, sqlite3_file *f, int flags, int *out)
{
    Handle *h = (Handle *)f;
    memset(h, 0, sizeof *h);
    if (!name || strlen(name) >= sizeof h->name) return SQLITE_CANTOPEN;
    strcpy(h->name, name);
    h->flags = flags;
    h->fd = -1;
    for (Handle *p = handles; p; p = p->next) {
        if (strcmp(name, p->name)) continue;
        if ((flags | p->flags) & (SQLITE_OPEN_DELETEONCLOSE | SQLITE_OPEN_EXCLUSIVE))
            return SQLITE_BUSY;
        if ((p->flags & SQLITE_OPEN_READONLY) && (flags & SQLITE_OPEN_READWRITE))
            return SQLITE_BUSY;
        h->fd = p->fd;
        break;
    }
    if (h->fd < 0) {
        int mode = (flags & SQLITE_OPEN_READONLY) ? O_RDONLY : O_RDWR;
        if (flags & SQLITE_OPEN_CREATE) mode |= O_CREAT;
        if (flags & SQLITE_OPEN_EXCLUSIVE) mode |= O_EXCL;
        h->fd = ws_open(name, mode);
        if (h->fd < 0) return SQLITE_CANTOPEN;
    }
    h->next = handles;
    handles = h;
    f->pMethods = &methods;
    if (out) *out = flags;
    return SQLITE_OK;
}

static int delete_db(sqlite3_vfs *v, const char *name, int sync)
{
    if (ws_remove(name)) return errno == ENOENT ? SQLITE_IOERR_DELETE_NOENT : SQLITE_IOERR_DELETE;
    return sync && ws_sync(-1) ? SQLITE_IOERR_DIR_FSYNC : SQLITE_OK;
}

static int exists(sqlite3_vfs *v, const char *name, int mode, int *out)
{
    struct stat st;
    if (ws_stat(name, &st)) {
        *out = 0;
        return errno == ENOENT ? SQLITE_OK : SQLITE_IOERR_ACCESS;
    }
    *out = mode != SQLITE_ACCESS_EXISTS || st.st_size > 0;
    return SQLITE_OK;
}

static int full_path(sqlite3_vfs *v, const char *name, int n, char *out)
{
    if (strlen(name) + 2 > (size_t)n) return SQLITE_CANTOPEN;
    if (*name != '/') *out++ = '/';
    strcpy(out, name);
    return SQLITE_OK;
}

static int random_bytes(sqlite3_vfs *v, int n, char *buf)
{
    return weststar_random(buf, n) ? 0 : n;
}

static int wait_busy(sqlite3_vfs *v, int us)
{
    SDL_Delay((us + 999) / 1000);
    return us;
}

static int now(sqlite3_vfs *v, double *julian)
{
    extern time_t weststar_utc_time(time_t *);
    *julian = weststar_utc_time(NULL) / 86400.0 + 2440587.5;
    return SQLITE_OK;
}

static sqlite3_vfs classic = {
    .iVersion = 1, .szOsFile = sizeof(Handle), .mxPathname = 1024, .zName = "hfs",
    .xOpen = open_db, .xDelete = delete_db, .xAccess = exists, .xFullPathname = full_path,
    .xRandomness = random_bytes, .xSleep = wait_busy, .xCurrentTime = now
};

int sqlite3_os_init(void) { return sqlite3_vfs_register(&classic, 1); }
int sqlite3_os_end(void) { return sqlite3_vfs_unregister(&classic); }

/* VFS busy waits yield to other Mac threads, so SQLite itself needs
 * recursive mutexes even on one cooperative CPU. */
#include <SDL_mutex.h>

static SDL_mutex *fixed[SQLITE_MUTEX_STATIC_VFS3 + 1];

static int mutex_end(void)
{
    for (int i = SQLITE_MUTEX_STATIC_MAIN; i <= SQLITE_MUTEX_STATIC_VFS3; ++i) {
        if (fixed[i]) SDL_DestroyMutex(fixed[i]);
        fixed[i] = NULL;
    }
    return SQLITE_OK;
}

static int mutex_init(void)
{
    for (int i = SQLITE_MUTEX_STATIC_MAIN; i <= SQLITE_MUTEX_STATIC_VFS3; ++i) {
        if (!fixed[i]) fixed[i] = SDL_CreateMutex();
        if (!fixed[i]) {
            mutex_end();
            return SQLITE_NOMEM;
        }
    }
    return SQLITE_OK;
}

static sqlite3_mutex *mutex_alloc(int type)
{
    if (type < 0 || type > SQLITE_MUTEX_STATIC_VFS3) return NULL;
    return (sqlite3_mutex *)(type < SQLITE_MUTEX_STATIC_MAIN ? SDL_CreateMutex() : fixed[type]);
}

static void mutex_free(sqlite3_mutex *m) { SDL_DestroyMutex((SDL_mutex *)m); }
static void mutex_enter(sqlite3_mutex *m) { if (SDL_LockMutex((SDL_mutex *)m)) abort(); }
static void mutex_leave(sqlite3_mutex *m) { if (SDL_UnlockMutex((SDL_mutex *)m)) abort(); }
static int mutex_try(sqlite3_mutex *m)
{
    return SDL_TryLockMutex((SDL_mutex *)m) ? SQLITE_BUSY : SQLITE_OK;
}

int ws_sqlite_init(void)
{
    static sqlite3_mutex_methods locks = {
        mutex_init, mutex_end, mutex_alloc, mutex_free,
        mutex_enter, mutex_try, mutex_leave, NULL, NULL
    };
    return sqlite3_config(SQLITE_CONFIG_MUTEX, &locks) ||
           sqlite3_config(SQLITE_CONFIG_SERIALIZED) || sqlite3_initialize();
}
