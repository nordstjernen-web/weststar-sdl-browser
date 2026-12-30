/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef WESTSTAR_CLASSIC_VIDEO_H
#define WESTSTAR_CLASSIC_VIDEO_H

#include "SDL_internal.h"
#include "video/SDL_sysvideo.h"
#include "events/SDL_keyboard_c.h"
#include "events/SDL_mouse_c.h"
#include "events/SDL_windowevents_c.h"
#include <Multiverse.h>

typedef struct {
    WindowPtr window;
    GWorldPtr world;
    Uint8 button;
} ClassicWindow;

void classic_pump_events(_THIS);
int classic_present(_THIS, SDL_Window *window, const SDL_Rect *rects, int count);
void classic_title(Str255 title, const char *utf8);

#endif
