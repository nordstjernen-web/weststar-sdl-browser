/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "html.h"
#include "quickjs_compat.h"
#include <string.h>

/* Test fixture only. No external code, files, network, or credentials.
 * Never use this deterministic callback in a browsing context. */
static int fixture_bytes(void *opaque, uint8_t *buf, size_t len)
{
    (void)opaque;
    memset(buf, 0x5a, len);
    return 0;
}

/* Evaluate a fixed expression with Weststar's context and compiler, and
 * hand its result back to the DOM. There is no browser global here. */
bool weststar_js_probe(ns_node *doc)
{
    static const char script[] =
        "['HTML', 'DOM', 'QuickJS', 'SDL 2', 'QuickDraw'].join('   /   ')";
    ns_node *label = ns_node_find_first_element(doc, "small");
    if (!label || !label->first_child || label->first_child->kind != NS_NODE_TEXT)
        return false;
    JSRuntimeOptions options = {
        .version = JS_RUNTIME_OPTIONS_VERSION, .random_bytes = fixture_bytes
    };
    JSRuntime *rt = JS_NewRuntime3(&options);
    if (!rt) return false;
    JS_SetMemoryLimit(rt, 4 * 1024 * 1024);
    JS_SetMaxStackSize(rt, 64 * 1024);
    JSContext *ctx = JS_NewContext(rt);
    bool ok = false;
    if (ctx) {
        JSValue v = ns_js_eval_without_source(ctx, script, sizeof script - 1, "fixture.js");
        if (JS_IsString(v)) {
            const char *s = JS_ToCString(ctx, v);
            if (s) {
                if (!strcmp(s, "HTML   /   DOM   /   QuickJS   /   SDL 2   /   QuickDraw")) {
                    ns_node_replace_text_owned(label->first_child, g_strdup(s));
                    ok = true;
                }
                JS_FreeCString(ctx, s);
            }
        }
        JS_FreeValue(ctx, v);
        JS_FreeContext(ctx);
    }
    JS_FreeRuntime(rt);
    return ok;
}
