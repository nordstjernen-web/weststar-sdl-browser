// SPDX-License-Identifier: GPL-3.0-or-later
#include <SDL_mutex.h>
#include <stdlib.h>

// Keep HarfBuzz's atomics and use the same cooperative locks as nstext.
using hb_mutex_impl_t = SDL_mutex *;
static SDL_mutex *create_mutex()
{
    SDL_mutex *mutex = SDL_CreateMutex();
    if (!mutex)
        abort();
    return mutex;
}

#define hb_mutex_impl_init(m)   (*(m) = create_mutex())
#define hb_mutex_impl_lock(m)   SDL_LockMutex(*(m))
#define hb_mutex_impl_unlock(m) SDL_UnlockMutex(*(m))
#define hb_mutex_impl_finish(m) SDL_DestroyMutex(*(m))
#include <harfbuzz.cc>
