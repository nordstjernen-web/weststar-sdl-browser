/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <Multiverse.h>
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include "files/hfs.h"
#include "classic_random.h"
#include "ws_curl.h"
extern int ns_browser_main(int argc, char **argv);

int main(void)
{
    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    InitCursor();
    unsigned char check;
    if (weststar_random(&check, 1) || ws_profile_init()) return 1;
    SDL_SetMainReady();
    if (ws_sqlite_init()) return 2;
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    char *args[] = {"Weststar", "http://info.cern.ch/hypertext/WWW/TheProject.html", NULL};
    int code = ns_browser_main(2, args);
    ws_curl_shutdown();
    return code;
}
