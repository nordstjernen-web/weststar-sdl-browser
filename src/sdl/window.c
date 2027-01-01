/* Weststar SDL Browser — the browser application: SDL windows, each with chrome and one page.
 * The chrome (toolbar, address bar, find bar, menus, status bubble) is built with Nuklear
 * every turn of the loop that brought input or a state change; the page is an NsPageView.
 * Copyright 2026 Andreas Røsdal
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "window.h"
#include "plat/ns_plat.h"
#include "plat/ns_env.h"
#include "plat/ns_fs.h"

#include "crashmark.h"
#include "guitest.h"
#include "icons.h"
#include "mainloop.h"
#include "nkui.h"
#include "pageview.h"
#include "ui.h"
#include "keys.h"

#include "audio/audio.h"
#include "bookmarks.h"
#include "brand.h"
#include "config.h"
#include "css.h"
#include "download_name.h"
#include "history.h"
#include "i18n.h"
#include "net.h"
#include "security.h"
#include "version.h"

#include "plat/ns_sdl.h"
#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <math.h>
#include <string.h>
#ifdef G_OS_WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

/* Chrome geometry, in UI units. */
#define TB_H          40.0f
#define TB_ROW        28.0f
#define TB_BUTTON     30.0f
#define FIND_W        420.0f
#define FIND_H        40.0f
#define MENU_W        250.0f
#define MENU_ROW      26.0f
#define STATUS_H      22.0f
#define NOTICE_H      30.0f
#define NOTICE_TOP    8.0f
#define NS_CRASH_NOTE_SECONDS 15
#define ADDRESS_MAX   8192
#define FIND_MAX      512
#define MENU_BOOKMARKS 10

typedef enum {
    MENU_NONE,
    MENU_APP,
    MENU_CONTEXT,
} MenuKind;

typedef enum {
    ACT_NONE = 0,
    ACT_BACK, ACT_FORWARD, ACT_RELOAD, ACT_STOP, ACT_HOME,
    ACT_NEW_WINDOW, ACT_CLOSE_WINDOW, ACT_QUIT,
    ACT_FIND, ACT_FIND_NEXT, ACT_FIND_PREV,
    ACT_ZOOM_IN, ACT_ZOOM_OUT, ACT_ZOOM_RESET,
    ACT_SAVE_PAGE, ACT_SAVE_IMAGE,
    ACT_BOOKMARK, ACT_HISTORY, ACT_SETTINGS, ACT_ABOUT,
    ACT_FULLSCREEN, ACT_FOCUS_ADDRESS,
    ACT_OPEN_LINK, ACT_COPY_LINK, ACT_COPY, ACT_SELECT_ALL, ACT_COPY_URL,
    ACT_PRINT, ACT_DEVTOOLS,
    ACT_OPEN_BOOKMARK,        /* + index */
} Action;

typedef struct NsWindow NsWindow;

typedef struct {
    GList        *windows;
    ns_bookmarks *bookmarks;
    char         *home_url;
    gboolean      private_mode;
    int           init_w, init_h;
} App;

struct NsWindow {
    SDL_Window    *win;
    SDL_WindowID   id;
    SDL_Renderer  *ren;
    NsPageView    *view;
    NsNk          *nk;
    gboolean       private_mode;
    gboolean       chromeless_mode;

    int            px_w, px_h;       /* window in pixels */
    double         ui_scale;         /* pixels per UI unit */
    double         density;          /* pixels per window coordinate */

    gboolean       nk_open;          /* nk_input_begin called this turn */
    gboolean       nk_had_press;     /* a key or button went down this frame */
    gboolean       chrome_dirty;     /* rebuild the chrome this turn */
    gboolean       needs_present;

    char           address[ADDRESS_MAX];
    int            address_len;
    struct nk_rect address_rect;     /* UI units, from the last frame */
    gboolean       address_active;
    gboolean       address_focus_request;
    gboolean       address_unfocus_request;

    gboolean       find_open;
    char           find[FIND_MAX];
    int            find_len;
    char           find_last[FIND_MAX];
    gboolean       find_active;
    gboolean       find_focus_request;
    char           find_label[64];

    MenuKind       menu;
    float          menu_x, menu_y;   /* UI units */
    struct nk_rect menu_rect;
    char          *ctx_link;
    gboolean       ctx_selection;

    char          *status;           /* transient status, e.g. a hovered link */
    char          *status_note;      /* "Done", "Saved to ..." */
    guint          note_timer;
    char          *page_notice;      /* over the top of the page, e.g. after a crash */
    guint          page_notice_timer;
    gboolean       loading;
    gboolean       page_focus_wanted;

    SDL_Cursor    *cursor;
    char          *cursor_name;

    char          *preedit;          /* composed in the address or find field */
    int            preedit_caret;    /* in characters, -1 for its end */
    struct nk_rect edit_caret;       /* that field's caret, UI units */
    SDL_Rect       text_area;        /* as last given to SDL */
    gboolean       text_secret;

    GString       *drop_paths;
    gboolean       closing;
};

static App g_app;

static void build_chrome(NsWindow *w);

static void window_close(NsWindow *w);
static NsWindow *window_new(const char *url, gboolean private_mode, gboolean chromeless_mode);

void
ns_sdl_app_set_window_size(int width, int height)
{
    g_app.init_w = width;
    g_app.init_h = height;
}

static const char *
brand_versioned(void)
{
    static char brand[128];
    if (!brand[0])
        g_snprintf(brand, sizeof brand, "%s %s", ns_i18n(NS_BRAND_NAME),
                   NS_VERSION);
    return brand;
}

/* ---- small helpers ------------------------------------------------------- */

static void
mark_dirty(NsWindow *w)
{
    w->chrome_dirty = TRUE;
    ns_sdl_wake();
}

/* Starts text input afresh, which drops what an input method is composing.
 * SDL is told of a password field, so that no input method offers words. */
static void
restart_text_input(NsWindow *w)
{
    SDL_StopTextInput(w->win);
    ns_sdl_start_text_input(w->win, w->text_secret);
}

/* Before the focus or the caret moves: the text composed so far is left to
 * the page, or dropped from the address or find field. */
static void
end_composition(NsWindow *w)
{
    if (!w->preedit && !ns_page_view_composing(w->view))
        return;
    g_clear_pointer(&w->preedit, g_free);
    ns_page_view_end_composition(w->view);
    restart_text_input(w);
    mark_dirty(w);
}

static void
set_address(NsWindow *w, const char *text)
{
    g_strlcpy(w->address, text ? text : "", sizeof w->address);
    w->address_len = (int)strlen(w->address);
    mark_dirty(w);
}

/* The URL without any userinfo ("user:pass@"). */
static char *
address_display_url(const char *url)
{
    if (!url || !*url)
        return g_strdup("");
    const char *scheme_end = strstr(url, "://");
    if (!scheme_end)
        return g_strdup(url);
    const char *authority = scheme_end + 3;
    const char *authority_end = authority + strcspn(authority, "/?#");
    const char *at = NULL;
    for (const char *p = authority; p < authority_end; p++)
        if (*p == '@')
            at = p;
    if (!at)
        return g_strdup(url);
    return g_strdup_printf("%.*s%s", (int)(authority - url), url, at + 1);
}

/* Address-bar input as a URL: schemes kept, local paths mapped, searches, else https. */
static char *
normalize_url(const char *input)
{
    char *trimmed = g_strstrip(g_strdup(input ? input : ""));
    if (!*trimmed)
        return trimmed;
    if (g_str_has_prefix(trimmed, "about:") || g_str_has_prefix(trimmed, "file:") ||
        g_str_has_prefix(trimmed, "data:") ||
        g_str_has_prefix(trimmed, "view-source:") || strstr(trimmed, "://"))
        return trimmed;
    char *local = ns_url_from_local_path(trimmed);
    if (local) {
        g_free(trimmed);
        return local;
    }
    if (ns_address_is_search(trimmed)) {
        char *out = ns_search_url_for(trimmed);
        g_free(trimmed);
        return out;
    }
    char *out = g_strconcat("https://", trimmed, NULL);
    g_free(trimmed);
    return out;
}

static void
window_load(NsWindow *w, const char *input)
{
    char *url = normalize_url(input);
    if (*url) {
        set_address(w, url);
        ns_page_view_load(w->view, url);
    }
    g_free(url);
}

static void
update_title(NsWindow *w)
{
    const char *title = ns_page_view_title(w->view);
    const char *brand = brand_versioned();
    char *t = title && *title ? g_strdup_printf("%s — %s%s", title, brand,
                                                w->private_mode ? " (Private)" : "")
                              : g_strdup_printf("%s%s", brand,
                                                w->private_mode ? " (Private)" : "");
    SDL_SetWindowTitle(w->win, t);
    g_free(t);
}

static gboolean
note_expire(gpointer data)
{
    NsWindow *w = data;
    w->note_timer = 0;
    g_clear_pointer(&w->status_note, g_free);
    mark_dirty(w);
    return NS_SOURCE_REMOVE;
}

/* A status message that stays for a few seconds. */
static void
set_note(NsWindow *w, const char *text)
{
    g_free(w->status_note);
    w->status_note = text && *text ? g_strdup(text) : NULL;
    if (w->note_timer)
        ns_loop_source_remove(w->note_timer);
    w->note_timer = w->status_note ? ns_loop_timeout_add_seconds(NULL, 5, note_expire, w) : 0;
    mark_dirty(w);
}

static gboolean
page_notice_expire(gpointer data)
{
    NsWindow *w = data;
    w->page_notice_timer = 0;
    g_clear_pointer(&w->page_notice, g_free);
    mark_dirty(w);
    return NS_SOURCE_REMOVE;
}

/* A notice over the top of the page; page loads leave it in place. */
static void
show_page_notice(NsWindow *w, const char *text, guint seconds)
{
    g_free(w->page_notice);
    w->page_notice = g_strdup(text);
    if (w->page_notice_timer)
        ns_loop_source_remove(w->page_notice_timer);
    w->page_notice_timer = ns_loop_timeout_add_seconds(NULL, seconds,
                                                       page_notice_expire, w);
    mark_dirty(w);
}

