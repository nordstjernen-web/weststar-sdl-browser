/* SPDX-License-Identifier: GPL-3.0-or-later */
#define _DEFAULT_SOURCE
#include "entropy_poll.h"
#include "classic_random.h"
#include <mbedtls/entropy.h>
#include <mbedtls/hmac_drbg.h>
#include <mbedtls/platform_time.h>
#include <mbedtls/platform_util.h>
#include <mbedtls/sha256.h>
#include <Files.h>
#include <Processes.h>
#include <OSUtils.h>
#include <Timer.h>
#include <string.h>
#include <unistd.h>

time_t weststar_utc_time(time_t *out)
{
    unsigned long secs;
    MachineLocation loc;
    GetDateTime(&secs);
    ReadLocation(&loc);
    long delta = loc.u.gmtDelta & 0x00ffffff;
    if (delta & 0x00800000) delta -= 0x01000000;
    time_t utc = (time_t)secs - 2082844800L - delta;
    if (out) *out = utc;
    return utc;
}

mbedtls_ms_time_t mbedtls_ms_time(void)
{
    UnsignedWide us;
    Microseconds(&us);
    return (((uint64_t)us.hi << 32) | us.lo) / 1000;
}

/* Trust the private application directory and its provisioner. The checksum
 * detects damage only. Restoring an image requires fresh host provisioning. */
enum { SEED_BYTES = 64, RECORD_BYTES = SEED_BYTES + 32 };
static mbedtls_hmac_drbg_context rng;

static int rotate_seed(void)
{
    ProcessSerialNumber psn;
    FSSpec app;
    ProcessInfoRec info = { .processInfoLength = sizeof(info), .processAppSpec = &app };
    static const unsigned char name[] = "\015Weststar.seed";
    short file;
    if (GetCurrentProcess(&psn) || GetProcessInformation(&psn, &info) ||
        HOpenDF(app.vRefNum, app.parID, name, fsRdWrPerm, &file))
        return -1;

    int result = -1;
    unsigned char record[RECORD_BYTES], digest[32], extra[32];
    LONGINT size, count = RECORD_BYTES;
    const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!md || GetEOF(file, &size) || size != RECORD_BYTES ||
        FSRead(file, &count, record) || count != RECORD_BYTES ||
        mbedtls_sha256(record, SEED_BYTES, digest, 0) ||
        memcmp(digest, record + SEED_BYTES, sizeof digest) ||
        mbedtls_hmac_drbg_seed_buf(&rng, md, record, SEED_BYTES))
        goto done;

    if (getentropy(extra, sizeof extra) == 0 &&
        mbedtls_hmac_drbg_update(&rng, extra, sizeof extra))
        goto done;

    /* Commit the next launch's seed before releasing any output. */
    if (mbedtls_hmac_drbg_random(&rng, record, SEED_BYTES) ||
        mbedtls_sha256(record, SEED_BYTES, record + SEED_BYTES, 0) ||
        SetFPos(file, fsFromStart, 0) ||
        FSWrite(file, &count, record) || count != RECORD_BYTES)
        goto done;
    result = 0;
done:
    mbedtls_platform_zeroize(record, sizeof record);
    mbedtls_platform_zeroize(digest, sizeof digest);
    mbedtls_platform_zeroize(extra, sizeof extra);
    if (FSClose(file) || result || FlushVol(NULL, app.vRefNum))
        return -1;
    return 0;
}

int weststar_random(void *output, size_t length)
{
    /* Cooperative callers. Reject reentry while updating the shared RNG. */
    static int ready, busy;
    unsigned char *p = output;
    if (busy || (!p && length)) return -1;
    busy = 1;
    if (!ready) {
        mbedtls_hmac_drbg_init(&rng);
        if (rotate_seed()) goto fail;
        ready = 1;
    }
    while (length) {
        size_t n = length > MBEDTLS_HMAC_DRBG_MAX_REQUEST
                 ? MBEDTLS_HMAC_DRBG_MAX_REQUEST : length;
        if (mbedtls_hmac_drbg_random(&rng, p, n)) goto fail;
        p += n;
        length -= n;
    }
    busy = 0;
    return 0;
fail:
    mbedtls_hmac_drbg_free(&rng);
    ready = busy = 0;
    return -1;
}

int mbedtls_hardware_poll(void *data, unsigned char *out, size_t len, size_t *olen)
{
    (void)data;
    *olen = 0;
    if (weststar_random(out, len)) return MBEDTLS_ERR_ENTROPY_SOURCE_FAILED;
    *olen = len;
    return 0;
}
