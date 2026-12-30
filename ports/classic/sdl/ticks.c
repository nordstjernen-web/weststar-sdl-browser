/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Classic Mac OS clock for SDL's single-threaded configuration.
 * No timer callback thread. Event deadlines still need a running clock. */
#include <Events.h>
#include <OSUtils.h>
#include <SDL2/SDL_timer.h>

enum { ticks_per_second = 60 };

Uint64 SDL_GetPerformanceCounter(void)
{
    static Uint64 count;
    Uint32 now = TickCount();
    count += (Uint32)(now - (Uint32)count);
    return count;
}

Uint64 SDL_GetPerformanceFrequency(void)
{
    return ticks_per_second;
}

Uint64 SDL_GetTicks64(void)
{
    static Uint64 start;
    static int started;
    Uint64 now = SDL_GetPerformanceCounter();
    if (!started) {
        start = now;
        started = 1;
    }
    return (now - start) * 1000 / ticks_per_second;
}

void SDL_Delay(Uint32 ms)
{
    LONGINT final_tick;
    Delay((LONGINT)(((Uint64)ms * ticks_per_second + 999) / 1000), &final_tick);
}
