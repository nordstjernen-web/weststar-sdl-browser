/* Weststar Classic. Toolbox events and QuickDraw stay on the main thread.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <Multiverse.h>
#include "page.h"
#include "weststar_net.h"
#include <stdio.h>
#include <string.h>

#ifndef WESTSTAR_HOME
#define WESTSTAR_HOME "http://info.cern.ch/hypertext/WWW/TheProject.html"
#endif

enum { BAR = 34, FOOT = 20, TOTAL = BAR + HEIGHT + FOOT };
static Reader reader;
static char address[URL_CAP] = WESTSTAR_HOME;
static char status[144];
static bool editing, selected, busy;
static GWorldPtr world;
static WindowPtr window;
static Rect bounds = {0, 0, TOTAL, WIDTH};
static Rect content = {BAR, 0, BAR + HEIGHT, WIDTH};
static Rect field = {5, 99, BAR - 5, WIDTH - 8};
static int bytes, position, maximum;
static bool draw_error, frame_visible;

static void colour(unsigned short red, unsigned short green, unsigned short blue)
{
    RGBColor c = {red * 257, green * 257, blue * 257};
    RGBForeColor(&c);
}

static void text(int x, int y, const char *s)
{
    MoveTo(x, y);
    DrawText((Ptr)s, 0, strlen(s));
}

static void display(void)
{
    SetPort(window);
    BackColor(whiteColor);
    ForeColor(blackColor);
    CopyBits(&((GrafPtr)world)->portBits, &window->portBits,
             &bounds, &bounds, srcCopy, NULL);
    if (QDError()) { draw_error = true; frame_visible = false; }
}

static void redraw(bool new_frame)
{
    if (new_frame) {
        frame_visible = false;
        PixMapHandle pm = GetGWorldPixMap(world);
        if (!LockPixels(pm)) { draw_error = true; return; }
        int stride = (**pm).rowBytes & 0x3fff;
        Ptr dst = GetPixBaseAddr(pm);
        if (!dst || stride < WIDTH * 4) draw_error = true;
        else {
            frame_visible = true;
            for (int y = 0; y < HEIGHT; ++y)
                memcpy(dst + (y + BAR) * stride,
                       (Uint8 *)reader.frame->pixels + y * reader.frame->pitch, WIDTH * 4);
        }
        UnlockPixels(pm);
    }
    GWorldPtr old;
    GDHandle device;
    GetGWorld(&old, &device);
    SetGWorld(world, NULL);
    Rect top = {0, 0, BAR, WIDTH}, bottom = {BAR + HEIGHT, 0, TOTAL, WIDTH};
    colour(220, 224, 230);
    PaintRect(&top);
    PaintRect(&bottom);
    TextFont(3);
    TextSize(12);
    TextMode(srcOr);
    colour(18, 36, 63);
    text(8, 21, "Back");
    text(49, 21, "Reload");
    colour(255, 255, 255);
    PaintRect(&field);
    if (editing) colour(36, 92, 180);
    else colour(130, 138, 150);
    FrameRect(&field);
    const char *s = address;
    size_t n = strlen(s);
    while (n && TextWidth((Ptr)s, 0, n) > WIDTH - 124) {
        if (editing) ++s;
        --n;
    }
    colour(20, 30, 40);
    MoveTo(105, 21);
    DrawText((Ptr)s, 0, n);
    if (editing && selected) {
        Rect mark = {8, 104, 25, 106 + TextWidth((Ptr)s, 0, n)};
        InvertRect(&mark);
    } else if (editing) {
        MoveTo(106 + TextWidth((Ptr)s, 0, n), 9);
        Line(0, 15);
    }
    TextSize(10);
    text(8, TOTAL - 6, status);
    if (maximum > 0) {
        Rect track = {TOTAL - 13, WIDTH - 106, TOTAL - 7, WIDTH - 8};
        colour(164, 173, 188);
        PaintRect(&track);
        track.left += (int)(74.0 * position / maximum);
        track.right = track.left + 24;
        colour(44, 74, 119);
        PaintRect(&track);
    }
    if (!bytes) {
        colour(255, 255, 255);
        PaintRect(&content);
        colour(40, 65, 105);
        TextSize(14);
        text(24, BAR + 50, busy ? "Loading page..." : "Command-L to open an HTTP address");
    }
    SetGWorld(old, device);
    display();
}

static void submit(int op)
{
    if (busy) return;
    editing = selected = false;
    if (op == LOAD) strcpy(reader.request, address);
    busy = true;
    strcpy(status, op == SCROLL ? "Scrolling..." : "Loading...");
    SDL_AtomicSet(&reader.command, op);
    redraw(false);
}

static void finish(void)
{
    busy = false;
    bytes = reader.loaded;
    position = reader.scroll;
    maximum = reader.limit;
    if (bytes) strcpy(address, reader.url);
    if (*reader.message) strcpy(status, reader.message);
    else snprintf(status, sizeof status, "HTTP  /  %d bytes     %s", bytes,
                  maximum ? "Up and Down to scroll" : "");
    redraw(reader.painted);
}

static void scroll(int delta)
{
    if (!bytes || busy) return;
    reader.delta = delta;
    submit(SCROLL);
}

static void focus(void)
{
    selected = editing = true;
    redraw(false);
}

static void key(EventRecord *e)
{
    unsigned c = e->message & charCodeMask, code = (e->message >> 8) & 127;
    if (e->modifiers & cmdKey) {
        if (c == 'l' || (editing && c == 'a')) focus();
        else if (c == 'r' && bytes) { strcpy(address, reader.url); submit(LOAD); }
        else if (c == '[') submit(BACK);
    } else if (editing) {
        if (c == 27) {
            if (bytes) strcpy(address, reader.url);
            editing = selected = false;
        } else if (c == 13 || c == 3) { submit(LOAD); return; }
        else if (c == 8 || (c >= 32 && c <= 126)) {
            if (selected) *address = 0;
            selected = false;
            size_t n = strlen(address);
            if (c == 8) { if (n) address[n-1] = 0; }
            else if (n + 1 < sizeof address) { address[n] = c; address[n+1] = 0; }
        }
        redraw(false);
    } else if (code == 125) scroll(40);
    else if (code == 126) scroll(-40);
    else if (code == 121 || c == ' ') scroll(HEIGHT - 32);
    else if (code == 116) scroll(32 - HEIGHT);
    else if (code == 115) scroll(-maximum);
    else if (code == 119) scroll(maximum);
    else if (c == 8) submit(BACK);
}

static void click(Point pt)
{
    GlobalToLocal(&pt);
    if (PtInRect(pt, &field)) focus();
    else if (pt.v < BAR && pt.h < 46) submit(BACK);
    else if (pt.v < BAR && pt.h < 99) {
        if (bytes) strcpy(address, reader.url);
        submit(LOAD);
    } else if (bytes && frame_visible && PtInRect(pt, &content)) {
        reader.x = pt.h;
        reader.y = pt.v - BAR;
        submit(FOLLOW);
    }
}

#ifdef WESTSTAR_AUTOTEST
extern int weststar_thread_probe(void);
static int test_result(void)
{
    if (draw_error) return 16;
    if (reader.error || !bytes) return 17;
    /* Require dark pixels from the heading or body, even on off-white pages. */
    int ink = 0;
    for (int y = 0; y < HEIGHT; ++y) {
        Uint32 *row = (Uint32 *)((Uint8 *)reader.frame->pixels + y * reader.frame->pitch);
        for (int x = 0; x < WIDTH; ++x)
            if ((row[x] & 0x00ff0000) < 0x00800000) ++ink;
    }
    return ink > 128 ? 0 : 18;
}
#endif