static void
set_status(NsWindow *w, const char *text)
{
    if (g_strcmp0(w->status ? w->status : "", text ? text : "") == 0)
        return;
    g_free(w->status);
    w->status = text && *text ? g_strdup(text) : NULL;
    mark_dirty(w);
}

static SDL_SystemCursor
system_cursor_for(const char *css)
{
    static const struct { const char *name; SDL_SystemCursor cursor; } map[] = {
        { "pointer",       SDL_SYSTEM_CURSOR_POINTER },
        { "text",          SDL_SYSTEM_CURSOR_TEXT },
        { "vertical-text", SDL_SYSTEM_CURSOR_TEXT },
        { "wait",          SDL_SYSTEM_CURSOR_WAIT },
        { "progress",      SDL_SYSTEM_CURSOR_PROGRESS },
        { "crosshair",     SDL_SYSTEM_CURSOR_CROSSHAIR },
        { "cell",          SDL_SYSTEM_CURSOR_CROSSHAIR },
        { "move",          SDL_SYSTEM_CURSOR_MOVE },
        { "all-scroll",    SDL_SYSTEM_CURSOR_MOVE },
        { "grab",          SDL_SYSTEM_CURSOR_MOVE },
        { "grabbing",      SDL_SYSTEM_CURSOR_MOVE },
        { "not-allowed",   SDL_SYSTEM_CURSOR_NOT_ALLOWED },
        { "no-drop",       SDL_SYSTEM_CURSOR_NOT_ALLOWED },
        { "ew-resize",     SDL_SYSTEM_CURSOR_EW_RESIZE },
        { "col-resize",    SDL_SYSTEM_CURSOR_EW_RESIZE },
        { "e-resize",      SDL_SYSTEM_CURSOR_E_RESIZE },
        { "w-resize",      SDL_SYSTEM_CURSOR_W_RESIZE },
        { "ns-resize",     SDL_SYSTEM_CURSOR_NS_RESIZE },
        { "row-resize",    SDL_SYSTEM_CURSOR_NS_RESIZE },
        { "n-resize",      SDL_SYSTEM_CURSOR_N_RESIZE },
        { "s-resize",      SDL_SYSTEM_CURSOR_S_RESIZE },
        { "nwse-resize",   SDL_SYSTEM_CURSOR_NWSE_RESIZE },
        { "nw-resize",     SDL_SYSTEM_CURSOR_NW_RESIZE },
        { "se-resize",     SDL_SYSTEM_CURSOR_SE_RESIZE },
        { "nesw-resize",   SDL_SYSTEM_CURSOR_NESW_RESIZE },
        { "ne-resize",     SDL_SYSTEM_CURSOR_NE_RESIZE },
        { "sw-resize",     SDL_SYSTEM_CURSOR_SW_RESIZE },
    };
    for (gsize i = 0; css && i < G_N_ELEMENTS(map); i++)
        if (strcmp(css, map[i].name) == 0)
            return map[i].cursor;
    return SDL_SYSTEM_CURSOR_DEFAULT;
}

static void
set_cursor(NsWindow *w, const char *css)
{
    if (w->loading && (!css || !*css || strcmp(css, "default") == 0 ||
                       strcmp(css, "auto") == 0))
        css = "progress";
    if (g_strcmp0(w->cursor_name, css) == 0 && w->cursor)
        return;
    g_free(w->cursor_name);
    w->cursor_name = g_strdup(css);
    if (css && strcmp(css, "none") == 0) {
        SDL_HideCursor();
        return;
    }
    SDL_ShowCursor();
    SDL_Cursor *c = SDL_CreateSystemCursor(system_cursor_for(css));
    if (c) {
        SDL_SetCursor(c);
        if (w->cursor)
            SDL_DestroyCursor(w->cursor);
        w->cursor = c;
    }
}

/* ---- downloads ----------------------------------------------------------- */

typedef struct {
    NsWindow *window;
    char     *url;
    char     *initiator;
    char     *suggested;
    char     *path;
    char     *name;
    gboolean  ok;
    gsize     size;
} Download;

static gboolean
download_url_allowed(const char *url)
{
    static const char *const ok[] = {
        "http://", "https://", "ftp://", "data:", "blob:", NULL,
    };
    for (gsize i = 0; url && ok[i]; i++)
        if (g_ascii_strncasecmp(url, ok[i], strlen(ok[i])) == 0)
            return TRUE;
    return FALSE;
}

static gboolean
download_done(gpointer data)
{
    Download *d = data;
    if (g_list_find(g_app.windows, d->window)) {
        char *msg;
        if (d->ok) {
            char *sz = g_format_size((guint64)d->size);
            msg = g_strdup_printf("%s %s (%s)", ns_i18n("Downloaded"), d->name,
                                  sz);
            g_free(sz);
        } else {
            msg = g_strdup_printf("%s: %s", ns_i18n("Download failed"), d->name);
        }
        set_note(d->window, msg);
        g_free(msg);
    }
    g_free(d->url);
    g_free(d->initiator);
    g_free(d->suggested);
    g_free(d->path);
    g_free(d->name);
    g_free(d);
    return NS_SOURCE_REMOVE;
}

static char *
download_name_from(const char *candidate)
{
    if (!candidate || !*candidate)
        return NULL;
    g_autofree char *base = g_path_get_basename(candidate);
    if (!base || strcmp(base, ".") == 0 || strcmp(base, G_DIR_SEPARATOR_S) == 0)
        return NULL;
    return ns_download_file_name(base);
}

/* A file name for url: the suggested one if usable, else from its path. */
static char *
download_name_for(const char *url, const char *suggested)
{
    char *name = download_name_from(suggested);
    if (!name) {
        g_autofree char *path_part = g_strdup(url);
        char *q = strpbrk(path_part, "?#");
        if (q)
            *q = '\0';
        name = download_name_from(path_part);
    }
    return name ? name : g_strdup("download");
}

/* Creates an empty file called name, or name.N where that is taken, in the
 * downloads directory; returns its path, or NULL. O_EXCL makes the name
 * ours: no other download, program or symlink can have it. */
static char *
download_reserve_file(const char *name)
{
    for (int n = 0; n < 1000; n++) {
        g_autofree char *alt = n ? g_strdup_printf("%s.%d", name, n)
                                 : g_strdup(name);
        g_autofree char *path =
            g_build_filename(ns_security_downloads_dir(), alt, NULL);
        int fd = g_open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
        if (fd >= 0) {
            close(fd);
            return g_steal_pointer(&path);
        }
        if (errno != EEXIST)
            return NULL;
    }
    return NULL;
}

static gpointer
download_worker(gpointer data)
{
    Download *d = data;
    ns_security_deny_exec_memory(FALSE, FALSE);
    GError *err = NULL;
    ns_response *resp = ns_net_fetch_download_blocking(d->url, d->initiator,
                                                       &err);
    if (resp && resp->final_url && !download_url_allowed(resp->final_url)) {
        ns_response_free(resp);
        resp = NULL;
    }
    if (resp && !resp->error && resp->body) {
        /* The page names files of its own origin only: not one that a
         * redirect fetched from elsewhere. */
        if (d->suggested && resp->final_url &&
            ns_url_is_http_or_https(resp->final_url) &&
            !ns_url_same_origin(d->url, resp->final_url)) {
            g_free(d->name);
            d->name = download_name_for(resp->final_url, NULL);
        }
        d->path = download_reserve_file(d->name);
        if (d->path &&
            ns_fs_set_contents(d->path, (const char *)resp->body->data,
                               (gssize)resp->body->len)) {
            d->ok = TRUE;
            d->size = resp->body->len;
            ns_security_mark_download_origin(
                d->path, resp->final_url ? resp->final_url : d->url);
        } else if (d->path) {
            ns_fs_unlink(d->path);
        }
    }
    if (resp)
        ns_response_free(resp);
    g_clear_error(&err);
    ns_sdl_idle_add(download_done, d);
    return NULL;
}

static void
start_download(NsWindow *w, const char *url, const char *initiator,
               const char *suggested)
{
    if (!url || !*url || !download_url_allowed(url))
        return;
    char *name = download_name_for(url, suggested);
    char *msg = g_strdup_printf("%s %s…", ns_i18n("Downloading"), name);
    set_note(w, msg);
    g_free(msg);
    Download *d = g_new0(Download, 1);
    d->window = w;
    d->url = g_strdup(url);
    d->initiator = g_strdup(initiator);
    d->suggested = g_strdup(suggested);
    d->name = name;
    NsThread *t = ns_thread_new("ns-download", download_worker, d);
    if (t)
        ns_thread_unref(t);
}

/* ---- save dialogs -------------------------------------------------------- */

typedef struct {
    NsWindow *window;
    gboolean  image;
    char     *path;
} SaveChoice;

static gboolean
save_chosen_idle(gpointer data)
{
    SaveChoice *c = data;
    if (c->path && g_list_find(g_app.windows, c->window)) {
        if (c->image)
            ns_page_view_save_image(c->window->view, c->path);
        else
            ns_page_view_save_page(c->window->view, c->path);
    }
    g_free(c->path);
    g_free(c);
    return NS_SOURCE_REMOVE;
}

/* SDL may call this on another thread; the choice is handed to the main loop. */
static void SDLCALL
save_dialog_done(void *userdata, const char *const *files, int filter)
{
    (void)filter;
    SaveChoice *c = userdata;
    if (files && files[0])
        c->path = g_strdup(files[0]);
    ns_sdl_idle_add(save_chosen_idle, c);
}

static void
show_save_dialog(NsWindow *w, gboolean image)
{
    char *name = image ? ns_page_view_save_image_name(w->view)
                       : ns_page_view_save_page_name(w->view);
    /* The dialog opens in the Downloads folder, made first if need be,
     * as a download would make it; one that is missing would leave the
     * dialog wherever the system puts it. */
    const char *downloads = ns_security_downloads_dir();
    if (downloads)
        ns_fs_mkdir_p(downloads, 0700);
    char *initial = g_build_filename(downloads, name, NULL);
    SaveChoice *c = g_new0(SaveChoice, 1);
    c->window = w;
    c->image = image;
    static const SDL_DialogFileFilter png[] = { { "PNG image", "png" } };
    SDL_ShowSaveFileDialog(save_dialog_done, c, w->win, image ? png : NULL,
                           image ? 1 : 0, initial);
    g_free(initial);
    g_free(name);
}

