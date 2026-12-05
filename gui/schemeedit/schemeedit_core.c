/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Scheme Editor's model (schemeedit_core.h). */
#define _GNU_SOURCE
#include "schemeedit_core.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define C(k, l, g) { k, l, g, SE_COLOR, NULL, 0, 0 }
#define N(k, l, a, b) { k, l, "Sizes and style", SE_NUMBER, NULL, a, b }

/* In the editor's order (its list's groups); labels as the notebook's. */
const se_prop se_props[] = {
    C("face", "Face (buttons, frames)", "Window"),
    C("light", "3D light edge", "Window"),
    C("shadow", "3D shadow edge", "Window"),
    C("dark", "3D dark edge", "Window"),
    C("text", "Text", "Window"),
    C("disabled_text", "Disabled text", "Window"),
    C("client_bg", "Window background", "Window"),
    C("alt_row", "Alternate rows", "Window"),
    C("selection", "Selection", "Window"),
    C("selection_text", "Selected text", "Window"),
    C("cursor", "Text cursor", "Window"),
    C("placeholder", "Placeholder", "Window"),
    C("shadow_text", "Shadows' titles", "Window"),
    C("title_active", "Active title bar", "Title bars"),
    C("title_text", "Active title text", "Title bars"),
    C("title_inactive", "Inactive title bar", "Title bars"),
    C("title_text_inactive", "Inactive title text", "Title bars"),
    C("menu_bg", "Menu", "Menus"),
    C("menu_text", "Menu text", "Menus"),
    C("menu_hilite", "Menu highlight", "Menus"),
    C("menu_hilite_text", "Menu highlight text", "Menus"),
    C("desktop", "Desktop (no picture)", "Desktop"),
    C("desktop_title", "Icon titles on a picture", "Desktop"),
    C("desktop_shadow_title", "Shadows' titles on a picture", "Desktop"),
    C("tooltip_bg", "Tooltip", "Desktop"),
    C("tooltip_text", "Tooltip text", "Desktop"),
    C("urgent_bg", "Urgent notification", "Desktop"),
    C("urgent_text", "Urgent text", "Desktop"),
    { "bar", "TheBar and Launcher (empty: the face)", "Bars", SE_COLOR_OPT, NULL, 0, 0 },
    { "bar_text", "Their text (empty: the text)", "Bars", SE_COLOR_OPT, NULL, 0, 0 },
    C("meter_cpu", "Processor meter", "Bars"),
    C("meter_memory", "Memory meter", "Bars"),
    C("meter_disk", "Disk meter", "Bars"),
    C("meter_network", "Network meter", "Bars"),
    N("font_px", "Interface font size (pixels)", 8, 32),
    N("border", "Frame border", 0, 12),
    N("title_h", "Title bar height", 14, 48),
    N("button_w", "Title button width", 10, 48),
    N("button_h", "Title button height", 10, 48),
    { "frame_style", "Frame style", "Sizes and style", SE_CHOICE, "raised,etched,ridge,double,flat,pipe,slim pipe", 0, 0 },
    { "title_buttons", "Title-bar buttons", "Sizes and style", SE_CHOICE, "warp 4,little windows,arrows,thin lines,heavy", 0, 0 },
    { "font_dialogs", "Dialogs (e.g. 10.Sans; empty: the interface font)", "Fonts", SE_TEXT, NULL, 0, 0 },
};
const size_t se_nprops = sizeof se_props / sizeof se_props[0];
const char *const se_groups[] = { "Window", "Title bars", "Menus", "Desktop", "Bars", "Sizes and style", "Fonts" };
const size_t se_ngroups = sizeof se_groups / sizeof se_groups[0];

_Static_assert(sizeof se_props / sizeof se_props[0] <= SE_MAX_PROPS, "SE_MAX_PROPS");

static int index_of(const char *key, size_t n)
{
    for (size_t i = 0; i < se_nprops; i++)
        if (strlen(se_props[i].key) == n && !strncmp(se_props[i].key, key, n)) return (int)i;
    return -1;
}

const se_prop *se_prop_of(const char *key)
{
    int i = key ? index_of(key, strlen(key)) : -1;
    return i < 0 ? NULL : &se_props[i];
}

