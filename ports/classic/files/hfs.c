/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "hfs.h"
#include "dirent.h"
#include <Multiverse.h>
#include <errno.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <mbedtls/sha256.h>

/* All browser paths start at a private profile. Walk by parent ID, never
 * pass a path (or a user-supplied volume name) to the File Manager. */
static short volume;
static int32_t root;
extern const int kMacRefNumOffset;

static int failure(int e) { errno = e; return -1; }
static int result(OSErr e)
{
    switch (e) {
    case noErr: return 0;
    case dupFNErr: return failure(EEXIST);
    case fnfErr: case dirNFErr: return failure(ENOENT);
    case dskFulErr: return failure(ENOSPC);
    case fBsyErr: case opWrErr: return failure(EBUSY);
    case permErr: case wPrErr: return failure(EACCES);
    default: return failure(EIO);
    }
}

static int lookup(FSSpec *s, CInfoPBRec *pb)
{
    memset(pb, 0, sizeof *pb);
    pb->hFileInfo.ioVRefNum = s->vRefNum;
    pb->hFileInfo.ioDirID = s->parID;
    pb->hFileInfo.ioNamePtr = s->name;
    return result(PBGetCatInfoSync(pb));
}

static int folder(FSSpec *s, int32_t *id)
{
    CInfoPBRec pb;
    if (lookup(s, &pb)) return -1;
    if (!(pb.hFileInfo.ioFlAttrib & ioDirMask)) return failure(ENOTDIR);
    *id = pb.dirInfo.ioDrDirID;
    return 0;
}

int ws_profile_init(void)
{
    FSSpec s = {.name = "\pWeststar Profile"};
    if (result(FindFolder(-32768, kPreferencesFolderType, true, &s.vRefNum, &s.parID)))
        return -1;
    volume = s.vRefNum;
    OSErr err = FSpDirCreate(&s, 0, &root);
    return err == dupFNErr ? folder(&s, &root) : result(err);
}

/* Keep only short lowercase ASCII names literal on case-insensitive HFS.
 * ~digest holds file data or a folder. !digest records its logical name
 * separately so replacing the data via FSpExchangeFiles preserves names. */
static int leaf(Str63 name, const char *p, size_t n)
{
    if (n > 255) return failure(ENAMETOOLONG);
    if (!n || memchr(p, ':', n) || memchr(p, '/', n) || memchr(p, 0, n) ||
        (n == 1 && *p == '.') || (n == 2 && !memcmp(p, "..", 2)))
        return failure(EINVAL);
    int literal = n <= 31 && *p != '~' && *p != '!';
    for (size_t i = 0; literal && i < n; ++i)
        if ((unsigned char)p[i] < 32 || (unsigned char)p[i] >= 127 ||
            (p[i] >= 'A' && p[i] <= 'Z')) literal = 0;
    if (literal) {
        name[0] = n;
        memcpy(name + 1, p, n);
    } else {
        unsigned char hash[32];
        const char hex[] = "0123456789abcdef";
        if (mbedtls_sha256((const unsigned char *)p, n, hash, 0)) return failure(EIO);
        name[0] = 31;
        name[1] = '~';
        for (unsigned i = 0; i < 15; ++i) {
            name[2+i*2] = hex[hash[i] >> 4];
            name[3+i*2] = hex[hash[i] & 15];
        }
    }
    return 0;
}

static FSSpec sidecar(const FSSpec *s)
{
    FSSpec meta = *s;
    meta.name[1] = '!';
    return meta;
}

static int read_name(const FSSpec *s, Str255 logical)
{
    FSSpec meta = sidecar(s);
    short ref;
    if (result(FSpOpenDF(&meta, fsRdPerm, &ref))) return -1;
    LONGINT n;
    int bad = GetEOF(ref, &n) || n <= 0 || n > 255;
    if (!bad) {
        logical[0] = n;
        bad = FSRead(ref, &n, logical + 1) || n != logical[0];
    }
    if (FSClose(ref) || bad) return failure(EIO);
    return 0;
}

/* Publish the name first. An interrupted create leaves at most a hidden
 * sidecar, reusable after checking the exact bytes on the next attempt. */
static int prepare_name(const FSSpec *s, const Str255 logical)
{
    if (s->name[1] != '~') return 0;
    FSSpec meta = sidecar(s);
    OSErr err = FSpCreate(&meta, 'WStr', 'BINA', 0);
    if (err == dupFNErr) {
        Str255 old;
        if (read_name(s, old)) return -1;
        return old[0] != logical[0] || memcmp(old + 1, logical + 1, old[0])
             ? failure(EEXIST) : 0;
    }
    if (result(err)) return -1;
    short ref;
    err = FSpOpenDF(&meta, fsRdWrPerm, &ref);
    if (!err) {
        LONGINT n = logical[0];
        err = FSWrite(ref, &n, logical + 1);
        OSErr closed = FSClose(ref);
        if (!err && n != logical[0]) err = dskFulErr;
        if (!err) err = closed;
    }
    if (err) FSpDelete(&meta);
    return result(err);
}