/* ---- actions ------------------------------------------------------------- */

static gboolean
current_page_bookmarked(NsWindow *w)
{
    const char *url = ns_page_view_url(w->view);
    return url && *url && g_app.bookmarks &&
           ns_bookmarks_contains(g_app.bookmarks, url);
}

static void
toggle_bookmark(NsWindow *w)
{
    const char *url = ns_page_view_url(w->view);
    if (!url || !*url || !g_app.bookmarks)
        return;
    if (ns_bookmarks_contains(g_app.bookmarks, url)) {
        ns_bookmarks_remove(g_app.bookmarks, url);
        set_note(w, ns_i18n("Bookmark removed"));
    } else {
        ns_bookmarks_add(g_app.bookmarks, url, ns_page_view_title(w->view));
        set_note(w, ns_i18n("Bookmarked"));
    }
}

static void
open_find(NsWindow *w)
{
    w->find_open = TRUE;
    w->find_focus_request = TRUE;
    w->menu = MENU_NONE;
    mark_dirty(w);
}

static void
close_find(NsWindow *w)
{
    if (!w->find_open)
        return;
    w->find_open = FALSE;
    w->find_active = FALSE;
    w->find_label[0] = '\0';
    w->find_last[0] = '\0';
    ns_page_view_find(w->view, "", 0, FALSE);
    ns_page_view_set_focus(w->view, TRUE);
    mark_dirty(w);
}

static void
focus_address(NsWindow *w)
{
    end_composition(w);
    w->address_focus_request = TRUE;
    w->menu = MENU_NONE;
    ns_page_view_set_focus(w->view, FALSE);
    mark_dirty(w);
}

static void
run_action(NsWindow *w, int action)
{
    NsPageView *v = w->view;
    w->menu = MENU_NONE;
    mark_dirty(w);
    if (action >= ACT_OPEN_BOOKMARK) {
        guint i = (guint)(action - ACT_OPEN_BOOKMARK);
        if (g_app.bookmarks && i < ns_bookmarks_count(g_app.bookmarks))
            window_load(w, ns_bookmarks_get(g_app.bookmarks, i)->url);
        return;
    }
    switch ((Action)action) {
    case ACT_BACK:         ns_page_view_back(v); break;
    case ACT_FORWARD:      ns_page_view_forward(v); break;
    case ACT_RELOAD:       ns_page_view_reload(v); break;
    case ACT_STOP:         ns_page_view_stop(v); break;
    case ACT_HOME:         window_load(w, g_app.home_url); break;
    case ACT_NEW_WINDOW:   window_new(g_app.home_url, w->private_mode, w->chromeless_mode); break;
    case ACT_CLOSE_WINDOW: window_close(w); break;
    case ACT_QUIT:         ns_sdl_loop_quit(); break;
    case ACT_FIND:         open_find(w); break;
    case ACT_FIND_NEXT:
    case ACT_FIND_PREV:
        if (!w->find_open || w->find_len == 0) {
            open_find(w);
            break;
        }
        ns_page_view_find(v, w->find, action == ACT_FIND_NEXT ? 1 : 2, FALSE);
        break;
    case ACT_ZOOM_IN:      ns_page_view_zoom_in(v); break;
    case ACT_ZOOM_OUT:     ns_page_view_zoom_out(v); break;
    case ACT_ZOOM_RESET:   ns_page_view_zoom_reset(v); break;
    case ACT_SAVE_PAGE:    show_save_dialog(w, FALSE); break;
    case ACT_SAVE_IMAGE:   show_save_dialog(w, TRUE); break;
    case ACT_BOOKMARK:     toggle_bookmark(w); break;
    case ACT_HISTORY:      window_load(w, "about:history"); break;
    case ACT_SETTINGS:     window_load(w, "about:settings"); break;
    case ACT_ABOUT:        window_load(w, "about:weststar"); break;
    case ACT_FULLSCREEN:
        SDL_SetWindowFullscreen(w->win,
            !(SDL_GetWindowFlags(w->win) & SDL_WINDOW_FULLSCREEN));
        break;
    case ACT_FOCUS_ADDRESS: focus_address(w); break;
    case ACT_OPEN_LINK:
        if (w->ctx_link) {
            set_address(w, w->ctx_link);
            ns_page_view_load_link(v, w->ctx_link);
        }
        break;
    case ACT_COPY_LINK:
        if (w->ctx_link) {
            SDL_SetClipboardText(w->ctx_link);
            set_note(w, ns_i18n("Copied link address"));
        }
        break;
    case ACT_COPY:         ns_page_view_copy_selection(v); break;
    case ACT_SELECT_ALL:   ns_page_view_select_all(v); break;
    case ACT_COPY_URL:
        if (ns_page_view_url(v)) {
            SDL_SetClipboardText(ns_page_view_url(v));
            set_note(w, ns_i18n("Copied page address"));
        }
        break;
    case ACT_PRINT:
        set_note(w, ns_i18n("Printing is not available yet"));
        break;
    case ACT_DEVTOOLS:
        /* The console, in a window of its own beside the page it reports
         * on: what pages logged and their uncaught errors (about:console). */
        window_new("about:console", w->private_mode, FALSE);
        break;
    case ACT_NONE:
    case ACT_OPEN_BOOKMARK:
        break;
    }
}

/* ---- view events ----------------------------------------------------------- */

static void
on_view(NsPageView *v, NsViewEvent evt, const char *text, gpointer user_data)
{
    NsWindow *w = user_data;
    switch (evt) {
    case NS_VIEW_EVT_TITLE:
        if (!ns_page_view_is_private(v))
            ns_history_record(ns_page_view_url(v), text);
        update_title(w);
        break;
    case NS_VIEW_EVT_URL:
        if (!w->address_active) {
            char *shown = address_display_url(text);
            set_address(w, shown);
            g_free(shown);
        }
        mark_dirty(w);
        break;
    case NS_VIEW_EVT_STATUS:
        set_status(w, text);
        break;
    case NS_VIEW_EVT_HISTORY:
        mark_dirty(w);
        break;
    case NS_VIEW_EVT_LOADING: {
        gboolean loading = text && *text == '1';
        gboolean was = w->loading;
        w->loading = loading;
        if (was && !loading) {
            set_note(w, ns_i18n("Done"));
            if (!w->address_active && !w->find_active)
                ns_page_view_set_focus(v, TRUE);
        }
        set_cursor(w, w->cursor_name);
        mark_dirty(w);
        break;
    }
    case NS_VIEW_EVT_ZOOM:
        mark_dirty(w);
        break;
    case NS_VIEW_EVT_DOWNLOAD:
        if (text && *text) {
            char **parts = g_strsplit(text, "\t", 3);
            if (g_strv_length(parts) == 3)
                start_download(w, parts[0], *parts[1] ? parts[1] : NULL,
                               *parts[2] ? parts[2] : NULL);
            g_strfreev(parts);
        }
        break;
    case NS_VIEW_EVT_POINTER_LOCK:
        /* SDL hides the cursor and reports the mouse's motion alone. */
        SDL_SetWindowRelativeMouseMode(w->win, text != NULL);
        break;
    case NS_VIEW_EVT_CURSOR:
        set_cursor(w, text);
        break;
    case NS_VIEW_EVT_CONTEXT_MENU: {
        g_free(w->ctx_link);
        w->ctx_link = text && *text ? g_strdup(text) : NULL;
        w->ctx_selection = ns_page_view_has_selection(v);
        float mx = 0, my = 0;
        SDL_GetMouseState(&mx, &my);
        float to_ui = (float)(w->density / w->ui_scale);
        w->menu = MENU_CONTEXT;
        w->menu_x = mx * to_ui;
        w->menu_y = my * to_ui;
        mark_dirty(w);
        break;
    }
    case NS_VIEW_EVT_FIND:
        if (g_strcmp0(text, "none") == 0)
            g_strlcpy(w->find_label, w->find_len ? ns_i18n("No results") : "",
                      sizeof w->find_label);
        else
            g_strlcpy(w->find_label, text ? text : "", sizeof w->find_label);
        mark_dirty(w);
        break;
    case NS_VIEW_EVT_REDRAW:
        w->needs_present = TRUE;
        ns_sdl_wake();
        break;
    }
}

/* ---- chrome ---------------------------------------------------------------- */

static struct nk_color
nkc(NsColor c)
{
    return nk_rgba((int)lround(c.r * 255), (int)lround(c.g * 255),
                   (int)lround(c.b * 255), (int)lround(c.a * 255));
}

static float
win_w_ui(NsWindow *w)
{
    return (float)(w->px_w / w->ui_scale);
}

static float
win_h_ui(NsWindow *w)
{
    return (float)(w->px_h / w->ui_scale);
}

static gboolean
icon_button(struct nk_context *ctx, const char *icon, gboolean enabled)
{
    if (!enabled)
        nk_widget_disable_begin(ctx);
    gboolean hit = nk_button_image(ctx, ns_nk_icon(icon));
    if (!enabled)
        nk_widget_disable_end(ctx);
    return enabled && hit;
}

/* Finds the caret of the text field just built, and draws the text being
 * composed over the field there: Nuklear's fields know no composition. */