bool se_color(const char *hex, double rgb[3])
{
    if (!hex || hex[0] != '#' || strlen(hex) != 7) return false;
    for (int i = 1; i < 7; i++)
        if (!isxdigit((unsigned char)hex[i])) return false;
    unsigned v = (unsigned)strtoul(hex + 1, NULL, 16);
    rgb[0] = (v >> 16 & 255) / 255.0;
    rgb[1] = (v >> 8 & 255) / 255.0;
    rgb[2] = (v & 255) / 255.0;
    return true;
}

double se_luminance(const double rgb[3])
{
    double c[3];
    for (int i = 0; i < 3; i++) c[i] = rgb[i] <= 0.03928 ? rgb[i] / 12.92 : pow((rgb[i] + 0.055) / 1.055, 2.4);
    return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2];
}

double se_contrast(const char *a, const char *b)
{
    double x[3], y[3];
    if (!se_color(a, x) || !se_color(b, y)) return 0;
    double la = se_luminance(x), lb = se_luminance(y);
    if (la < lb) { double t = la; la = lb; lb = t; }
    return (la + 0.05) / (lb + 0.05);
}

/* The value as it is kept, if right for p: into out. */
static bool normal(const se_prop *p, const char *v, char *out, size_t n)
{
    double rgb[3];
    switch (p->kind) {
    case SE_COLOR_OPT:
        if (!*v) { snprintf(out, n, "%s", ""); return true; }
        /* fall through */
    case SE_COLOR:
        if (!se_color(v, rgb)) return false;
        snprintf(out, n, "%s", v);
        for (char *c = out; *c; c++) *c = (char)tolower((unsigned char)*c);
        return true;
    case SE_NUMBER: {
        char *end;
        long x = strtol(v, &end, 10);
        while (*end == ' ') end++;
        if (!*v || *end || x < p->min || x > p->max) return false;
        snprintf(out, n, "%ld", x);
        return true;
    }
    case SE_CHOICE: {
        size_t vl = strlen(v);
        for (const char *c = p->choices; *c;) {
            size_t l = strcspn(c, ",");
            if (l == vl && !strncasecmp(c, v, l)) { snprintf(out, n, "%.*s", (int)l, c); return true; }
            c += l + (c[l] == ',');
        }
        return false;
    }
    case SE_TEXT:
        if (strchr(v, ';') || strchr(v, '\n')) return false;
        snprintf(out, n, "%s", v);
        return true;
    }
    return false;
}

const char *se_get(const se_values *s, const char *key)
{
    int i = key ? index_of(key, strlen(key)) : -1;
    return i < 0 || !s->v[i] ? "" : s->v[i];
}

bool se_set(se_values *s, const char *key, const char *value)
{
    int i = key ? index_of(key, strlen(key)) : -1;
    char nv[256];
    if (i < 0 || !value || !normal(&se_props[i], value, nv, sizeof nv)) return false;
    free(s->v[i]);
    s->v[i] = strdup(nv);
    return true;
}

void se_values_read(se_values *s, const char *desc)
{
    for (size_t i = 0; i < se_nprops; i++)
        if (!s->v[i]) s->v[i] = strdup("");
    for (const char *p = desc ? desc : ""; *p;) {
        size_t l = strcspn(p, ";");
        const char *eq = memchr(p, '=', l);
        if (eq) {
            char v[256];
            snprintf(v, sizeof v, "%.*s", (int)(l - (size_t)(eq + 1 - p)), eq + 1);
            char k[64];
            snprintf(k, sizeof k, "%.*s", (int)(eq - p), p);
            se_set(s, k, v);
        }
        p += l + (p[l] == ';');
    }
}

char *se_values_describe(const se_values *s)
{
    size_t n = 1;
    for (size_t i = 0; i < se_nprops; i++) n += strlen(se_props[i].key) + strlen(s->v[i] ? s->v[i] : "") + 2;
    char *out = malloc(n), *w = out;
    *w = 0;
    for (size_t i = 0; i < se_nprops; i++) w += sprintf(w, "%s=%s;", se_props[i].key, s->v[i] ? s->v[i] : "");
    return out;
}