static void forget_name(const FSSpec *s)
{
    if (s->name[1] == '~') {
        FSSpec meta = sidecar(s);
        FSpDelete(&meta);
    }
}

static int publish_result(FSSpec *s, OSErr err)
{
    if (err && err != dupFNErr && s->name[1] == '~') {
        CInfoPBRec pb;
        if (lookup(s, &pb) && errno == ENOENT) forget_name(s);
    }
    return result(err);
}

static int resolve(const char *p, FSSpec *s, Str255 logical)
{
    if (!root || !p || !*p) return failure(ENOENT);
    *s = (FSSpec){.vRefNum = volume, .parID = root};
    while (*p) {
        p += strspn(p, "/");
        size_t n = strcspn(p, "/");
        if (n && !(n == 1 && *p == '.')) {
            if (s->name[0] && folder(s, &s->parID)) return -1;
            if (leaf(s->name, p, n)) return -1;
            if (logical) {
                logical[0] = n;
                memcpy(logical + 1, p, n);
            }
        }
        p += n;
    }
    return 0;
}

static int file(const char *path, FSSpec *s, Str255 logical)
{
    if (resolve(path, s, logical)) return -1;
    return s->name[0] ? 0 : failure(EISDIR);
}

int ws_stat(const char *p, struct stat *st)
{
    FSSpec s;
    if (resolve(p, &s, NULL)) return -1;
    memset(st, 0, sizeof *st);
    st->st_mode = S_IFDIR | 0700;
    if (!s.name[0]) return 0;
    CInfoPBRec pb;
    if (lookup(&s, &pb)) return -1;
    HFileInfo *f = &pb.hFileInfo;
    if (!(f->ioFlAttrib & ioDirMask)) {
        st->st_mode = S_IFREG | 0600;
        st->st_size = f->ioFlLgLen;
    }
    st->st_ctime = f->ioFlCrDat - 2082844800UL;
    st->st_mtime = st->st_atime = f->ioFlMdDat - 2082844800UL;
    return 0;
}

int ws_access(const char *p, int mode)
{
    struct stat st;
    if (ws_stat(p, &st)) return -1;
    return (mode & X_OK) && !S_ISDIR(st.st_mode) ? failure(EACCES) : 0;
}

int ws_mkdir(const char *p, mode_t mode)
{
    FSSpec s;
    int32_t id;
    Str255 logical;
    if (resolve(p, &s, logical)) return -1;
    if (!s.name[0]) return failure(EEXIST);
    if (prepare_name(&s, logical)) return -1;
    return publish_result(&s, FSpDirCreate(&s, 0, &id));
}

int ws_remove(const char *p)
{
    FSSpec s;
    if (file(p, &s, NULL) || result(FSpDelete(&s))) return -1;
    forget_name(&s);
    return 0;
}

int ws_rename(const char *a, const char *b)
{
    FSSpec from, to;
    Str255 logical;
    if (file(a, &from, NULL) || file(b, &to, logical)) return -1;
    if (from.parID != to.parID) return failure(EXDEV);
    CInfoPBRec pb;
    if (lookup(&from, &pb)) return -1;
    if (!memcmp(from.name, to.name, from.name[0]+1)) return 0;
    if (prepare_name(&to, logical)) return -1;
    OSErr err = FSpRename(&from, to.name);
    if (err == dupFNErr) {
        if (result(FSpExchangeFiles(&from, &to)) || result(FSpDelete(&from))) return -1;
    } else if (publish_result(&to, err)) return -1;
    forget_name(&from);
    return 0;
}

int ws_utime(const char *path, void *times)
{
    FSSpec s;
    CInfoPBRec pb;
    if (times) return failure(ENOTSUP);
    if (file(path, &s, NULL) || lookup(&s, &pb)) return -1;
    GetDateTime(&pb.hFileInfo.ioFlMdDat);
    pb.hFileInfo.ioDirID = s.parID;
    return result(PBSetCatInfoSync(&pb));
}

int ws_chmod(const char *path, mode_t mode) { return failure(ENOTSUP); }

int ws_open(const char *p, int flags, ...)
{
    FSSpec s;
    short ref;
    Str255 logical;
    if (file(p, &s, logical)) return -1;
    if (flags & O_CREAT) {
        if (prepare_name(&s, logical)) return -1;
        OSErr err = FSpCreate(&s, 'WStr', 'BINA', 0);
        if ((err != dupFNErr || (flags & O_EXCL)) && publish_result(&s, err))
            return -1;
    }
    int perm = (flags & O_ACCMODE) == O_RDONLY ? fsRdPerm : fsRdWrPerm;
    if (result(FSpOpenDF(&s, perm, &ref))) return -1;
    if (((flags & O_TRUNC) && result(SetEOF(ref, 0))) ||
        ((flags & O_APPEND) && result(SetFPos(ref, fsFromLEOF, 0)))) {
        FSClose(ref);
        return -1;
    }
    return kMacRefNumOffset + ref;
}

