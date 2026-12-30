/* Weststar on Classic Mac OS: offline platform and engine smoke test.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <Multiverse.h>
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <math.h>
#include <string.h>
#include "gfx.h"
#include "html.h"

int weststar_html_probe(void);
bool weststar_js_probe(ns_node *doc);

enum { WIDTH = 512, HEIGHT = 284 };
static const char page[] =
    "<!doctype html><title>Weststar</title>"
    "<h1>Weststar</h1><p>PowerPC &amp; Mac OS 9</p>"
    "<small>Loading</small>";

static bool label(const ns_node *doc, const char *tag, short y, short size)
{
    ns_node *node = ns_node_find_first_element(doc, tag);
    if (!node) return false;
    char *text = ns_node_collect_text(node);
    if (!text) return false;
    TextFont(21); /* Helvetica */
    TextSize(size);
    short n = (short)strlen(text);
    MoveTo((WIDTH - TextWidth(text, 0, n)) / 2, y);
    DrawText(text, 0, n);
    g_free(text);
    return n > 0 && QDError() == noErr;
}

/* SDL and gfx share native-endian ARGB pixels. Copy only visible bytes
 * into the QuickDraw pixmap, whose rows may have additional padding. */
static bool render(GWorldPtr world, ns_node *doc)
{
    SDL_Surface *pixels = SDL_CreateRGBSurfaceWithFormat(
        0, WIDTH, HEIGHT, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!pixels) return false;
    gfx_surface_t *s = gfx_image_surface_create_for_data(
        pixels->pixels, GFX_FORMAT_ARGB32, WIDTH, HEIGHT, pixels->pitch);
    gfx_t *g = gfx_create(s);
    gfx_set_source_rgb(g, .055, .105, .21);
    gfx_paint(g);
    gfx_set_source_rgb(g, .22, .79, .83);
    for (int i = 0; i < 16; ++i) {
        double a = i * 0.392699081698724;
        double r = i % 2 ? 12 : i % 4 ? 26 : 42;
        double x = WIDTH / 2 + r * cos(a), y = 72 + r * sin(a);
        if (i) gfx_line_to(g, x, y);
        else gfx_move_to(g, x, y);
    }
    gfx_close_path(g);
    gfx_fill(g);
    gfx_surface_flush(s);
    PixMapHandle pm = GetGWorldPixMap(world);
    bool ok = !gfx_status(g) && !gfx_surface_status(s) && LockPixels(pm);
    if (ok) {
        Ptr dst = GetPixBaseAddr(pm);
        int stride = (**pm).rowBytes & 0x3fff;
        ok = dst && stride >= WIDTH * 4 &&
            ((Uint32 *)pixels->pixels)[0] !=
            ((Uint32 *)pixels->pixels)[72 * pixels->pitch / 4 + WIDTH / 2];
        if (ok)
            for (int i = 0; i < HEIGHT; ++i)
                memcpy(dst + i * stride, (Uint8 *)pixels->pixels + i * pixels->pitch, WIDTH * 4);
        UnlockPixels(pm);
    }
    gfx_destroy(g);
    gfx_surface_destroy(s);
    SDL_FreeSurface(pixels);
    if (!ok) return false;
    GWorldPtr old;
    GDHandle device;
    GetGWorld(&old, &device);
    SetGWorld(world, NULL);
    ForeColor(whiteColor);
    BackColor(blackColor);
    TextMode(srcOr);
    ok = label(doc, "h1", 160, 36) && label(doc, "p", 193, 18) &&
         label(doc, "small", 247, 12);
    SetGWorld(old, device);
    return ok;
}

static int run(void)
{
    if (!weststar_html_probe()) return 1;
    ns_node *doc = ns_html_parse(page, -1);
    if (!doc) return 2;
    if (!weststar_js_probe(doc)) { ns_node_free(doc); return 8; }
    Rect bounds = {0, 0, HEIGHT, WIDTH};
    GWorldPtr world = NULL;
    int status = 3;
    if (NewGWorld(&world, 32, &bounds, NULL, NULL, 0) != noErr) goto done;
    if (!render(world, doc)) { status = 4; goto done; }
    Rect frame = bounds;
    OffsetRect(&frame, 54, 64);
    WindowPtr w = NewCWindow(NULL, &frame, "\pWeststar - platform test", true,
                             documentProc, (WindowPtr)-1, true, 0);
    if (!w) { status = 5; goto done; }
    SetPort(w);
    bool running = true;
#ifdef WESTSTAR_AUTOTEST
    unsigned long start = TickCount();
#endif
    while (running) {
        EventRecord e;
        if (WaitNextEvent(everyEvent, &e, 6, NULL)) {
            if (e.what == updateEvt && (WindowPtr)e.message == w) {
                BeginUpdate(w);
                CopyBits(&((GrafPtr)world)->portBits, &w->portBits,
                         &bounds, &bounds, srcCopy, NULL);
                status = QDError() == noErr ? 0 : 7;
                EndUpdate(w);
            } else if (e.what == mouseDown) {
                WindowPtr hit;
                short part = FindWindow(e.where, &hit);
                if (hit == w && part == inGoAway && TrackGoAway(w, e.where)) running = false;
                if (hit == w && part == inDrag) DragWindow(w, e.where, &qd.screenBits.bounds);
            } else if (e.what == keyDown && (e.modifiers & cmdKey) &&
                       (e.message & charCodeMask) == 'q') running = false;
        }
#ifdef WESTSTAR_AUTOTEST
        if ((unsigned long)(TickCount() - start) > 900) break;
#endif
    }
    DisposeWindow(w);
done:
    if (world) DisposeGWorld(world);
    ns_node_free(doc);
    return status;
}

int main(void)
{
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    InitCursor();
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "dummy");
    int status = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) ? 6 : run();
    SDL_Quit();
#ifdef WESTSTAR_AUTOTEST
    short ref;
    if (Create("\pprobe.status", 0, 'WStr', 'TEXT') == noErr &&
        FSOpen("\pprobe.status", 0, &ref) == noErr) {
        char result[] = { '0' + status, '\n' };
        long len = sizeof result;
        FSWrite(ref, &len, result);
        FSClose(ref);
    }
#endif
    return status;
}
