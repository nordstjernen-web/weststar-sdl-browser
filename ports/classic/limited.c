/* SPDX-License-Identifier: GPL-3.0-or-later
 * Static HTML reader profile. No script context, media players, image cache
 * or downloadable fonts. Only the native navigation handler may fetch. */
#include "render.h"
#include "video.h"
#include "mse.h"
#include "net.h"
#include "font.h"
#include "image.h"
#include <lexbor/url/url.h>
#include <string.h>

static lxb_status_t append_url(const lxb_char_t *s, size_t n, void *context)
{
    g_string_append_len(context, (const char *)s, n);
    return LXB_STATUS_OK;
}

char *ns_url_resolve(const char *base, const char *href)
{
    if (!href) return NULL;
    lxb_url_parser_t parser;
    if (lxb_url_parser_init(&parser, NULL) != LXB_STATUS_OK) return NULL;
    char *result = NULL;
    lxb_url_t *parent = NULL;
    if (base && *base) {
        parent = lxb_url_parse(&parser, NULL, (const lxb_char_t *)base, strlen(base));
        if (!parent) goto done;
        lxb_url_parser_clean(&parser);
    }
    lxb_url_t *url = lxb_url_parse(&parser, parent, (const lxb_char_t *)href, strlen(href));
    if (url) {
        GString *s = g_string_new(NULL);
        if (lxb_url_serialize(url, append_url, s, false) == LXB_STATUS_OK)
            result = g_string_free(s, FALSE);
        else
            g_string_free(s, TRUE);
    }
done:
    lxb_url_parser_memory_destroy(&parser);
    lxb_url_parser_destroy(&parser, false);
    return result;
}

gboolean ns_url_is_valid_absolute(const char *url)
{
    if (!url || strpbrk(url, " \t\r\n\f")) return FALSE;
    char *full = ns_url_resolve(NULL, url);
    if (!full) return FALSE;
    g_free(full);
    return TRUE;
}

ns_fetch_verdict ns_fetch_policy_check(const ns_fetch_policy *policy,
    ns_fetch_destination dest, const char *document, const char *url, char **upgrade)
{
    if (upgrade) *upgrade = NULL;
    return NS_FETCH_BLOCKED_SCHEME;
}

gboolean ns_fetch_verdict_blocks(ns_fetch_verdict v) { return TRUE; }
gboolean ns_data_url_decode(const char *url, GByteArray *out, guint64 budget,
                            char **mime, gboolean *too_large)
{
    if (mime) *mime = NULL;
    if (too_large) *too_large = FALSE;
    return FALSE;
}

gboolean ns_font_available(void) { return FALSE; }
guint ns_font_generation(void) { return 0; }
void ns_font_request(const char *family, const char *src, const char *base,
                     ns_fetch_policy *policy) {}
void ns_image_cache_begin_generation(ns_image_cache *cache) {}
void ns_image_cache_collect(ns_image_cache *cache) {}
ns_image *ns_image_cache_peek(ns_image_cache *cache, const char *url) { return NULL; }
ns_image *ns_image_cache_insert_encoded(ns_image_cache *cache, const char *url,
                                       const guchar *data, gsize len) { return NULL; }
gboolean ns_image_supports_mime(const char *mime) { return FALSE; }

ns_fetch_policy *ns_js_fetch_policy(ns_js *js, const ns_node *node) { return NULL; }
void ns_js_set_layout_root(ns_js *js, const ns_box *box) {}
void ns_js_set_style_table(ns_js *js, GHashTable *styles) {}
gfx_surface_t *ns_js_canvas_surface(ns_js *js, const ns_node *n) { return NULL; }
const ns_image *ns_js_image_for_node(ns_js *js, const ns_node *n) { return NULL; }

gboolean ns_mse_type_supported(const char *type) { return FALSE; }
gboolean ns_video_stream_is_mse(const ns_video_stream *stream) { return FALSE; }
ns_video_layer *ns_video_stream_layer(const ns_video_stream *stream) { return NULL; }
gboolean ns_media_controls_layout(const ns_node *el, double x, double y,
                                  double w, double h, ns_media_controls_rect *out)
{
    return FALSE;
}
void ns_media_controls_get(ns_js *js, const ns_node *el, ns_media_controls_state *out)
{
    if (out) memset(out, 0, sizeof *out);
}
