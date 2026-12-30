/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "page.h"
#include "weststar_net.h"
#include "html.h"
#include "render.h"
#include "paint.h"
#include "net.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    ns_node *doc;
    ns_box *box;
    GHashTable *styles;
    ns_css_stylesheet *sheet;
    char base[URL_CAP];
} Page;

static void clear_page(Page *p)
{
    if (p->box) {
        ns_paint_3d_invalidate();
        ns_box_free(p->box);
    }
    if (p->styles) g_hash_table_destroy(p->styles);
    if (p->sheet) ns_css_stylesheet_free(p->sheet);
    if (p->doc) ns_node_free(p->doc);
    memset(p, 0, sizeof *p);
}

static int layout(Page *page, char *html, int n, const char *url)
{
    page->doc = ns_html_parse_with_scripting(html, n, FALSE);
    if (!page->doc) return 0;
    strcpy(page->base, url);
    ns_node *base = ns_node_find_first_element(page->doc, "base");
    if (base) {
        char *resolved = ns_url_resolve(url, ns_element_get_attr(base, "href"));
        if (resolved && strlen(resolved) < sizeof page->base) strcpy(page->base, resolved);
        g_free(resolved);
    }
    ns_css_set_doc_base(page->base);
    ns_node *style = ns_node_find_first_element(page->doc, "style");
    if (style) {
        char *text = ns_node_collect_all_text_len(style, NULL);
        if (text) page->sheet = ns_css_stylesheet_parse(text, -1);
        g_free(text);
    }
    const ns_css_stylesheet *sheets[] = {page->sheet};
    ns_render_ctx c = {
        .doc = page->doc, .viewport_width = WIDTH, .viewport_height = HEIGHT,
        .zoom = 1, .base_url = page->base,
        .sheets = sheets, .n_sheets = page->sheet ? 1 : 0
    };
    page->styles = ns_render_relayout(&c, &page->box);
    return page->box && page->styles;
}

static int paint(Reader *r, Page *p, int offset)
{
    SDL_Surface *frame = r->frame;
    gfx_surface_t *s = gfx_image_surface_create_for_data(frame->pixels, GFX_FORMAT_ARGB32,
                                                         WIDTH, HEIGHT, frame->pitch);
    gfx_t *g = gfx_create(s);
    gfx_set_source_rgb(g, 1, 1, 1);
    gfx_paint(g);
    gfx_translate(g, 0, -offset);
    ns_box_set_hit_viewport(0, offset);
    ns_paint_set_device_viewport(0, 0, WIDTH, HEIGHT);
    ns_paint(g, p->box, NULL);
    ns_paint_clear_device_viewport();
    gfx_surface_flush(s);
    int ok = !gfx_status(g) && !gfx_surface_status(s);
    gfx_destroy(g);
    gfx_surface_destroy(s);
    if (!ok) {
        strcpy(r->message, "Page drawing failed.");
        r->error = -14;
        ns_box_set_hit_viewport(0, r->scroll);
    }
    r->painted = ok;
    return ok;
}

static void navigate(Reader *r, Page *p, int op)
{
    static char history[12][URL_CAP];
    static unsigned count;
    static char html[128 * 1024];
    const char *target = r->request;
    if (op == FOLLOW) {
        int y = r->y + r->scroll;
        const char *href = NULL;
        for (const ns_node *a = ns_box_hit_dom(p->box, r->x, y); a && !href; a = a->parent)
            if (ns_node_is_element_named(a, "a")) href = ns_element_get_attr(a, "href");
        if (!href) href = ns_box_hit_link(p->box, r->x, y);
        if (!href || !*href) return;
        target = href;
    } else if (op == BACK) {
        if (!count) return;
        target = history[count-1];
    }
    char *url = ns_url_resolve(op == FOLLOW ? p->base : NULL, target);
    if (url) url[strcspn(url, "#")] = 0;
    if (!url || strlen(url) >= URL_CAP || strncmp(url, "http://", 7)) {
        strcpy(r->message, "Only plain HTTP pages are supported.");
        r->error = WS_NET_INVALID;
        g_free(url);
        return;
    }
    int n = ws_fetch(url, html, sizeof html);
    if (n <= 0) {
        snprintf(r->message, sizeof r->message, "Page unavailable (HTTP transport %d)", n);
        r->error = n ? n : -12;
        g_free(url);
        return;
    }
    Page next = {0};
    if (!layout(&next, html, n, url)) {
        clear_page(&next);
        ns_css_set_doc_base(p->base);
        strcpy(r->message, "Could not lay out this page.");
        r->error = -13;
        g_free(url);
        return;
    }
    /* Keep the visible document and its hit targets together on failure. */
    if (!paint(r, &next, 0)) {
        clear_page(&next);
        ns_css_set_doc_base(p->base);
        g_free(url);
        return;
    }
    if (op == BACK) --count;
    else if (r->loaded && strcmp(r->url, url)) {
        if (count == 12) {
            memmove(history, history + 1, 11 * URL_CAP);
            --count;
        }
        strcpy(history[count++], r->url);
    }
    clear_page(p);
    *p = next;
    strcpy(r->url, url);
    g_free(url);
    r->loaded = n;
    r->scroll = 0;
    double bottom = ns_box_max_bottom(p->box, p->box->content_height);
    r->limit = bottom > HEIGHT ? (int)fmin(1000000, ceil(bottom - HEIGHT)) : 0;
    r->message[0] = 0;
}

int page_worker(void *arg)
{
    Reader *r = arg;
    Page p = {0};
    for (;;) {
        int op = SDL_AtomicGet(&r->command);
        if (op == STOP) break;
        if (op == IDLE) { SDL_Delay(0); continue; }
        r->error = 0;
        r->message[0] = 0;
        r->painted = 0;
        if (op == SCROLL) {
            int offset = SDL_clamp(r->scroll + r->delta, 0, r->limit);
            if (paint(r, &p, offset)) r->scroll = offset;
        } else {
            navigate(r, &p, op);
        }
        SDL_AtomicSet(&r->command, IDLE);
    }
    clear_page(&p);
    return 0;
}