static void
build_preedit(NsWindow *w, struct nk_context *ctx, struct nk_rect field,
              const char *text, int len)
{
    const NsUiTheme *t = ns_ui_theme();
    const struct nk_user_font *font = ctx->style.font;
    const struct nk_edit_state *e = &ctx->current->edit;
    gboolean replaces = e->sel_start != e->sel_end;
    int at = replaces ? MIN(e->sel_start, e->sel_end) : e->cursor;
    const char *end = text;
    for (int i = 0; i < at && end < text + len; i++)
        end = g_utf8_next_char(end);
    float left = field.x + ctx->style.edit.padding.x + ctx->style.edit.border;
    float right = field.x + field.w - ctx->style.edit.padding.x;
    float x = left - (float)e->scrollbar.x +
              font->width(font->userdata, font->height, text, (int)(end - text));
    x = CLAMP(x, left, right);
    float caret_x = x;
    if (w->preedit) {
        int bytes = (int)strlen(w->preedit);
        float width = font->width(font->userdata, font->height, w->preedit, bytes);
        x = MAX(left, MIN(x, right - width));
        const char *stop = w->preedit;
        for (int i = 0; *stop && (w->preedit_caret < 0 || i < w->preedit_caret); i++)
            stop = g_utf8_next_char(stop);
        caret_x = x + font->width(font->userdata, font->height, w->preedit,
                                  (int)(stop - w->preedit));
        struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);
        float y = field.y + (field.h - font->height) / 2;
        struct nk_rect old = canvas->clip;
        nk_push_scissor(canvas, field);
        /* A selection goes when the text is committed. */
        nk_fill_rect(canvas, nk_rect(x, field.y + 2,
                                     replaces ? right - x : width + 1,
                                     field.h - 4), 0, nkc(t->field));
        nk_draw_text(canvas, nk_rect(x, y, width + 1, font->height), w->preedit,
                     bytes, font, nkc(t->field), nkc(t->text));
        nk_stroke_line(canvas, x, y + font->height + 1, x + width,
                       y + font->height + 1, 1, nkc(t->text));
        nk_stroke_line(canvas, caret_x, y, caret_x, y + font->height, 1,
                       nkc(t->text));
        nk_push_scissor(canvas, old);
    }
    w->edit_caret = nk_rect(caret_x, field.y, 1, field.h);
}

static void
build_toolbar(NsWindow *w, struct nk_context *ctx)
{
    const NsUiTheme *t = ns_ui_theme();
    float W = win_w_ui(w);
    int zoom = ns_page_view_zoom_percent(w->view);
    int sec = ns_page_view_security(w->view);
    const char *url = ns_page_view_url(w->view);
    const char *sec_label = NULL;
    if (url && *url && (sec == NS_SEC_INVALID || sec == NS_SEC_PLAIN))
        sec_label = ns_i18n("Not secure");
    float sec_w = sec_label
        ? ns_nk_font(w->nk, NS_NK_FONT_SMALL)->width(
              ns_nk_font(w->nk, NS_NK_FONT_SMALL)->userdata, 12, sec_label,
              (int)strlen(sec_label)) + 12 : 0;
    float zoom_w = zoom != 100 ? 52 : 0;
    int cols = 8 + (sec_label ? 1 : 0) + (zoom_w > 0 ? 1 : 0);
    /* Seven buttons, the window's padding on both sides, the spacing between
     * widgets, and a pixel of slack. */
    float fixed = 7 * TB_BUTTON + 2 * 6 + (cols - 1) * 4 + sec_w + zoom_w + 1;
    float addr_w = MAX(80.0f, W - fixed);

    ctx->style.window.fixed_background = nk_style_item_color(nkc(t->toolbar));
    ctx->style.window.padding = nk_vec2(6, 6);
    if (!nk_begin(ctx, "toolbar", nk_rect(0, 0, W, TB_H),
                  NK_WINDOW_NO_SCROLLBAR | NK_WINDOW_BACKGROUND)) {
        nk_end(ctx);
        return;
    }
    nk_layout_row_begin(ctx, NK_STATIC, TB_ROW, cols);
    nk_layout_row_push(ctx, TB_BUTTON);
    if (icon_button(ctx, "weststar-back", ns_page_view_can_back(w->view)))
        run_action(w, ACT_BACK);
    nk_layout_row_push(ctx, TB_BUTTON);
    if (icon_button(ctx, "weststar-forward", ns_page_view_can_forward(w->view)))
        run_action(w, ACT_FORWARD);
    nk_layout_row_push(ctx, TB_BUTTON);
    if (w->loading) {
        if (icon_button(ctx, "weststar-stop", TRUE))
            run_action(w, ACT_STOP);
    } else if (icon_button(ctx, "weststar-reload", TRUE)) {
        run_action(w, ACT_RELOAD);
    }
    nk_layout_row_push(ctx, TB_BUTTON);
    if (icon_button(ctx, "weststar-home", TRUE))
        run_action(w, ACT_HOME);

    if (sec_label) {
        nk_layout_row_push(ctx, sec_w);
        nk_style_push_font(ctx, ns_nk_font(w->nk, NS_NK_FONT_SMALL));
        nk_label_colored(ctx, sec_label, NK_TEXT_CENTERED, nkc(t->insecure));
        nk_style_pop_font(ctx);
    }

    nk_layout_row_push(ctx, addr_w);
    nk_flags edit_flags = NK_EDIT_FIELD | NK_EDIT_SIG_ENTER | NK_EDIT_AUTO_SELECT;
    if (w->address_focus_request) {
        /* nk_edit_focus skips the activation that would auto-select, so
         * select the whole address here. */
        nk_edit_focus(ctx, edit_flags);
        ctx->current->edit.sel_start = 0;
        int chars = (int)g_utf8_strlen(w->address, w->address_len);
        ctx->current->edit.sel_end = chars;
        ctx->current->edit.cursor = chars;
        w->address_focus_request = FALSE;
    }
    if (w->address_unfocus_request) {
        nk_edit_unfocus(ctx);
        w->address_unfocus_request = FALSE;
    }
    ctx->style.edit.border_color = nkc(w->address_active ? t->focus
                                                         : t->field_border);
    w->address_rect = nk_widget_bounds(ctx);
    nk_flags ev = nk_edit_string(ctx, edit_flags, w->address, &w->address_len,
                                 ADDRESS_MAX - 1, nk_filter_default);
    w->address[w->address_len] = '\0';
    gboolean was_active = w->address_active;
    w->address_active = (ev & NK_EDIT_ACTIVE) != 0;
    if (w->address_active && !w->find_active)
        build_preedit(w, ctx, w->address_rect, w->address, w->address_len);
    if (ev & NK_EDIT_ACTIVATED)
        ns_page_view_set_focus(w->view, FALSE);
    if (ev & NK_EDIT_COMMITED) {
        char *input = g_strdup(w->address);
        w->address_unfocus_request = TRUE;
        w->address_active = FALSE;
        window_load(w, input);
        ns_page_view_set_focus(w->view, TRUE);
        g_free(input);
    } else if (was_active && !w->address_active) {
        /* Left without loading: show the page's address again. */
        char *shown = address_display_url(ns_page_view_url(w->view));
        set_address(w, shown);
        g_free(shown);
    }

    if (zoom_w > 0) {
        char label[16];
        g_snprintf(label, sizeof label, "%d%%", zoom);
        nk_layout_row_push(ctx, zoom_w);
        if (nk_button_label(ctx, label))
            run_action(w, ACT_ZOOM_RESET);
    }
    nk_layout_row_push(ctx, TB_BUTTON);
    if (icon_button(ctx, current_page_bookmarked(w) ? "weststar-bookmarks-saved"
                                                    : "weststar-bookmarks", TRUE))
        run_action(w, ACT_BOOKMARK);
    nk_layout_row_push(ctx, TB_BUTTON);
    if (icon_button(ctx, "weststar-settings", TRUE)) {
        if (w->menu == MENU_APP) {
            w->menu = MENU_NONE;
        } else {
            w->menu = MENU_APP;
            w->menu_x = W - MENU_W - 4;
            w->menu_y = TB_H - 2;
        }
    }
    /* The logo, last: the project's home on the web. weststar-logo is
     * the application icon with more contrast, for this size. */
    nk_layout_row_push(ctx, TB_BUTTON);
    if (icon_button(ctx, "weststar-logo", TRUE))
        window_load(w, "https://nordstjernen.org");
    nk_layout_row_end(ctx);

    /* The line between the chrome and the page. */
    struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);
    nk_stroke_line(canvas, 0, TB_H - 1, W, TB_H - 1, 1, nkc(t->border));
    nk_end(ctx);
}

static void
build_find(NsWindow *w, struct nk_context *ctx)
{
    const NsUiTheme *t = ns_ui_theme();
    float W = win_w_ui(w);
    float x = MAX(0.0f, W - FIND_W - 8);
    ctx->style.window.fixed_background = nk_style_item_color(nkc(t->toolbar));
    if (!nk_begin(ctx, "find", nk_rect(x, TB_H + 6, FIND_W, FIND_H),
                  NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR)) {
        nk_end(ctx);
        return;
    }
    nk_layout_row_begin(ctx, NK_STATIC, TB_ROW, 5);
    nk_layout_row_push(ctx, 230);
    nk_flags flags = NK_EDIT_FIELD | NK_EDIT_SIG_ENTER;
    if (w->find_focus_request) {
        nk_edit_focus(ctx, flags);
        w->find_focus_request = FALSE;
    }
    ctx->style.edit.border_color = nkc(w->find_active ? t->focus : t->field_border);
    struct nk_rect find_rect = nk_widget_bounds(ctx);
    nk_flags ev = nk_edit_string(ctx, flags, w->find, &w->find_len,
                                 FIND_MAX - 1, nk_filter_default);
    w->find[w->find_len] = '\0';
    w->find_active = (ev & NK_EDIT_ACTIVE) != 0;
    if (w->find_active)
        build_preedit(w, ctx, find_rect, w->find, w->find_len);
    if (ev & NK_EDIT_ACTIVATED)
        ns_page_view_set_focus(w->view, FALSE);
    if (strcmp(w->find, w->find_last) != 0) {
        g_strlcpy(w->find_last, w->find, sizeof w->find_last);
        ns_page_view_find(w->view, w->find, 0, FALSE);
        if (!*w->find)
            w->find_label[0] = '\0';
    }
    if (ev & NK_EDIT_COMMITED) {
        gboolean shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
        ns_page_view_find(w->view, w->find, shift ? 2 : 1, FALSE);
        nk_edit_focus(ctx, flags);
    }
    nk_layout_row_push(ctx, 70);
    nk_style_push_font(ctx, ns_nk_font(w->nk, NS_NK_FONT_SMALL));
    nk_label_colored(ctx, w->find_label, NK_TEXT_CENTERED, nkc(t->text_dim));
    nk_style_pop_font(ctx);
    nk_layout_row_push(ctx, TB_ROW);
    if (nk_button_symbol(ctx, NK_SYMBOL_TRIANGLE_UP))
        ns_page_view_find(w->view, w->find, 2, FALSE);
    nk_layout_row_push(ctx, TB_ROW);
    if (nk_button_symbol(ctx, NK_SYMBOL_TRIANGLE_DOWN))
        ns_page_view_find(w->view, w->find, 1, FALSE);
    nk_layout_row_push(ctx, TB_ROW);
    gboolean close = nk_button_symbol(ctx, NK_SYMBOL_X);
    nk_layout_row_end(ctx);
    nk_end(ctx);
    if (close)
        close_find(w);
}

