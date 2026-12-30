/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <Events.h>
#include "thread_manager.h"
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
    Uint64 start = SDL_GetTicks64();
    do {
        YieldToAnyThread();
    } while (SDL_GetTicks64() - start < ms);
}