char *se_values_changed(const se_values *s, const se_values *base)
{
    size_t n = 1;
    for (size_t i = 0; i < se_nprops; i++) n += strlen(se_props[i].key) + strlen(s->v[i] ? s->v[i] : "") + 2;
    char *out = malloc(n), *w = out;
    *w = 0;
    for (size_t i = 0; i < se_nprops; i++)
        if (strcmp(s->v[i] ? s->v[i] : "", base->v[i] ? base->v[i] : ""))
            w += sprintf(w, "%s=%s;", se_props[i].key, s->v[i] ? s->v[i] : "");
    return out;
}

const se_pair se_pairs[] = {
    { "text", "client_bg", "Text on the window background", 4.5, 3 },
    { "text", "face", "Text on the face", 4.5, 3 },
    { "text", "alt_row", "Text on alternate rows", 4.5, 3 },
    { "selection_text", "selection", "Selected text on the selection", 4.5, 3 },
    { "shadow_text", "client_bg", "Shadows' titles on the window background", 4.5, 3 },
    { "title_text", "title_active", "Active title text on its bar", 4.5, 3 },
    { "title_text_inactive", "title_inactive", "Inactive title text on its bar", 3, 2 },
    { "menu_text", "menu_bg", "Menu text on the menu", 4.5, 3 },
    { "menu_hilite_text", "menu_hilite", "Menu highlight text on the highlight", 4.5, 3 },
    { "tooltip_text", "tooltip_bg", "Tooltip text on the tooltip", 4.5, 3 },
    { "urgent_text", "urgent_bg", "Urgent text on its notification", 4.5, 3 },
    { "desktop_title", "desktop", "Icon titles on the desktop", 4.5, 3 },
    { "desktop_shadow_title", "desktop", "Shadows' titles on the desktop", 4.5, 3 },
    { "cursor", "client_bg", "The text cursor on the window background", 3, 2 },
    { "bar_text", "bar", "TheBar's text on TheBar", 4.5, 3 },
};
const size_t se_npairs = sizeof se_pairs / sizeof se_pairs[0];

/* A colour as shown: TheBar's empty ones the face's and the text's. */
static const char *shown(const se_values *s, const char *key)
{
    const char *v = se_get(s, key);
    if (!*v && !strcmp(key, "bar")) return se_get(s, "face");
    if (!*v && !strcmp(key, "bar_text")) return se_get(s, "text");
    return v;
}

size_t se_warnings(const se_values *s, se_warning *out, size_t max)
{
    size_t n = 0;
    for (size_t i = 0; i < se_npairs; i++) {
        double r = se_contrast(shown(s, se_pairs[i].text), shown(s, se_pairs[i].bg));
        if (r <= 0 || r >= se_pairs[i].warn) continue;
        se_warning w = { (int)i, r, r < se_pairs[i].bad };
        size_t at = n < max ? n : max;   /* (kept worst first: by how far under its mark) */
        while (at > 0 && out[at - 1].ratio / se_pairs[out[at - 1].pair].warn > r / se_pairs[i].warn) {
            if (at < max) out[at] = out[at - 1];
            at--;
        }
        if (at < max) out[at] = w;
        if (n < max) n++;
    }
    return n;
}

int se_warning_of(const se_warning *w, size_t n, const char *key)
{
    for (size_t i = 0; i < n; i++)
        if (!strcmp(se_pairs[w[i].pair].text, key) || !strcmp(se_pairs[w[i].pair].bg, key)) return (int)i;
    return -1;
}

void se_values_copy(se_values *to, const se_values *from)
{
    for (size_t i = 0; i < se_nprops; i++) {
        free(to->v[i]);
        to->v[i] = strdup(from->v[i] ? from->v[i] : "");
    }
}

void se_values_free(se_values *s)
{
    for (size_t i = 0; i < se_nprops; i++) { free(s->v[i]); s->v[i] = NULL; }
}

bool se_values_equal(const se_values *a, const se_values *b)
{
    for (size_t i = 0; i < se_nprops; i++)
        if (strcmp(a->v[i] ? a->v[i] : "", b->v[i] ? b->v[i] : "")) return false;
    return true;
}
