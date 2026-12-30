/* Mac Event Manager to SDL2 input and window events.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "video.h"
#include "events/scancodes_darwin.h"

/* MacRoman bytes 0x80 through 0xff in UTF-8. */
static const char *const roman[] = {
    "Ä", "Å", "Ç", "É", "Ñ", "Ö", "Ü", "á",
    "à", "â", "ä", "ã", "å", "ç", "é", "è",
    "ê", "ë", "í", "ì", "î", "ï", "ñ", "ó",
    "ò", "ô", "ö", "õ", "ú", "ù", "û", "ü",
    "†", "°", "¢", "£", "§", "•", "¶", "ß",
    "®", "©", "™", "´", "¨", "≠", "Æ", "Ø",
    "∞", "±", "≤", "≥", "¥", "µ", "∂", "∑",
    "∏", "π", "∫", "ª", "º", "Ω", "æ", "ø",
    "¿", "¡", "¬", "√", "ƒ", "≈", "∆", "«",
    "»", "…", " ", "À", "Ã", "Õ", "Œ", "œ",
    "–", "—", "“", "”", "‘", "’", "÷", "◊",
    "ÿ", "Ÿ", "⁄", "€", "‹", "›", "ﬁ", "ﬂ",
    "‡", "·", "‚", "„", "‰", "Â", "Ê", "Á",
    "Ë", "È", "Í", "Î", "Ï", "Ì", "Ó", "Ô",
    "", "Ò", "Ú", "Û", "Ù", "ı", "ˆ", "˜",
    "¯", "˘", "˙", "˚", "¸", "˝", "˛", "ˇ",
};

void classic_title(Str255 title, const char *utf8)
{
    title[0] = 0;
    while (utf8 && *utf8 && title[0] < 255) {
        unsigned char c = *utf8;
        if (c < 128) {
            ++utf8;
        } else {
            c = '?';
            for (size_t i = 0; i < SDL_arraysize(roman); ++i) {
                if (!SDL_strncmp(utf8, roman[i], SDL_strlen(roman[i]))) {
                    c = i + 128;
                    break;
                }
            }
            ++utf8;
            while ((*utf8 & 0xc0) == 0x80) ++utf8;
        }
        title[++title[0]] = c;
    }
}

static SDL_Window *lookup(_THIS, WindowPtr native)
{
    for (SDL_Window *w = _this->windows; w; w = w->next) {
        ClassicWindow *data = w->driverdata;
        if (data && data->window == native) return w;
    }
    return NULL;
}

static void modifiers(unsigned short flags)
{
    SDL_Keymod mod = KMOD_NONE;
    if (flags & cmdKey) mod |= KMOD_LGUI;
    if (flags & (ControlKey | rightControlKey)) mod |= KMOD_LCTRL;
    if (flags & (optionKey | rightOptionKey)) mod |= KMOD_LALT;
    if (flags & (shiftKey | rightShiftKey)) mod |= KMOD_LSHIFT;
    if (flags & alphaLock) mod |= KMOD_CAPS;
    SDL_SetModState(mod);
}

static void keyboard(EventRecord *e)
{
    SDL_Window *w = SDL_GetKeyboardFocus();
    unsigned code = (e->message & keyCodeMask) >> 8;
    if (!w || code >= SDL_arraysize(darwin_scancode_table)) return;
    SDL_Scancode key = darwin_scancode_table[code];
    if (e->what == keyUp) {
        SDL_SendKeyboardKey(SDL_RELEASED, key);
        return;
    }
    /* Option-arrows scroll the object under the pointer. */
    if ((SDL_GetModState() & KMOD_ALT) &&
        (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_DOWN)) {
        SDL_SendMouseWheel(w, 0, 0, key == SDL_SCANCODE_UP ? 1 : -1, SDL_MOUSEWHEEL_NORMAL);
        return;
    }
    SDL_SendKeyboardKey(SDL_PRESSED, key);
    if (SDL_GetModState() & (KMOD_CTRL | KMOD_GUI)) return;
    unsigned char c = e->message & charCodeMask;
    char ascii[] = { c, 0 };
    SDL_SendKeyboardText(c < 128 ? ascii : roman[c - 128]);
}

