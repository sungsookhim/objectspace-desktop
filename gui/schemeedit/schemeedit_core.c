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

/* ---- .osdscheme files */

char *se_file_write(const se_values *s, const char *title, const char *base)
{
    size_t cap = 256 + strlen(title ? title : "");
    for (size_t i = 0; i < se_nprops; i++) cap += strlen(se_props[i].key) + strlen(s->v[i] ? s->v[i] : "") + 2;
    char *out = malloc(cap), *o = out;
    o += sprintf(o, "%s\ntitle=%s\nbase=%s\n", SE_FILE_HEAD, title ? title : "", base ? base : "classic");
    for (size_t i = 0; i < se_nprops; i++) o += sprintf(o, "%s=%s\n", se_props[i].key, s->v[i] ? s->v[i] : "");
    return out;
}

static void trim(char *t)
{
    size_t l = strlen(t);
    while (l && (t[l - 1] == ' ' || t[l - 1] == '\t' || t[l - 1] == '\r')) t[--l] = 0;
    size_t b = strspn(t, " \t");
    if (b) memmove(t, t + b, l - b + 1);
}

static void named(char *sk, size_t sn, const char *what)
{
    size_t l = strlen(sk);
    if (l + 1 < sn) snprintf(sk + l, sn - l, "%s%s", l ? ", " : "", what);
}

bool se_file_read(const char *text, se_base_fn base_values, se_values *out, char *title, size_t tn, char *skipped, size_t sn)
{
    if (tn) title[0] = 0;
    if (sn) skipped[0] = 0;
    char base[64] = "classic";
    /* the base first (wherever it is): what the file does not give */
    for (const char *p = text; p && *p;) {
        size_t l = strcspn(p, "\n");
        char line[512];
        snprintf(line, sizeof line, "%.*s", (int)(l < sizeof line - 1 ? l : sizeof line - 1), p);
        trim(line);
        if (!strncmp(line, "base", 4)) {
            char *eq = strchr(line, '=');
            if (eq) { char v[64]; snprintf(v, sizeof v, "%s", eq + 1); trim(v); for (char *c = v; *c; c++) *c = (char)tolower((unsigned char)*c); if (*v) snprintf(base, sizeof base, "%s", v); }
        }
        p += l + (p[l] == '\n');
    }
    const char *bv = base_values ? base_values(base) : NULL;
    if (!bv) { named(skipped, sn, "base (not a scheme of Objectspace's own)"); bv = base_values ? base_values("classic") : NULL; }
    se_values_read(out, bv ? bv : "");
    int given = 0;
    for (const char *p = text; p && *p;) {
        size_t l = strcspn(p, "\n");
        char line[512];
        snprintf(line, sizeof line, "%.*s", (int)(l < sizeof line - 1 ? l : sizeof line - 1), p);
        p += l + (p[l] == '\n');
        trim(line);
        if (!*line || *line == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) { named(skipped, sn, line); continue; }
        *eq = 0;
        char *k = line, *v = eq + 1;
        trim(k);
        trim(v);
        for (char *c = k; *c; c++) *c = (char)tolower((unsigned char)*c);
        if (!strcmp(k, "title")) { if (tn) snprintf(title, tn, "%s", v); continue; }
        if (!strcmp(k, "base")) continue;
        if (!se_prop_of(k)) { named(skipped, sn, k); continue; }
        if (!se_set(out, k, v)) { char w[160]; snprintf(w, sizeof w, "%s (%s)", k, v); named(skipped, sn, w); continue; }
        given++;
    }
    if (!given) { if (sn) snprintf(skipped, sn, "not a scheme: no colour, size or style in it"); return false; }
    return true;
}

const char *se_base_for(const se_values *s)
{
    double f[3];
    return se_color(se_get(s, "face"), f) && se_luminance(f) < 0.18 ? "dark" : "classic";
}

/* ---- the quick start */

static void mixc(const double a[3], const double b[3], double t, double out[3])
{
    for (int i = 0; i < 3; i++) out[i] = a[i] + (b[i] - a[i]) * t;
}

