/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WESTSTAR_CLASSIC_CONFIG_H
#define WESTSTAR_CLASSIC_CONFIG_H
#include <time.h>

#undef MBEDTLS_NET_C
#undef MBEDTLS_TIMING_C
#undef MBEDTLS_FS_IO
#undef MBEDTLS_PSA_ITS_FILE_C
#undef MBEDTLS_PSA_CRYPTO_STORAGE_C
#undef MBEDTLS_AESNI_C
#undef MBEDTLS_PADLOCK_C
#undef MBEDTLS_SELF_TEST

#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT
#define MBEDTLS_PLATFORM_MS_TIME_ALT
#define MBEDTLS_PLATFORM_TIME_MACRO weststar_utc_time
time_t weststar_utc_time(time_t *out);
#endif