static void move_pointer(SDL_Window *w, Point point)
{
    ClassicWindow *data = w->driverdata;
    SetPort(data->window);
    GlobalToLocal(&point);
    SDL_SendMouseMotion(w, 0, 0, point.h, point.v);
}

static void release_button(SDL_Window *w)
{
    ClassicWindow *data = w->driverdata;
    if (data->button) {
        SDL_SendMouseButton(w, 0, SDL_RELEASED, data->button);
        data->button = 0;
    }
}

static void click(_THIS, EventRecord *e)
{
    WindowPtr hit;
    short part = FindWindow(e->where, &hit);
    if (part == inSysWindow) {
        SystemClick(e, hit);
        return;
    }
    SDL_Window *w = lookup(_this, hit);
    if (!w) return;
    ClassicWindow *data = w->driverdata;
    SetPort(hit);
    if (part == inGoAway && TrackGoAway(hit, e->where)) {
        SDL_SendWindowEvent(w, SDL_WINDOWEVENT_CLOSE, 0, 0);
    } else if (part == inDrag) {
        DragWindow(hit, e->where, &qd.screenBits.bounds);
        Point origin = { 0, 0 };
        LocalToGlobal(&origin);
        SDL_SendWindowEvent(w, SDL_WINDOWEVENT_MOVED, origin.h, origin.v);
    } else if (part == inGrow) {
        Rect limits = { SDL_max(120, w->min_h), SDL_max(160, w->min_w),
                        qd.screenBits.bounds.bottom, qd.screenBits.bounds.right };
        long size = GrowWindow(hit, e->where, &limits);
        if (size) {
            SizeWindow(hit, size & 0xffff, size >> 16, true);
            SDL_SendWindowEvent(w, SDL_WINDOWEVENT_RESIZED, size & 0xffff, size >> 16);
        }
    } else if (part == inContent) {
        if (FrontWindow() != hit) {
            SelectWindow(hit);
            return;
        }
        move_pointer(w, e->where);
        data->button = (SDL_GetModState() & KMOD_CTRL) ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
        SDL_SendMouseButton(w, 0, SDL_PRESSED, data->button);
    }
}

void classic_pump_events(_THIS)
{
    /* Bound the work even with continuous key repeats or repaints. */
    for (int i = 0; i < 32; ++i) {
        EventRecord e;
        Boolean got = WaitNextEvent(everyEvent, &e, 0, NULL);
        modifiers(e.modifiers);
        if (!got || e.what == mouseUp) {
            SDL_Window *w = SDL_GetKeyboardFocus();
            if (w) {
                move_pointer(w, e.where);
                if (e.what == mouseUp || (e.modifiers & btnState)) release_button(w);
            }
            if (!got) break;
        } else if (e.what == mouseDown) {
            click(_this, &e);
        } else if (e.what == keyDown || e.what == autoKey || e.what == keyUp) {
            keyboard(&e);
        } else if (e.what == updateEvt || e.what == activateEvt) {
            WindowPtr native = (WindowPtr)e.message;
            SDL_Window *w = lookup(_this, native);
            if (!w) continue;
            if (e.what == updateEvt) {
                SDL_Rect all = { 0, 0, w->w, w->h };
                BeginUpdate(native);
                classic_present(_this, w, &all, 1);
                EndUpdate(native);
                SDL_SendWindowEvent(w, SDL_WINDOWEVENT_EXPOSED, 0, 0);
            } else if (e.modifiers & activeFlag) {
                SDL_SetKeyboardFocus(w);
            } else {
                release_button(w);
                if (SDL_GetKeyboardFocus() == w) SDL_SetKeyboardFocus(NULL);
                if (SDL_GetMouseFocus() == w) SDL_SetMouseFocus(NULL);
            }
        }
    }
}