static double ratio(const double a[3], const double b[3])
{
    double la = se_luminance(a), lb = se_luminance(b);
    return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

static const double BLACK[3] = { 0, 0, 0 }, WHITE[3] = { 1, 1, 1 };

/* Black or white: whichever reads better on every one of bg[0..n). */
static const double *best_text(const double (*bg)[3], int n)
{
    double mb = 99, mw = 99;
    for (int i = 0; i < n; i++) { mb = fmin(mb, ratio(BLACK, bg[i])); mw = fmin(mw, ratio(WHITE, bg[i])); }
    return mb >= mw ? BLACK : WHITE;
}

/* c moved towards black or white (whichever helps) until it reads on bg. */
static void ensure(const double c[3], const double bg[3], double want, double out[3])
{
    const double one[1][3] = { { bg[0], bg[1], bg[2] } };
    const double *to = best_text(one, 1);
    double t = 0;
    mixc(c, to, t, out);
    while (ratio(out, bg) < want && t < 1) { t = fmin(1, t + 0.05); mixc(c, to, t, out); }
}

static void grey_of(const double c[3], double out[3])
{
    double v = pow(se_luminance(c), 1 / 2.2);
    out[0] = out[1] = out[2] = v;
}

static void put(se_values *s, const char *key, const double c[3])
{
    char h[8];
    snprintf(h, sizeof h, "#%02x%02x%02x", (int)lround(fmin(1, fmax(0, c[0])) * 255), (int)lround(fmin(1, fmax(0, c[1])) * 255),
             (int)lround(fmin(1, fmax(0, c[2])) * 255));
    se_set(s, key, h);
}

bool se_derive(se_values *out, const char *face, const char *accent, const char *desktop, const se_values *style)
{
    double F[3], A[3], D[3];
    if (!se_color(face, F) || !se_color(accent, A) || !se_color(desktop, D)) return false;
    se_values_read(out, "");
    /* from the style: sizes, frame style, buttons, the Dialogs font; Classic's if none */
    static const char *const kept[] = { "font_px", "border", "title_h", "button_w", "button_h", "frame_style", "title_buttons", "font_dialogs" };
    se_values_read(out, "font_px=13;border=4;title_h=22;button_w=18;button_h=16;frame_style=raised;title_buttons=warp 4;font_dialogs=;");
    for (size_t i = 0; style && i < sizeof kept / sizeof *kept; i++) se_set(out, kept[i], se_get(style, kept[i]));
    /* the urgent colours and the meters (Classic's and Dark's are the same) */
    se_values_read(out, "urgent_bg=#ffedd9;urgent_text=#b30000;meter_cpu=#33b34d;meter_memory=#4073d9;meter_disk=#d98c26;meter_network=#9959cc;bar=;bar_text=;");
    bool dk = se_luminance(F) < 0.18;
    double c[3], bg[3], tx[3], t2[3];
    put(out, "face", F);
    mixc(F, WHITE, dk ? 0.25 : 0.6, c); put(out, "light", c);
    mixc(F, BLACK, dk ? 0.45 : 0.4, c); put(out, "shadow", c);
    mixc(F, BLACK, dk ? 0.75 : 0.7, c); put(out, "dark", c);
    if (dk) mixc(F, BLACK, 0.35, bg); else mixc(F, WHITE, 0.85, bg);
    put(out, "client_bg", bg);
    mixc(bg, F, 0.25, c); put(out, "alt_row", c);
    double both[2][3] = { { F[0], F[1], F[2] }, { bg[0], bg[1], bg[2] } };
    memcpy(tx, best_text(both, 2), sizeof tx);
    put(out, "text", tx);
    put(out, "cursor", tx);
    put(out, "menu_text", tx);
    mixc(tx, F, 0.5, c); put(out, "disabled_text", c);
    mixc(bg, F, 0.5, c); put(out, "placeholder", c);
    put(out, "menu_bg", F);
    const double *on_a = best_text((const double (*)[3])A, 1);
    put(out, "selection", A); put(out, "selection_text", on_a);
    put(out, "title_active", A); put(out, "title_text", on_a);
    put(out, "menu_hilite", A); put(out, "menu_hilite_text", on_a);
    double ti[3];
    grey_of(A, c);
    mixc(c, F, 0.5, ti);
    put(out, "title_inactive", ti);
    mixc(best_text((const double (*)[3])ti, 1), ti, 0.3, c);
    ensure(c, ti, 3, t2);
    put(out, "title_text_inactive", t2);
    ensure(A, bg, 4.5, c); put(out, "shadow_text", c);
    put(out, "desktop", D);
    const double *on_d = best_text((const double (*)[3])D, 1);
    put(out, "desktop_title", on_d);
    mixc(A, on_d, 0.6, c);
    ensure(c, D, 4.5, t2);
    put(out, "desktop_shadow_title", t2);
    if (dk) mixc(A, BLACK, 0.7, c); else mixc(A, WHITE, 0.88, c);
    put(out, "tooltip_bg", c);
    put(out, "tooltip_text", best_text((const double (*)[3])c, 1));
    return true;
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
