/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <Multiverse.h>
#include <stdio.h>
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "files/hfs.h"
#include "classic_random.h"

extern int ws_profile_test(void);

int main(void)
{
    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    InitCursor();
    SDL_SetMainReady();
    int code = 0;
    unsigned char check;
    if (weststar_random(&check, 1)) code = 1;
    else if (ws_profile_init()) code = 2;
    else if (ws_sqlite_init()) code = 3;
    else code = ws_profile_test();
    short ref;
    if (Create("\pprobe.status", 0, 'WStr', 'TEXT') == noErr &&
        FSOpen("\pprobe.status", 0, &ref) == noErr) {
        char buf[32];
        long len = snprintf(buf, sizeof buf, "%d\n", code);
        FSWrite(ref, &len, buf);
        FSClose(ref);
    }
    return code;
}
