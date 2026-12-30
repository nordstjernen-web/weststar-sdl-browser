/* QuickDraw video driver for Weststar's SDL2 software renderer.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "video.h"

static int init_video(_THIS)
{
    Rect screen = qd.screenBits.bounds;
    SDL_DisplayMode mode = {
        SDL_PIXELFORMAT_RGB888, screen.right - screen.left,
        screen.bottom - screen.top, 60, NULL
    };
    if (SDL_AddBasicVideoDisplay(&mode) < 0) return -1;
    SDL_AddDisplayMode(&_this->displays[0], &mode);
    SetEventMask(everyEvent);
    return 0;
}

static void quit_video(_THIS)
{
    (void)_this;
}

static int usable_bounds(_THIS, SDL_VideoDisplay *display, SDL_Rect *area)
{
    (void)_this;
    area->x = 0;
    area->y = GetMBarHeight();
    area->w = display->desktop_mode.w;
    area->h = display->desktop_mode.h - area->y;
    return 0;
}

static void keep_title_visible(SDL_Window *w)
{
    int top = GetMBarHeight() + ((w->flags & SDL_WINDOW_BORDERLESS) ? 0 : 24);
    w->windowed.y = w->y = SDL_max(top, w->y);
    w->windowed.x = w->x = SDL_max(0, w->x);
}

static int create_window(_THIS, SDL_Window *w)
{
    (void)_this;
    ClassicWindow *data = SDL_calloc(1, sizeof(*data));
    if (!data) return SDL_OutOfMemory();
    keep_title_visible(w);
    Rect frame = { w->y, w->x, w->y + w->h, w->x + w->w };
    short style = (w->flags & SDL_WINDOW_BORDERLESS) ? plainDBox :
                  (w->flags & SDL_WINDOW_RESIZABLE) ? documentProc : noGrowDocProc;
    const unsigned char empty[] = { 0 };
    data->window = NewCWindow(NULL, &frame, empty, false, style, (WindowPtr)-1, true, 0);
    if (!data->window) {
        SDL_free(data);
        return SDL_SetError("NewCWindow failed");
    }
    w->driverdata = data;
    return 0;
}

static void set_title(_THIS, SDL_Window *w)
{
    (void)_this;
    ClassicWindow *data = w->driverdata;
    Str255 title;
    classic_title(title, w->title);
    SetWTitle(data->window, title);
}

static void set_position(_THIS, SDL_Window *w)
{
    (void)_this;
    ClassicWindow *data = w->driverdata;
    keep_title_visible(w);
    MoveWindow(data->window, w->x, w->y, false);
}

static void set_size(_THIS, SDL_Window *w)
{
    (void)_this;
    ClassicWindow *data = w->driverdata;
    SizeWindow(data->window, w->w, w->h, true);
}

static void show_window(_THIS, SDL_Window *w)
{
    (void)_this;
    ClassicWindow *data = w->driverdata;
    ShowWindow(data->window);
    SelectWindow(data->window);
    SDL_SetKeyboardFocus(w);
}

static void hide_window(_THIS, SDL_Window *w)
{
    (void)_this;
    ClassicWindow *data = w->driverdata;
    HideWindow(data->window);
    if (SDL_GetMouseFocus() == w) SDL_SetMouseFocus(NULL);
    if (SDL_GetKeyboardFocus() == w) SDL_SetKeyboardFocus(NULL);
}

static void destroy_framebuffer(_THIS, SDL_Window *w)
{
    (void)_this;
    ClassicWindow *data = w->driverdata;
    if (data && data->world) {
        UnlockPixels(GetGWorldPixMap(data->world));
        DisposeGWorld(data->world);
        data->world = NULL;
    }
}

static void destroy_window(_THIS, SDL_Window *w)
{
    ClassicWindow *data = w->driverdata;
    if (!data) return;
    destroy_framebuffer(_this, w);
    DisposeWindow(data->window);
    SDL_free(data);
    w->driverdata = NULL;
}

static int create_framebuffer(_THIS, SDL_Window *w, Uint32 *format, void **pixels, int *pitch)
{
    ClassicWindow *data = w->driverdata;
    Rect bounds = { 0, 0, w->h, w->w };
    GWorldPtr world;
    destroy_framebuffer(_this, w);
    if (NewGWorld(&world, 32, &bounds, NULL, NULL, 0) != noErr)
        return SDL_SetError("NewGWorld failed");

    /* Keep the storage in place until SDL releases the surface or resizes. */
    PixMapHandle map = GetGWorldPixMap(world);
    if (!LockPixels(map)) {
        DisposeGWorld(world);
        return SDL_SetError("LockPixels failed");
    }
    data->world = world;
    *format = SDL_PIXELFORMAT_RGB888;
    *pixels = GetPixBaseAddr(map);
    *pitch = (**map).rowBytes & 0x3fff;
    if (!*pixels || *pitch < w->w * 4) {
        destroy_framebuffer(_this, w);
        return SDL_SetError("Invalid QuickDraw pixel buffer");
    }
    SDL_memset(*pixels, 0, *pitch * w->h);
    return 0;
}

int classic_present(_THIS, SDL_Window *w, const SDL_Rect *rects, int count)
{
    (void)_this;
    ClassicWindow *data = w->driverdata;
    SDL_Rect bounds = { 0, 0, w->w, w->h };
    if (!data->world || !w->surface_valid) return 0;
    SetPort(data->window);
    BackColor(whiteColor);
    ForeColor(blackColor);
    for (int i = 0; i < count; ++i) {
        SDL_Rect r;
        if (!SDL_IntersectRect(&bounds, &rects[i], &r)) continue;
        Rect area = { r.y, r.x, r.y + r.h, r.x + r.w };
        CopyBits(&((GrafPtr)data->world)->portBits, &data->window->portBits,
                 &area, &area, srcCopy, NULL);
        if (QDError()) return SDL_SetError("QuickDraw CopyBits failed");
    }
    return 0;
}

static void free_device(_THIS)
{
    SDL_free(_this);
}

static SDL_VideoDevice *create_device(void)
{
    SDL_VideoDevice *device = SDL_calloc(1, sizeof(*device));
    if (!device) {
        SDL_OutOfMemory();
        return NULL;
    }
    device->checked_texture_framebuffer = SDL_TRUE;
    device->VideoInit = init_video;
    device->VideoQuit = quit_video;
    device->GetDisplayUsableBounds = usable_bounds;
    device->CreateSDLWindow = create_window;
    device->DestroyWindow = destroy_window;
    device->SetWindowTitle = set_title;
    device->SetWindowPosition = set_position;
    device->SetWindowSize = set_size;
    device->ShowWindow = show_window;
    device->RaiseWindow = show_window;
    device->HideWindow = hide_window;
    device->CreateWindowFramebuffer = create_framebuffer;
    device->UpdateWindowFramebuffer = classic_present;
    device->DestroyWindowFramebuffer = destroy_framebuffer;
    device->PumpEvents = classic_pump_events;
    device->free = free_device;
    return device;
}

VideoBootStrap CLASSIC_bootstrap = {
    "classic", "Classic Mac OS QuickDraw", create_device, NULL
};