/* One clickable menu row with a label and, right-aligned, its shortcut. */
static gboolean
menu_item(NsWindow *w, struct nk_context *ctx, const char *label,
          const char *accel, gboolean enabled)
{
    const NsUiTheme *t = ns_ui_theme();
    struct nk_rect r;
    nk_layout_row_dynamic(ctx, MENU_ROW, 1);
    if (nk_widget(&r, ctx) == NK_WIDGET_INVALID)
        return FALSE;
    struct nk_command_buffer *canvas = nk_window_get_canvas(ctx);
    gboolean hover = enabled && nk_input_is_mouse_hovering_rect(&ctx->input, r);
    if (hover)
        nk_fill_rect(canvas, r, 3, nkc(t->hover));
    const struct nk_user_font *font = ns_nk_font(w->nk, NS_NK_FONT_NORMAL);
    struct nk_color fg = nkc(enabled ? t->text : t->text_dim);
    nk_draw_text(canvas, nk_rect(r.x + 10, r.y, r.w - 20, r.h), label,
                 (int)strlen(label), font, nk_rgba(0, 0, 0, 0), fg);
    if (accel && *accel) {
        const struct nk_user_font *small = ns_nk_font(w->nk, NS_NK_FONT_SMALL);
        float aw = small->width(small->userdata, small->height, accel,
                                (int)strlen(accel));
        nk_draw_text(canvas, nk_rect(r.x + r.w - 10 - aw, r.y, aw + 2, r.h),
                     accel, (int)strlen(accel), small, nk_rgba(0, 0, 0, 0),
                     nkc(t->text_dim));
    }
    return enabled && nk_input_mouse_clicked(&ctx->input, NK_BUTTON_LEFT, r);
}

static void
menu_separator(struct nk_context *ctx)
{
    const NsUiTheme *t = ns_ui_theme();
    struct nk_rect r;
    nk_layout_row_dynamic(ctx, 7, 1);
    if (nk_widget(&r, ctx) == NK_WIDGET_INVALID)
        return;
    nk_stroke_line(nk_window_get_canvas(ctx), r.x + 4, r.y + 3, r.x + r.w - 4,
                   r.y + 3, 1, nkc(t->border));
}

typedef struct {
    const char *label;     /* NULL: separator */
    const char *accel;
    int         action;
    gboolean    enabled;
} MenuEntry;

static void
build_menu(NsWindow *w, struct nk_context *ctx, const MenuEntry *items, int n)
{
    const NsUiTheme *t = ns_ui_theme();
    float h = 2 * 4 + 2;
    for (int i = 0; i < n; i++)
        h += (items[i].label ? MENU_ROW : 7) + ctx->style.window.spacing.y;
    float x = w->menu_x, y = w->menu_y;
    if (x + MENU_W > win_w_ui(w)) x = MAX(0.0f, win_w_ui(w) - MENU_W);
    if (y + h > win_h_ui(w)) y = MAX(0.0f, win_h_ui(w) - h);
    w->menu_rect = nk_rect(x, y, MENU_W, h);
    ctx->style.window.fixed_background = nk_style_item_color(nkc(t->popup));
    ctx->style.window.padding = nk_vec2(4, 4);
    int chosen = ACT_NONE;
    if (nk_begin(ctx, "menu", w->menu_rect,
                 NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR)) {
        for (int i = 0; i < n; i++) {
            if (!items[i].label) {
                menu_separator(ctx);
                continue;
            }
            if (menu_item(w, ctx, items[i].label, items[i].accel,
                          items[i].enabled))
                chosen = items[i].action;
        }
    }
    nk_end(ctx);
    nk_window_set_focus(ctx, "menu");
    if (chosen != ACT_NONE)
        run_action(w, chosen);
}

static void
build_app_menu(NsWindow *w, struct nk_context *ctx)
{
    MenuEntry items[32 + MENU_BOOKMARKS];
    int n = 0;
#define ITEM(l, a, act, en) items[n++] = (MenuEntry){ (l), (a), (act), (en) }
#define SEP() items[n++] = (MenuEntry){ NULL, NULL, 0, FALSE }
    gboolean page = ns_page_view_url(w->view) != NULL;
    ITEM(ns_i18n("New Window"), "Ctrl+N", ACT_NEW_WINDOW, TRUE);
    SEP();
    ITEM(ns_i18n("Find in Page…"), "Ctrl+F", ACT_FIND, page);
    ITEM(ns_i18n("Zoom In"), "Ctrl++", ACT_ZOOM_IN, TRUE);
    ITEM(ns_i18n("Zoom Out"), "Ctrl+-", ACT_ZOOM_OUT, TRUE);
    ITEM(ns_i18n("Actual Size"), "Ctrl+0", ACT_ZOOM_RESET, TRUE);
    ITEM(ns_i18n("Full Screen"), "F11", ACT_FULLSCREEN, TRUE);
    SEP();
    ITEM(ns_i18n("Save Page As…"), "Ctrl+S", ACT_SAVE_PAGE, page);
    ITEM(ns_i18n("Save Page as Image…"), "", ACT_SAVE_IMAGE, page);
    SEP();
    ITEM(current_page_bookmarked(w) ? ns_i18n("Remove Bookmark")
                                    : ns_i18n("Bookmark This Page"),
         "Ctrl+D", ACT_BOOKMARK, page);
    guint nb = g_app.bookmarks ? ns_bookmarks_count(g_app.bookmarks) : 0;
    for (guint i = 0; i < nb && i < MENU_BOOKMARKS; i++) {
        const ns_bookmark *b = ns_bookmarks_get(g_app.bookmarks, i);
        ITEM(b->title && *b->title ? b->title : b->url, "",
             ACT_OPEN_BOOKMARK + (int)i, TRUE);
    }
    ITEM(ns_i18n("History"), "Ctrl+H", ACT_HISTORY, TRUE);
    SEP();
    ITEM(ns_i18n("Console"), "F12", ACT_DEVTOOLS, TRUE);
    ITEM(ns_i18n("Settings"), "", ACT_SETTINGS, TRUE);
    ITEM(ns_i18n("About Weststar SDL Browser"), "", ACT_ABOUT, TRUE);
    SEP();
    ITEM(ns_i18n("Close Window"), "Ctrl+W", ACT_CLOSE_WINDOW, TRUE);
    ITEM(ns_i18n("Quit"), "Ctrl+Q", ACT_QUIT, TRUE);
    build_menu(w, ctx, items, n);
}

static void
build_context_menu(NsWindow *w, struct nk_context *ctx)
{
    MenuEntry items[16];
    int n = 0;
    if (w->ctx_link) {
        ITEM(ns_i18n("Open Link"), "", ACT_OPEN_LINK, TRUE);
        ITEM(ns_i18n("Copy Link Address"), "", ACT_COPY_LINK, TRUE);
        SEP();
    }
    if (w->ctx_selection) {
        ITEM(ns_i18n("Copy"), "Ctrl+C", ACT_COPY, TRUE);
        SEP();
    }
    ITEM(ns_i18n("Back"), "Alt+Left", ACT_BACK, ns_page_view_can_back(w->view));
    ITEM(ns_i18n("Forward"), "Alt+Right", ACT_FORWARD,
         ns_page_view_can_forward(w->view));
    ITEM(ns_i18n("Reload"), "F5", ACT_RELOAD, TRUE);
    SEP();
    ITEM(ns_i18n("Select All"), "Ctrl+A", ACT_SELECT_ALL, TRUE);
    ITEM(ns_i18n("Copy Page Address"), "", ACT_COPY_URL, TRUE);
    ITEM(ns_i18n("Save Page As…"), "", ACT_SAVE_PAGE, TRUE);
    ITEM(ns_i18n("Save Page as Image…"), "", ACT_SAVE_IMAGE, TRUE);
#undef ITEM
#undef SEP
    build_menu(w, ctx, items, n);
}

static void
build_status(NsWindow *w, struct nk_context *ctx)
{
    const char *text = w->status ? w->status : w->status_note;
    if (!text || !*text)
        return;
    const NsUiTheme *t = ns_ui_theme();
    const struct nk_user_font *font = ns_nk_font(w->nk, NS_NK_FONT_SMALL);
    float tw = font->width(font->userdata, font->height, text, (int)strlen(text));
    float bw = MIN(tw + 18, win_w_ui(w) * 0.6f);
    ctx->style.window.fixed_background = nk_style_item_color(nkc(t->popup));
    ctx->style.window.padding = nk_vec2(8, 2);
    if (nk_begin(ctx, "status", nk_rect(0, win_h_ui(w) - STATUS_H, bw, STATUS_H),
                 NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR | NK_WINDOW_NO_INPUT |
                 NK_WINDOW_BACKGROUND)) {
        nk_layout_row_dynamic(ctx, STATUS_H - 6, 1);
        nk_style_push_font(ctx, font);
        nk_label_colored(ctx, text, NK_TEXT_LEFT, nkc(t->text_dim));
        nk_style_pop_font(ctx);
    }
    nk_end(ctx);
}