static int browse(void)
{
    SDL_Thread *worker = SDL_CreateThreadWithStackSize(page_worker, "Weststar", 2 * 1024 * 1024,
                                                        &reader);
    if (!worker) return 15;
    bool quit = false;
#ifdef WESTSTAR_AUTOTEST
    Uint32 settled = 0;
#endif
    submit(LOAD);
    while (!quit || busy) {
        SDL_Delay(0);
        if (busy && SDL_AtomicGet(&reader.command) == IDLE) {
            finish();
#ifdef WESTSTAR_AUTOTEST
            settled = TickCount();
#endif
        }
#ifdef WESTSTAR_AUTOTEST
        if (!busy && (Uint32)(TickCount() - settled) > 5400) break;
#endif
        EventRecord e;
        if (!WaitNextEvent(everyEvent, &e, busy ? 1 : 4, NULL)) continue;
        SetPort(window);
        if (e.what == updateEvt && (WindowPtr)e.message == window) {
            BeginUpdate(window);
            display();
            EndUpdate(window);
        } else if (e.what == mouseDown) {
            WindowPtr hit;
            short part = FindWindow(e.where, &hit);
            if (hit != window) continue;
            if (part == inGoAway && TrackGoAway(window, e.where)) quit = true;
            if (part == inDrag) DragWindow(window, e.where, &qd.screenBits.bounds);
            if (part == inContent) {
                if (FrontWindow() != window) SelectWindow(window);
                else if (!busy) click(e.where);
            }
        } else if (e.what == keyDown || e.what == autoKey) {
            if ((e.modifiers & cmdKey) && (e.message & charCodeMask) == 'q') quit = true;
            else if (!busy) key(&e);
        }
    }
    SDL_AtomicSet(&reader.command, STOP);
    SDL_WaitThread(worker, NULL);
#ifdef WESTSTAR_AUTOTEST
    return test_result();
#else
    return draw_error ? 16 : 0;
#endif
}

static int run(void)
{
#ifdef WESTSTAR_AUTOTEST
    if (!weststar_thread_probe()) return 10;
#endif
    if (ws_net_init()) return 11;
    int code = 12;
    reader.frame = SDL_CreateRGBSurfaceWithFormat(0, WIDTH, HEIGHT, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!reader.frame) goto cleanup;
    code = 13;
    if (NewGWorld(&world, 32, &bounds, NULL, NULL, 0) != noErr) goto cleanup;
    Rect frame = bounds;
    OffsetRect(&frame, 23, 51);
    code = 14;
    window = NewCWindow(NULL, &frame, "\pWeststar", true, documentProc,
                        (WindowPtr)-1, true, 0);
    if (!window) goto cleanup;
    SetPort(window);
    code = browse();
    DisposeWindow(window);
cleanup:
    if (world) DisposeGWorld(world);
    SDL_FreeSurface(reader.frame);
    ws_net_quit();
    return code;
}

int main(void)
{
    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    InitCursor();
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_VIDEODRIVER, "dummy");
    int code = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) ? 9 : run();
    SDL_Quit();
#ifdef WESTSTAR_AUTOTEST
    short ref;
    if (Create("\pprobe.status", 0, 'WStr', 'TEXT') == noErr &&
        FSOpen("\pprobe.status", 0, &ref) == noErr) {
        char result[16];
        long len = snprintf(result, sizeof result, "%d\n", code);
        FSWrite(ref, &len, result);
        FSClose(ref);
    }
#endif
    return code;
}
