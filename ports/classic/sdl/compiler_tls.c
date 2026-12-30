/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Retro68 GCC emulated TLS descriptors on 32-bit PowerPC. Use SDL's
 * per-Thread-Manager slots for the browser's C _Thread_local variables. */
#include <SDL_thread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t size, alignment;
    SDL_TLSID slot;
    const void *initial;
} Descriptor;
_Static_assert(sizeof(Descriptor) == 16, "Unexpected PowerPC TLS ABI");

static void release(void *data)
{
    free(((void **)data)[-1]);
}

void *__emutls_get_address(void *object)
{
    Descriptor *d = object;
    if (!d->slot) {
        d->slot = SDL_TLSCreate();
        if (!d->slot) abort();
    }
    void *data = SDL_TLSGet(d->slot);
    if (!data) {
        size_t mask = (d->alignment > sizeof(void *) ? d->alignment : sizeof(void *)) - 1;
        void *base = calloc(1, sizeof(void *) + mask + d->size);
        if (!base) abort();
        data = (void *)(((uintptr_t)base + sizeof(void *) + mask) & ~mask);
        ((void **)data)[-1] = base;
        if (d->initial) memcpy(data, d->initial, d->size);
        if (SDL_TLSSet(d->slot, data, release)) abort();
    }
    return data;
}