static void
build_page_notice(NsWindow *w, struct nk_context *ctx)
{
    if (!w->page_notice)
        return;
    const NsUiTheme *t = ns_ui_theme();
    const struct nk_user_font *font = ns_nk_font(w->nk, NS_NK_FONT_NORMAL);
    const char *text = w->page_notice;
    float tw = font->width(font->userdata, font->height, text, (int)strlen(text));
    float bw = MIN(tw + 32, win_w_ui(w) - 16);
    float top = (w->chromeless_mode ? 0 : TB_H) + NOTICE_TOP;
    ctx->style.window.fixed_background = nk_style_item_color(nkc(t->popup));
    ctx->style.window.padding = nk_vec2(16, 4);
    if (nk_begin(ctx, "page-notice",
                 nk_rect(MAX(8.0f, (win_w_ui(w) - bw) / 2), top, bw, NOTICE_H),
                 NK_WINDOW_BORDER | NK_WINDOW_NO_SCROLLBAR | NK_WINDOW_NO_INPUT)) {
        nk_layout_row_dynamic(ctx, NOTICE_H - 10, 1);
        nk_style_push_font(ctx, font);
        nk_label_colored(ctx, text, NK_TEXT_CENTERED, nkc(t->text));
        nk_style_pop_font(ctx);
    }
    nk_end(ctx);
}

/* Builds this turn's chrome and draws it into the chrome layer. */
static void
build_chrome(NsWindow *w)
{
    struct nk_context *ctx = ns_nk_context(w->nk);
    if (!w->nk_open)
        ns_nk_input_begin(w->nk);
    ns_nk_input_end(w->nk);
    w->nk_open = FALSE;
    w->nk_had_press = FALSE;
    w->chrome_dirty = FALSE;

    if (!w->chromeless_mode) {
      build_toolbar(w, ctx);
      if (w->find_open)
          build_find(w, ctx);
      build_status(w, ctx);
    }
    build_page_notice(w, ctx);
    if (!w->chromeless_mode) {
      if (w->menu == MENU_APP)
          build_app_menu(w, ctx);
      else if (w->menu == MENU_CONTEXT)
          build_context_menu(w, ctx);
    }
    if (ns_nk_render(w->nk, w->ren, w->px_w, w->px_h, w->ui_scale))
        w->needs_present = TRUE;
}

/* ---- geometry ---------------------------------------------------------------- */

static void
update_geometry(NsWindow *w)
{
    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(w->win, &pw, &ph);
    double density = SDL_GetWindowPixelDensity(w->win);
    double scale = SDL_GetWindowDisplayScale(w->win);
    if (!(density > 0)) density = 1.0;
    if (!(scale > 0)) scale = density;
    if (ns_getenv("NS_UI_SCALE")) {
        double forced = g_ascii_strtod(ns_getenv("NS_UI_SCALE"), NULL);
        if (forced >= 1.0 && forced <= 4.0)
            scale = forced;
    }
    w->px_w = pw;
    w->px_h = ph;
    w->density = density;
    w->ui_scale = scale;
    int top = w->chromeless_mode ? 0 : (int)ceil(TB_H * scale);
    ns_page_view_set_area(w->view, 0, top, pw, MAX(1, ph - top), scale);
    w->needs_present = TRUE;
    mark_dirty(w);
}

/* Window coordinates of an event to UI units. */
static float
to_ui(NsWindow *w)
{
    return (float)(w->density / w->ui_scale);
}

