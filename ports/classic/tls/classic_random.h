/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WESTSTAR_CLASSIC_RANDOM_H
#define WESTSTAR_CLASSIC_RANDOM_H
#include <stddef.h>

/* On failure (-1) discard the entire output. Returns 0 on success. */
int weststar_random(void *output, size_t length);
#endif
