/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "html.h"
#include <string.h>

int weststar_html_probe(void)
{
    ns_node *doc = ns_html_parse("<p id='probe'>A &amp; B<p>Next", -1);
    if (!doc) return 0;

    ns_node *p = ns_node_find_by_id(doc, "probe");
    int ok = ns_node_is_tag(p, NS_TAG_P) &&
             ns_node_is_tag(p->next_sibling, NS_TAG_P) &&
             p->first_child && p->first_child->kind == NS_NODE_TEXT &&
             p->first_child->text && !strcmp(p->first_child->text, "A & B");
    ns_node_free(doc);
    return ok;
}