static gboolean
point_in_rect(struct nk_rect r, float x, float y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

/* Whether a point (UI units) is over the chrome rather than the page. */
static gboolean
over_chrome(NsWindow *w, float x, float y)
{
    if (w->chromeless_mode)
        return FALSE;
    if (y < TB_H)
        return TRUE;
    if (w->find_open) {
        float fx = MAX(0.0f, win_w_ui(w) - FIND_W - 8);
        if (point_in_rect(nk_rect(fx, TB_H + 6, FIND_W, FIND_H), x, y))
            return TRUE;
    }
    if (w->menu != MENU_NONE && point_in_rect(w->menu_rect, x, y))
        return TRUE;
    return FALSE;
}

/* ---- events ----------------------------------------------------------------- */

static void
feed_nk(NsWindow *w, const SDL_Event *ev)
{
    gboolean press = ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                     ev->type == SDL_EVENT_KEY_DOWN;
    gboolean release = ev->type == SDL_EVENT_MOUSE_BUTTON_UP ||
                       ev->type == SDL_EVENT_KEY_UP;
    /* Nuklear sees a click only if the button is still down when the frame
     * ends: a release after a press in the same frame starts a new frame. */
    if (release && w->nk_had_press)
        build_chrome(w);
    if (press)
        w->nk_had_press = TRUE;
    if (!w->nk_open) {
        ns_nk_input_begin(w->nk);
        w->nk_open = TRUE;
    }
    ns_nk_input_event(w->nk, ev, to_ui(w));
    mark_dirty(w);
}

/* Text for the address or find field.  Nuklear takes few bytes of text a
 * frame, and input methods commit whole phrases. */
static void
feed_nk_text(NsWindow *w, const SDL_Event *ev)
{
    const char *p = ev->text.text;
    while (p && *p) {
        char part[8];
        int len = (int)(g_utf8_next_char(p) - p);
        g_strlcpy(part, p, MIN(sizeof part, (gsize)len + 1));
        SDL_Event one = *ev;
#ifdef NS_SDL2
        g_strlcpy(one.text.text, part, sizeof one.text.text);
#else
        one.text.text = part;
#endif
        feed_nk(w, &one);
        p += strlen(part);
        if (*p)
            build_chrome(w);
    }
}

/* Window shortcuts, taken before the chrome or the page sees the key. */
static gboolean
shortcut(NsWindow *w, const SDL_KeyboardEvent *k)
{
    SDL_Keymod m = k->mod;
    gboolean ctrl = (m & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
    gboolean shift = (m & SDL_KMOD_SHIFT) != 0;
    gboolean alt = (m & SDL_KMOD_ALT) != 0;
    gboolean editing = w->address_active || w->find_active;
    int act = ACT_NONE;
    switch (k->key) {
    case SDLK_ESCAPE:
        if (w->menu != MENU_NONE) {
            w->menu = MENU_NONE;
            mark_dirty(w);
            return TRUE;
        }
        if (w->find_open && !w->address_active) {
            close_find(w);
            return TRUE;
        }
        if (w->address_active) {
            w->address_unfocus_request = TRUE;
            ns_page_view_set_focus(w->view, TRUE);
            mark_dirty(w);
            return TRUE;
        }
        if (w->loading) {
            run_action(w, ACT_STOP);
            return TRUE;
        }
        return FALSE;
    case SDLK_F5:  act = ACT_RELOAD; break;
    case SDLK_F6:  act = ACT_FOCUS_ADDRESS; break;
    case SDLK_F11: act = ACT_FULLSCREEN; break;
    case SDLK_F12: act = ACT_DEVTOOLS; break;
    case SDLK_F3:  act = shift ? ACT_FIND_PREV : ACT_FIND_NEXT; break;
    case SDLK_LEFT:
        if (alt && !ctrl) act = ACT_BACK;
        break;
    case SDLK_RIGHT:
        if (alt && !ctrl) act = ACT_FORWARD;
        break;
    case SDLK_HOME:
        if (alt && !ctrl) act = ACT_HOME;
        break;
    case SDLK_D:
        if (alt && !ctrl) act = ACT_FOCUS_ADDRESS;
        else if (ctrl) act = ACT_BOOKMARK;
        break;
    default:
        break;
    }
    if (act == ACT_NONE && ctrl) {
        switch (k->key) {
        case SDLK_L:      act = ACT_FOCUS_ADDRESS; break;
        case SDLK_R:      act = ACT_RELOAD; break;
        case SDLK_F:      act = ACT_FIND; break;
        case SDLK_G:      act = shift ? ACT_FIND_PREV : ACT_FIND_NEXT; break;
        case SDLK_N:      act = ACT_NEW_WINDOW; break;
        case SDLK_W:      act = ACT_CLOSE_WINDOW; break;
        case SDLK_Q:      act = ACT_QUIT; break;
        case SDLK_S:      act = ACT_SAVE_PAGE; break;
        case SDLK_P:      act = ACT_PRINT; break;
        case SDLK_H:      act = ACT_HISTORY; break;
        case SDLK_LEFTBRACKET:  act = ACT_BACK; break;
        case SDLK_RIGHTBRACKET: act = ACT_FORWARD; break;
        case SDLK_I:
        case SDLK_J:
            if (shift) act = ACT_DEVTOOLS;
            break;
        case SDLK_EQUALS:
        case SDLK_PLUS:
        case SDLK_KP_PLUS:
            if (!editing) act = ACT_ZOOM_IN;
            break;
        case SDLK_MINUS:
        case SDLK_KP_MINUS:
            if (!editing) act = ACT_ZOOM_OUT;
            break;
        case SDLK_0:
        case SDLK_KP_0:
            if (!editing) act = ACT_ZOOM_RESET;
            break;
        default:
            break;
        }
    }
    if (act == ACT_NONE)
        return FALSE;
    run_action(w, act);
    return TRUE;
}

static void
window_event(NsWindow *w, const SDL_Event *ev)
{
    float u = to_ui(w);
    switch (ev->type) {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        window_close(w);
        return;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        update_geometry(w);
        return;
    case SDL_EVENT_WINDOW_EXPOSED:
        w->needs_present = TRUE;
        return;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        end_composition(w);
        w->page_focus_wanted = ns_page_view_has_focus(w->view);
        ns_page_view_set_focus(w->view, FALSE);
        if (w->menu != MENU_NONE) {
            w->menu = MENU_NONE;
            mark_dirty(w);
        }
        return;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        if (w->page_focus_wanted && !w->address_active && !w->find_active)
            ns_page_view_set_focus(w->view, TRUE);
        return;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        ns_page_view_mouse_leave(w->view);
        return;
    case SDL_EVENT_MOUSE_MOTION: {
        if (ns_page_view_pointer_locked(w->view)) {
            ns_page_view_mouse_rel(w->view,
                                   (float)(ev->motion.xrel * w->density),
                                   (float)(ev->motion.yrel * w->density));
            return;
        }
        feed_nk(w, ev);
        float x = ev->motion.x * u, y = ev->motion.y * u;
        gboolean chrome = over_chrome(w, x, y);
        gboolean left = (ev->motion.state & SDL_BUTTON_LMASK) != 0;
        if (!chrome || left)
            ns_page_view_mouse_move(w->view, (float)(ev->motion.x * w->density),
                                    (float)(ev->motion.y * w->density), left);
        if (chrome && !left)
            set_cursor(w, point_in_rect(w->address_rect, x, y) ? "text" : NULL);
        return;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        float x = ev->button.x * u, y = ev->button.y * u;
        if (w->menu != MENU_NONE && !point_in_rect(w->menu_rect, x, y)) {
            /* A press outside an open menu only closes it. */
            w->menu = MENU_NONE;
            mark_dirty(w);
            return;
        }
        end_composition(w);
        feed_nk(w, ev);
        if (over_chrome(w, x, y))
            return;
        if (w->address_active)
            w->address_unfocus_request = TRUE;
        ns_page_view_mouse_down(w->view, (float)(ev->button.x * w->density),
                                (float)(ev->button.y * w->density),
                                ev->button.button, ev->button.clicks,
                                SDL_GetModState());
        return;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP:
        feed_nk(w, ev);
        ns_page_view_mouse_up(w->view, (float)(ev->button.x * w->density),
                              (float)(ev->button.y * w->density),
                              ev->button.button);
        return;
    case SDL_EVENT_MOUSE_WHEEL: {
        float x = ev->wheel.mouse_x * u, y = ev->wheel.mouse_y * u;
        if (over_chrome(w, x, y)) {
            feed_nk(w, ev);
            return;
        }
        float dx = ev->wheel.x, dy = ev->wheel.y;
        if (ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
            dx = -dx;
            dy = -dy;
        }
        ns_page_view_wheel(w->view, dx, dy, SDL_GetModState());
        return;
    }
    case SDL_EVENT_KEY_DOWN:
        /* While an input method composes text every key is its own. */
        if (w->preedit)
            return;
        if (ns_page_view_composing(w->view)) {
            ns_page_view_key_down(w->view, &ev->key);
            return;
        }
        if (shortcut(w, &ev->key))
            return;
        if (w->address_active || w->find_active || w->menu != MENU_NONE) {
            feed_nk(w, ev);
            return;
        }
        ns_page_view_key_down(w->view, &ev->key);
        return;
    case SDL_EVENT_KEY_UP:
        if (w->address_active || w->find_active) {
            feed_nk(w, ev);
            return;
        }
        feed_nk(w, ev);   /* keeps Nuklear's modifier state right */
        ns_page_view_key_up(w->view, &ev->key);
        return;
    case SDL_EVENT_TEXT_EDITING:
        if (w->address_active || w->find_active) {
            g_clear_pointer(&w->preedit, g_free);
            if (ev->edit.text && *ev->edit.text &&
                g_utf8_validate(ev->edit.text, -1, NULL)) {
                w->preedit = g_strdup(ev->edit.text);
                w->preedit_caret = ev->edit.length > 0
                    ? ev->edit.start + ev->edit.length : ev->edit.start;
            }
            mark_dirty(w);
            return;
        }
        ns_page_view_text_editing(w->view, ev->edit.text, ev->edit.start,
                                  ev->edit.length);
        return;
    case SDL_EVENT_TEXT_INPUT:
        if (w->address_active || w->find_active) {
            g_clear_pointer(&w->preedit, g_free);
            feed_nk_text(w, ev);
            return;
        }
        ns_page_view_text_input(w->view, ev->text.text);
        return;
    case SDL_EVENT_DROP_BEGIN:
        if (w->drop_paths)
            g_string_free(w->drop_paths, TRUE);
        w->drop_paths = g_string_new(NULL);
        return;
    case SDL_EVENT_DROP_FILE:
        if (!w->drop_paths)
            w->drop_paths = g_string_new(NULL);
        if (ev->drop.data && *ev->drop.data) {
            if (w->drop_paths->len)
                g_string_append_c(w->drop_paths, '\n');
            g_string_append(w->drop_paths, ev->drop.data);
        }
        return;
    case SDL_EVENT_DROP_COMPLETE:
        if (w->drop_paths && w->drop_paths->len) {
            float x = ev->drop.x * u, y = ev->drop.y * u;
            if (!w->chromeless_mode && y < TB_H) {
                /* Dropped on the toolbar: open the first file. */
                char *first = g_strndup(w->drop_paths->str,
                                        strcspn(w->drop_paths->str, "\n"));
                window_load(w, first);
                g_free(first);
            } else {
                ns_page_view_drop_files(w->view, x * (float)w->ui_scale,
                                        y * (float)w->ui_scale,
                                        g_strdup(w->drop_paths->str));
            }
        }
        if (w->drop_paths) {
            g_string_free(w->drop_paths, TRUE);
            w->drop_paths = NULL;
        }
        return;
    default:
        return;
    }
}

/* ---- color scheme and media ---------------------------------------------------- */

static void
apply_color_scheme(gboolean reload)
{
    ns_color_scheme_pref pref = ns_config_get()->color_scheme;
    gboolean dark = pref == NS_COLOR_SCHEME_PREF_DARK ||
                    (pref != NS_COLOR_SCHEME_PREF_LIGHT &&
                     SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK);
    ns_ui_set_dark(dark);
    for (GList *l = g_app.windows; l; l = l->next) {
        NsWindow *w = l->data;
        ns_nk_apply_theme(w->nk, ns_ui_theme());
        mark_dirty(w);
    }
    ns_css_color_scheme want = dark ? NS_CSS_COLOR_SCHEME_DARK
                                    : NS_CSS_COLOR_SCHEME_LIGHT;
    if (want == ns_css_get_color_scheme())
        return;
    ns_css_set_color_scheme(want);
    if (!reload)
        return;
    for (GList *l = g_app.windows; l; l = l->next) {
        NsWindow *w = l->data;
        if (ns_page_view_url(w->view))
            ns_page_view_reload(w->view);
    }
}

/* Feeds display size, density, pointer and reduced-motion into CSS media queries. */
static void
configure_media_inputs(void)
{
    ns_css_media_device device = {
        .width = 1920,
        .height = 1080,
        .resolution_dppx = 1,
        .color_bits = 8,
        .pointer = NS_CSS_MEDIA_POINTER_FINE,
        .any_pointer = NS_CSS_MEDIA_POINTER_FINE,
        .hover = TRUE,
        .any_hover = TRUE,
        .update = NS_CSS_MEDIA_UPDATE_FAST,
    };
    SDL_DisplayID display = SDL_GetPrimaryDisplay();
    SDL_Rect bounds;
    if (display && SDL_GetDisplayBounds(display, &bounds)) {
        float scale = SDL_GetDisplayContentScale(display);
        if (!(scale > 0)) scale = 1.0f;
        device.width = bounds.w;
        device.height = bounds.h;
        device.resolution_dppx = scale;
    }
    ns_css_set_media_device(&device);
    ns_reduced_motion_pref motion = ns_config_get()->reduced_motion;
    ns_css_set_reduced_motion(motion == NS_REDUCED_MOTION_PREF_REDUCE
                                  ? NS_CSS_REDUCED_MOTION_REDUCE
                                  : NS_CSS_REDUCED_MOTION_NO_PREFERENCE);
}

/* ---- windows ------------------------------------------------------------------- */

static NsWindow *
window_for_id(SDL_WindowID id)
{
    for (GList *l = g_app.windows; l; l = l->next) {
        NsWindow *w = l->data;
        if (w->id == id)
            return w;
    }
    return NULL;
}

static NsWindow *
window_new(const char *url, gboolean private_mode, gboolean chromeless_mode)
{
    int ww = g_app.init_w > 0 ? g_app.init_w : 1200;
    int wh = g_app.init_h > 0 ? g_app.init_h : 820;
    /* The default size fits the screen, less its taskbar and a margin
     * for the window's frame: on an 800x600 or 1024x768 screen, as an
     * old PC or Windows XP has, 1200x820 would put the chrome off it. */
    SDL_Rect usable;
    gboolean fitted = FALSE;
    if (g_app.init_w <= 0 && g_app.init_h <= 0 &&
        SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &usable)) {
        int mw = usable.w - 16, mh = usable.h - 40;
        if (mw >= 320 && ww > mw) ww = mw;
        if (mh >= 240 && wh > mh) wh = mh;
        fitted = ww == mw || wh == mh;
    }
    SDL_WindowFlags wflags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (chromeless_mode) wflags |= SDL_WINDOW_BORDERLESS;
    /* SDL's OpenGL renderer, its first choice where there is no Direct3D
     * or Metal, draws only in a window made for OpenGL. Given another, it
     * replaces it, and on X11 the first window shows for a moment before
     * the second takes its place. So the window is made for OpenGL from
     * the start, unless SDL will draw with something else: Direct3D or
     * Metal, or the renderer the render_driver setting names, which would
     * then have to replace an OpenGL window. Where OpenGL cannot be had
     * at all, the window is made without it, for the software renderer. */
    SDL_Window *win = NULL;
#if !defined(_WIN32) && !defined(__APPLE__)
    const char *driver = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    if (!driver || !*driver || SDL_strcmp(driver, "opengl") == 0)
        win = SDL_CreateWindow(brand_versioned(), ww, wh,
                               wflags | SDL_WINDOW_OPENGL);
#endif
    if (!win)
        win = SDL_CreateWindow(brand_versioned(), ww, wh, wflags);
    if (!win) {
        g_printerr("weststar: cannot open a window: %s\n", SDL_GetError());
        return NULL;
    }
    /* Fitted to the screen, the window is centred on it, so that the
     * system's placement of a new window does not push its edge off. */
    if (fitted)
        SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED,
                              SDL_WINDOWPOS_CENTERED);
    SDL_Renderer *ren = SDL_CreateRenderer(win, NULL);
    if (!ren) {
        g_printerr("weststar: cannot create a renderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        return NULL;
    }
    SDL_SetRenderVSync(ren, 1);
    SDL_Surface *icon = ns_sdl_icon_surface("weststar", 96);
    if (icon) {
        SDL_SetWindowIcon(win, icon);
        SDL_DestroySurface(icon);
    }
    NsWindow *w = g_new0(NsWindow, 1);
    w->win = win;
    w->id = SDL_GetWindowID(win);
    w->ren = ren;
    w->private_mode = private_mode;
    w->chromeless_mode = chromeless_mode;
    w->nk = ns_nk_new();
    w->view = ns_page_view_new(ren);
    ns_page_view_set_private(w->view, private_mode);
    ns_page_view_set_notify(w->view, on_view, w);
    g_app.windows = g_list_append(g_app.windows, w);
    ns_sdl_start_text_input(win, FALSE);
    update_geometry(w);
    update_title(w);
    if (url && *url)
        window_load(w, url);
    return w;
}

static void
window_close(NsWindow *w)
{
    if (!w || w->closing)
        return;
    w->closing = TRUE;
    g_app.windows = g_list_remove(g_app.windows, w);
    if (w->note_timer)
        ns_loop_source_remove(w->note_timer);
    if (w->page_notice_timer)
        ns_loop_source_remove(w->page_notice_timer);
    ns_page_view_close(w->view);
    ns_nk_free(w->nk);
    if (w->cursor)
        SDL_DestroyCursor(w->cursor);
    SDL_StopTextInput(w->win);
    SDL_DestroyRenderer(w->ren);
    SDL_DestroyWindow(w->win);
    if (w->drop_paths)
        g_string_free(w->drop_paths, TRUE);
    g_free(w->preedit);
    g_free(w->ctx_link);
    g_free(w->status);
    g_free(w->status_note);
    g_free(w->page_notice);
    g_free(w->cursor_name);
    g_free(w);
    if (!g_app.windows)
        ns_sdl_loop_quit();
}

/* Tells SDL where the caret is, for the input method's candidate window. */
static void
place_text_input(NsWindow *w)
{
    double x, y, h;
    gboolean secret = FALSE;
    if (w->address_active || w->find_active) {
        x = w->edit_caret.x * w->ui_scale;
        y = w->edit_caret.y * w->ui_scale;
        h = w->edit_caret.h * w->ui_scale;
    } else if (!ns_page_view_caret(w->view, &x, &y, &h, &secret)) {
        return;
    }
    if (secret != w->text_secret) {
        w->text_secret = secret;
        restart_text_input(w);
    }
    SDL_Rect r = { (int)(x / w->density), (int)(y / w->density), 1,
                   MAX(1, (int)(h / w->density)) };
    if (memcmp(&r, &w->text_area, sizeof r) == 0)
        return;
    w->text_area = r;
    SDL_SetTextInputArea(w->win, &r, 0);
}

static void
window_present(NsWindow *w)
{
    if (w->chrome_dirty || w->nk_open)
        build_chrome(w);
    place_text_input(w);
    if (!w->needs_present)
        return;
    w->needs_present = FALSE;
    const NsUiTheme *t = ns_ui_theme();
    SDL_SetRenderDrawColor(w->ren, (Uint8)(t->toolbar.r * 255),
                           (Uint8)(t->toolbar.g * 255),
                           (Uint8)(t->toolbar.b * 255), 255);
    SDL_RenderClear(w->ren);
    ns_page_view_present(w->view);
    ns_nk_present(w->nk, w->ren);
    ns_guitest_present(w->ren);
    SDL_RenderPresent(w->ren);
}

/* ---- the loop ------------------------------------------------------------------ */

static gboolean
on_event(const SDL_Event *ev, gpointer user_data)
{
    (void)user_data;
    switch (ev->type) {
    case SDL_EVENT_QUIT:
        return FALSE;
    case SDL_EVENT_SYSTEM_THEME_CHANGED:
        apply_color_scheme(TRUE);
        return TRUE;
    case SDL_EVENT_RENDER_DEVICE_RESET:
    case SDL_EVENT_RENDER_TARGETS_RESET:
        for (GList *l = g_app.windows; l; l = l->next) {
            NsWindow *w = l->data;
            ns_page_view_device_reset(w->view);
            ns_nk_device_reset(w->nk);
            mark_dirty(w);
        }
        return TRUE;
    default:
        break;
    }
    SDL_Window *sw = SDL_GetWindowFromEvent(ev);
    NsWindow *w = sw ? window_for_id(SDL_GetWindowID(sw)) : NULL;
    if (w)
        window_event(w, ev);
    return TRUE;
}

static void
on_idle(gpointer user_data)
{
    (void)user_data;
    GList *copy = g_list_copy(g_app.windows);
    for (GList *l = copy; l; l = l->next)
        if (g_list_find(g_app.windows, l->data))
            window_present(l->data);
    g_list_free(copy);
}

/* With --ignore-certificate-errors, asks before the first connection is made. */
static gboolean
confirm_ignored_cert_errors(void)
{
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, ns_i18n("Quit") },
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, ns_i18n("Continue") },
    };
    const SDL_MessageBoxData box = {
        .flags = SDL_MESSAGEBOX_WARNING,
        .title = ns_i18n("Certificate errors are being ignored"),
        .message = ns_i18n(
            "Weststar was started with --ignore-certificate-errors. Pages "
            "whose certificate is self-signed, expired or otherwise not "
            "trusted will open, marked \"Not secure\" in the address bar.\n\n"
            "Anyone between you and such a server can read and change what "
            "it sends. Use this only for servers you control."),
        .numbuttons = 2,
        .buttons = buttons,
    };
    int choice = 0;
    if (!SDL_ShowMessageBox(&box, &choice))
        return TRUE;
    return choice == 1;
}