FILE *ws_fopen(const char *p, const char *mode)
{
    int flags = (*mode == 'r') ? O_RDONLY : O_WRONLY | O_CREAT;
    if (*mode == 'w') flags |= O_TRUNC;
    if (*mode == 'a') flags |= O_APPEND;
    if (strchr(mode, 'x')) flags |= O_EXCL;
    if (strchr(mode, '+')) flags = (flags & ~O_ACCMODE) | O_RDWR;
    int fd = ws_open(p, flags);
    if (fd < 0) return NULL;
    FILE *fp = fdopen(fd, mode);
    if (!fp) close(fd);
    return fp;
}

int ws_sync(int fd) { return result(FlushVol(NULL, volume)); }
int ws_truncate(int fd, long n) { return result(SetEOF(fd - kMacRefNumOffset, n)); }
long ws_size(int fd)
{
    LONGINT length;
    return result(GetEOF(fd - kMacRefNumOffset, &length)) ? -1 : length;
}

/* The absolute position and transfer are one File Manager request even
 * when several SQLite connections share the same fork. */
static int transfer(int fd, void *data, int n, long offset, int writing)
{
    if (n < 0 || offset < 0 || offset > INT32_MAX - n) return failure(EINVAL);
    ParamBlockRec pb = {0};
    pb.ioParam.ioRefNum = fd - kMacRefNumOffset;
    pb.ioParam.ioBuffer = data;
    pb.ioParam.ioReqCount = n;
    pb.ioParam.ioPosMode = fsFromStart;
    pb.ioParam.ioPosOffset = offset;
    OSErr err = writing ? PBWriteSync(&pb) : PBReadSync(&pb);
    if (err && (writing || err != eofErr)) return result(err);
    return pb.ioParam.ioActCount;
}

int ws_pread(int fd, void *data, int n, long offset)
{
    return transfer(fd, data, n, offset, 0);
}

int ws_pwrite(int fd, const void *data, int n, long offset)
{
    return transfer(fd, (void *)data, n, offset, 1);
}

struct WsDir { int32_t id; short index; struct dirent entry; };

DIR *opendir(const char *path)
{
    FSSpec s;
    int32_t id = root;
    if (resolve(path, &s, NULL) || (s.name[0] && folder(&s, &id))) return NULL;
    DIR *d = calloc(1, sizeof *d);
    if (d) d->id = id;
    return d;
}

struct dirent *readdir(DIR *d)
{
    while (d->index < INT16_MAX) {
        Str255 name, logical;
        CInfoPBRec pb = {0};
        pb.hFileInfo.ioDirID = d->id;
        pb.hFileInfo.ioVRefNum = volume;
        pb.hFileInfo.ioFDirIndex = ++d->index;
        pb.hFileInfo.ioNamePtr = name;
        if (PBGetCatInfoSync(&pb)) return NULL;
        if (!name[0] || name[0] > 31 || name[1] == '!') continue;
        if (name[1] == '~') {
            FSSpec s = {.parID = d->id, .vRefNum = volume};
            memcpy(s.name, name, name[0] + 1);
            if (read_name(&s, logical)) continue;
        } else {
            memcpy(logical, name, name[0] + 1);
        }
        /* Never return a malformed component or one pointing elsewhere. */
        Str63 expected;
        if (leaf(expected, (const char *)logical + 1, logical[0]) ||
            expected[0] != name[0] || memcmp(expected + 1, name + 1, name[0])) continue;
        memcpy(d->entry.d_name, logical + 1, logical[0]);
        d->entry.d_name[logical[0]] = 0;
        return &d->entry;
    }
    return NULL;
}
int closedir(DIR *d) { free(d); return 0; }

/* The virtual working directory is always the profile root. */
char *getcwd(char *buf, size_t size)
{
    if (size < 2) { errno = ERANGE; return NULL; }
    if (!buf) buf = malloc(size);
    return buf ? strcpy(buf, "/") : NULL;
}

char *realpath(const char *path, char *buf)
{
    struct stat st;
    if (ws_stat(path, &st)) return NULL;
    if (buf) { errno = ENOTSUP; return NULL; }
    char *full = malloc(strlen(path) + 2);
    if (!full) return NULL;
    char *out = full;
    while (*path) {
        path += strspn(path, "/");
        size_t n = strcspn(path, "/");
        if (n && !(n == 1 && *path == '.')) {
            *out++ = '/';
            memcpy(out, path, n);
            out += n;
        }
        path += n;
    }
    if (out == full) *out++ = '/';
    *out = 0;
    return full;
}

int access(const char *p, int mode) { return ws_access(p, mode); }

#include <sys/file.h>
int flock(int fd, int operation)
{
    if (operation != (LOCK_EX | LOCK_NB)) return failure(ENOTSUP);
    ParamBlockRec pb = {0};
    pb.ioParam.ioRefNum = fd - kMacRefNumOffset;
    pb.ioParam.ioReqCount = 1;
    pb.ioParam.ioPosMode = fsFromStart;
    return result(PBLockRangeSync(&pb));
}

int ws_fstat(int fd, struct stat *st)
{
    long size = ws_size(fd);
    if (size < 0) return -1;
    memset(st, 0, sizeof *st);
    st->st_size = size;
    st->st_mode = S_IFREG | 0600;
    return 0;
}