static void
clear_cache_dir(const char *name, gint64 min_age_s)
{
    char *dir = g_build_filename(ns_fs_user_cache_dir(), NS_APP_DIR_NAME, name,
                                 NULL);
    gint64 cutoff = ns_time_real_us() / G_USEC_PER_SEC - min_age_s;
    GQueue *stack = g_queue_new();
    GPtrArray *dirs = g_ptr_array_new_with_free_func(g_free);
    g_queue_push_head(stack, g_strdup(dir));
    guint guard = 0;
    while (!g_queue_is_empty(stack) && guard++ < 100000) {
        char *d = g_queue_pop_head(stack);
        NsDir *gd = ns_dir_open(d);
        if (gd) {
            const char *e;
            while ((e = ns_dir_read_name(gd))) {
                char *child = g_build_filename(d, e, NULL);
                if (ns_fs_test(child, NS_FS_TEST_IS_SYMLINK) ||
                    !ns_fs_test(child, NS_FS_TEST_IS_DIR)) {
                    NsFsStat st;
                    if (min_age_s <= 0 ||
                        (ns_fs_stat(child, &st) == 0 && st.mtime < cutoff))
                        ns_fs_unlink(child);
                    g_free(child);
                } else {
                    g_queue_push_head(stack, child);
                }
            }
            ns_dir_close(gd);
        }
        g_ptr_array_add(dirs, d);
    }
    for (guint i = dirs->len; i > 1; i--)
        ns_fs_rmdir(g_ptr_array_index(dirs, i - 1));
    g_queue_free_full(stack, g_free);
    g_ptr_array_free(dirs, TRUE);
    g_free(dir);
}

/* Prunes object caches (all at exit, else older than an hour). */
static void
clear_http_caches(gboolean at_exit)
{
    static const char *const dirs[] = { "cache", "jsbc", "webfonts", "frames" };
    for (gsize i = 0; i < G_N_ELEMENTS(dirs); i++)
        clear_cache_dir(dirs[i], at_exit ? 0 : 3600);
}

int
ns_sdl_app_run(const char *startup_url, gboolean private_mode,
               gboolean chromeless_mode)
{
    clear_http_caches(FALSE);
    setlocale(LC_NUMERIC, "C");
    SDL_SetAppMetadata(NS_BRAND_NAME, NS_VERSION, NS_APP_ID);
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    /* The browser draws the text being composed, the system its candidates. */
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        g_printerr("weststar: cannot initialize SDL video: %s\n", SDL_GetError());
        return 1;
    }
#ifndef NS_SDL2
    /* Not on X11: SDL3 takes the text from XIM there, where IBus does not
     * tell when it is cancelled.  The input method shows it at the caret. */
    if (g_strcmp0(SDL_GetCurrentVideoDriver(), "x11") == 0)
        SDL_ResetHint(SDL_HINT_IME_IMPLEMENTED_UI);
#endif
    ns_history_init();
    g_app.bookmarks = ns_bookmarks_load();
    const ns_config *cfg = ns_config_get();
    g_app.home_url = g_strdup(cfg && cfg->home_url && *cfg->home_url
                              ? cfg->home_url : "about:start");
    g_app.private_mode = private_mode;
    configure_media_inputs();
    apply_color_scheme(FALSE);

    int status = 0;
    if (!ns_net_ignore_cert_errors() || confirm_ignored_cert_errors()) {
        gboolean crashed = ns_crashmark_open();
        NsWindow *w = window_new(startup_url ? startup_url : g_app.home_url,
                                 private_mode, chromeless_mode);
        if (!w) {
            status = 1;
        } else {
            if (crashed)
                show_page_notice(w, ns_i18n("Weststar crashed the last time it ran."),
                                 NS_CRASH_NOTE_SECONDS);
            ns_guitest_start(w->win);
            ns_sdl_loop_run(on_event, on_idle, NULL);
        }
    }
    while (g_app.windows)
        window_close(g_app.windows->data);
    ns_crashmark_close();
    ns_audio_shutdown();
    if (g_app.bookmarks)
        ns_bookmarks_free(g_app.bookmarks);
    g_free(g_app.home_url);
    clear_http_caches(TRUE);
    SDL_Quit();
    return status;
}
