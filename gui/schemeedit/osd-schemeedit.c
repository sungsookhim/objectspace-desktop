/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * The Scheme Editor (0.11, v0.11-design.md 1; the owner's sheet of
 * 2026-12-04): a scheme's every property, with a preview drawn by the
 * toolkit's own painter in the scheme being edited (not the one in use):
 * a piece of desktop, an inactive window, an active one with a list, a
 * menu, a tooltip, an urgent notification, TheBar. On the right the parts,
 * grouped as the scheme's notebook: a colour edited in Edit Colour, or
 * dropped from the Colour Palette; a number or a font typed; a frame style
 * or a set of title-bar buttons chosen. Undo and redo; Save (the object's
 * properties, through osdd); Use this scheme (the Scheme Palette's choice).
 * Objectspace's own four open as a copy, saved as a new scheme.
 *
 *   osd-schemeedit [--scheme TITLE-OR-ADDRESS] [--select KEY]
 *
 * With no scheme: the one in use. OSD_DEBUG_SCHEMEEDIT: what it saves, on
 * stderr.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "cbor.h"
#include "schemeedit_core.h"
#include "term_setup.h"
#include "ui.h"

#define NUNDO 50
#define PAD 8
#define PREVIEW_NAME "~schemeedit-preview"

static const char *const builtins[] = { "Classic", "Dark", "High contrast", "Modern" };

typedef struct { char title[128], address[64]; char *values; } scheme_ref;

static struct {
    ui_app *app;
    ui_surface *win;
    term_prefs prefs;
    se_values cur, saved;      /* saved: as the object has it (a new copy: as it started) */
    se_values undo[NUNDO], redo[NUNDO];
    int nundo, nredo;
    char title[128], address[64];   /* address "": not made yet (a copy of a built-in) */
    char setup_folder[4096], palette[64], in_use[128];
    scheme_ref schemes[32];
    int nschemes;
    int sel;                   /* se_props' row chosen */
    double scroll;             /* the list's, in pixels */
    char msg[400];
    ui_dialog *dlg;
    int dlg_kind, pending;     /* pending after "Save the changes?": 1 close, 2 open another */
    int pending_open;          /* the scheme to open then */
    int pressed_btn;           /* a bottom button held: 1 Save, 2 Use, 3 Undo; 0 none */
    int hover;                 /* (step 4) the preview's part under the pointer: a property, -1 none */
    ui_rect hover_r;           /* ... where it is drawn there */
    bool info;                 /* the status line's message only says what is chosen or changed (a warning may show instead) */
    bool parts_told;           /* (debug) the parts' places written once */
    char warned[512];          /* (debug) the warnings last written */
    bool is_new;               /* (step 5) a new scheme: its first Save asks its name */
    bool quick;                /* ... from three colours: the quick start's rows at the top of the list */
    char style_like[128];      /* ... its sizes and style from this scheme */
    char pending_path[4096];   /* (step 6) the file to import after "Save the changes?" */
    bool export_at_first;      /* --export: Export... asked once the window is shown (else the dialog goes under it) */
    bool debug;
} E;

/* The quick start's rows (step 5): ids after the properties'. The three
 * colours are the scheme's own face, active title bar and desktop (what
 * se_derive puts them in), so undo needs nothing of its own. */
enum { QS_FACE = 1000, QS_ACCENT, QS_DESKTOP, QS_STYLE, QS_END };
static bool is_qs(int p) { return p >= QS_FACE && p < QS_END; }
static const char *const qs_labels[] = { "Face", "Accent", "Desktop", "Style like" };
static const char *const qs_keys[] = { "face", "title_active", "desktop", NULL };
/* the property a row shows (a quick start colour's: the one it is) */
static const char *key_of(int p) { return is_qs(p) ? qs_keys[p - QS_FACE] : p >= 0 ? se_props[p].key : NULL; }
static const char *label_of(int p) { return is_qs(p) ? qs_labels[p - QS_FACE] : p >= 0 ? se_props[p].label : ""; }

enum { D_NONE, D_ASK_SAVE, D_NUMBER, D_TEXT, D_SAVE_NEW, D_INFO, D_EXPORT, D_IMPORT };

/* ------------------------------------------------------------ geometry */

static double line_h(void) { return ceil(ui_font_line_h(UI_FONT_REGULAR)); }
static double menubar_h(void) { return line_h() + 8; }
static double row_h(void) { return line_h() + 6; }
static double bottom_h(void) { return line_h() + 16; }

static const char *const menu_titles[] = { "File", "Edit", "Help" };
#define NMENUS 3

static ui_rect menu_title_rect(int i)
{
    ui_rect c = ui_frame_client(E.win);
    double x = c.x + 6;
    for (int k = 0; k < i; k++) x += ui_text_width(UI_FONT_REGULAR, menu_titles[k]) + 18;
    return (ui_rect){ x, c.y + 2, ui_text_width(UI_FONT_REGULAR, menu_titles[i]) + 14, menubar_h() - 4 };
}

static ui_rect body(void)
{
    ui_rect c = ui_frame_client(E.win);
    double y = c.y + menubar_h() + PAD;
    return (ui_rect){ c.x + PAD, y, c.w - 2 * PAD, c.y + c.h - bottom_h() - PAD - y };
}

static ui_rect preview_rect(void)
{
    ui_rect b = body();
    double w = fmax(360, floor(b.w * 0.6));
    return (ui_rect){ b.x + 2, b.y + 2, w - 4, b.h - 4 };
}

static ui_rect list_rect(void)
{
    ui_rect b = body(), p = preview_rect();
    double x = p.x + p.w + 2 + PAD + 2;
    return (ui_rect){ x, b.y + 2, b.x + b.w - 2 - x, b.h - 4 };
}

static const char *const btn_labels[] = { "~Save", "~Use this scheme", "Undo" };
static ui_rect button_rect(int i)   /* 1..3 */
{
    ui_rect c = ui_frame_client(E.win);
    double y = c.y + c.h - bottom_h() + 4, x = c.x + PAD, h = bottom_h() - 8;
    for (int k = 1; k < i; k++) x += ui_text_width(UI_FONT_REGULAR, btn_labels[k - 1]) + 40 + 8;
    return (ui_rect){ x, y, ui_text_width(UI_FONT_REGULAR, btn_labels[i - 1]) + 40, h };
}

/* The list's rows: a group's heading, then its properties. */
typedef struct { int group; int prop; } list_row;   /* prop -1: the heading (group -1: the quick start's) */
static int rows(list_row *out, int max)
{
    int n = 0;
    if (E.quick) {
        if (n < max) out[n] = (list_row){ -1, -1 };
        n++;
        for (int q = QS_FACE; q < QS_END; q++) {
            if (n < max) out[n] = (list_row){ -1, q };
            n++;
        }
    }
    for (size_t g = 0; g < se_ngroups; g++) {
        if (n < max) out[n] = (list_row){ (int)g, -1 };
        n++;
        for (size_t i = 0; i < se_nprops; i++)
            if (!strcmp(se_props[i].group, se_groups[g])) {
                if (n < max) out[n] = (list_row){ (int)g, (int)i };
                n++;
            }
    }
    return n;
}

static double row_y_of(int prop)   /* (its top, from the list's top, unscrolled) */
{
    list_row r[128];
    int n = rows(r, 128);
    for (int k = 0; k < n; k++)
        if (r[k].prop == prop) return k * row_h();
    return 0;
}

static double list_height(void)
{
    list_row r[128];
    return rows(r, 128) * row_h();
}

static void clamp_scroll(void)
{
    ui_rect l = list_rect();
    double most = fmax(0, list_height() + 8 - l.h);
    E.scroll = fmin(most, fmax(0, E.scroll));
}

static void show_row(int prop)
{
    ui_rect l = list_rect();
    double y = row_y_of(prop) + 4;
    if (y < E.scroll) E.scroll = y - 4;
    else if (y + row_h() > E.scroll + l.h) E.scroll = y + row_h() - l.h + 4;
    clamp_scroll();
}

static int prop_at(double x, double y)
{
    ui_rect l = list_rect();
    if (!ui_rect_has(l, x, y)) return -1;
    list_row r[128];
    int n = rows(r, 128), k = (int)floor((y - l.y - 4 + E.scroll) / row_h());
    return k >= 0 && k < n ? r[k].prop : -1;
}

/* ------------------------------------------------------------ small parts */

static void damage(void) { ui_surface_damage_all(E.win); }

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(E.msg, sizeof E.msg, fmt, ap);
    va_end(ap);
    E.info = false;
    damage();
}

/* What is chosen or changed: a warning about the chosen part shows instead. */
static void say_info(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say_info(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(E.msg, sizeof E.msg, fmt, ap);
    va_end(ap);
    E.info = true;
    damage();
}

static bool dirty(void) { return !E.address[0] || !se_values_equal(&E.cur, &E.saved); }

static void set_title(void)
{
    char t[300];
    snprintf(t, sizeof t, "%s%s - Scheme Editor", dirty() && E.address[0] ? "*" : "", E.title);
    ui_window_set_title(E.win, t);
}

static void text(cairo_t *cr, ui_font f, double x, double y, const char *s, ui_color c, double max_w)
{
    ui_set_color(cr, c);
    ui_text_draw(cr, f, x, y + ui_font_ascent(f), s, max_w);
}

static bool is_builtin(const char *title)
{
    for (size_t i = 0; i < sizeof builtins / sizeof *builtins; i++)
        if (!strcasecmp(title, builtins[i])) return true;
    return false;
}

static ui_color color_of(const char *hex, ui_color dflt)
{
    double rgb[3];
    return se_color(hex, rgb) ? (ui_color){ rgb[0], rgb[1], rgb[2], 1 } : dflt;
}

/* ------------------------------------------------------------ the preview */

/* (step 4) The preview's parts, as drawn (later ones over earlier ones):
 * what a click there chooses. */
#define MAX_PARTS 96
static struct { ui_rect r; int prop; } parts[MAX_PARTS];
static int nparts;

static void part(ui_rect r, const char *key)
{
    const se_prop *p = se_prop_of(key);
    if (p && nparts < MAX_PARTS) parts[nparts++] = (typeof(parts[0])){ r, (int)(p - se_props) };
}

static int part_at(double x, double y, ui_rect *where)
{
    for (int i = nparts - 1; i >= 0; i--)
        if (ui_rect_has(parts[i].r, x, y)) { if (where) *where = parts[i].r; return parts[i].prop; }
    return -1;
}

static bool part_rect(int prop, ui_rect *where)   /* (its biggest) */
{
    double best = -1;
    for (int i = 0; i < nparts; i++)
        if (parts[i].prop == prop && parts[i].r.w * parts[i].r.h > best) { best = parts[i].r.w * parts[i].r.h; *where = parts[i].r; }
    return best >= 0;
}

/* A text's rectangle, as p_text draws it. */
static ui_rect text_rect(double x, double y, const char *s)
{
    return (ui_rect){ x - 2, y, ui_text_width(UI_FONT_REGULAR, s) + 4, line_h() };
}

static void p_text(cairo_t *cr, double x, double y, const char *s, ui_color c)
{
    text(cr, UI_FONT_REGULAR, x, y, s, c, 0);
}

static void p_folder(cairo_t *cr, double x, double y, double w)
{
    ui_fill(cr, (ui_rect){ x, y + w * 0.12, w * 0.45, w * 0.15 }, (ui_color){ 0.85, 0.66, 0.12, 1 });
    ui_fill(cr, (ui_rect){ x, y + w * 0.22, w, w * 0.62 }, (ui_color){ 0.96, 0.78, 0.2, 1 });
}

/* A window's frame (the painter's), its client area filled; the client's rectangle. */
static ui_rect p_window(cairo_t *cr, double x, double y, double w, double h, bool active, const char *title)
{
    ui_frame_geom g = { .w = w, .h = h, .activated = active, .pointer_inside = false };
    /* on a layer of its own: rounded corners (a Pipe's, or the setting)
     * clear what is outside them, and a translucent title bar replaces
     * what is under it; in a window of its own that is the screen behind,
     * here it would be the preview's desktop (seen through to the real one) */
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_clip(cr);
    cairo_push_group(cr);
    ui_frame_geom_draw(&g, cr, (ui_rect){ 0, 0, w, h }, title);
    cairo_pop_group_to_source(cr);
    cairo_paint(cr);
    cairo_restore(cr);
    ui_rect c = ui_frame_geom_client(&g);
    c.x += x;
    c.y += y;
    ui_fill(cr, c, ui_scheme_now.client_bg);
    /* its parts: the frame (the face), the title bar, its title, the client */
    double b = ui_scheme_now.border;
    part((ui_rect){ x, y, w, h }, "face");
    ui_rect bar = { x + b, y + b, w - 2 * b, c.y - y - b };
    part(bar, active ? "title_active" : "title_inactive");
    double tw = ui_text_width(UI_FONT_BOLD, title) + 8;
    part((ui_rect){ bar.x + (bar.w - tw) / 2, bar.y, tw, bar.h }, active ? "title_text" : "title_text_inactive");
    part(c, "client_bg");
    return c;
}

static void preview_scene(cairo_t *cr, ui_rect P)
{
    const ui_scheme *k = &ui_scheme_now;
    double lh = line_h(), rh = lh + 4;
    ui_fill(cr, P, k->desktop);
    part(P, "desktop");
    /* the desktop: a folder and a shadow's title */
    double iw = 36;
    p_folder(cr, P.x + 22, P.y + 12, iw);
    p_text(cr, P.x + 14, P.y + 12 + iw + 2, "Projects", k->desktop_title);
    part(text_rect(P.x + 14, P.y + 12 + iw + 2, "Projects"), "desktop_title");
    p_folder(cr, P.x + 22, P.y + 12 + iw + lh + 18, iw);
    p_text(cr, P.x + 12, P.y + 12 + 2 * iw + lh + 20, "notes.txt", k->desktop_shadow_title);
    part(text_rect(P.x + 12, P.y + 12 + 2 * iw + lh + 20, "notes.txt"), "desktop_shadow_title");
    double barh = lh + 18;
    /* an inactive window behind */
    double fr = k->title_h + 2 * k->border;
    ui_rect ic = p_window(cr, P.x + 120, P.y + 10, P.w - 150, fr + 3 * rh, false, "Notes - Text Editor");
    for (int i = 0; i < 2; i++) {
        const char *l = i ? "and a second line" : "A text being written,";
        p_text(cr, ic.x + 8, ic.y + 4 + i * rh, l, k->text);
        part(text_rect(ic.x + 8, ic.y + 4 + i * rh, l), "text");
    }
    /* the active window */
    double ax = P.x + 96, ay = P.y + 10 + fr + 2 * rh, aw = P.w - 120, ah = P.y + P.h - barh - 14 - ay;
    ui_rect c = p_window(cr, ax, ay, aw, ah, true, "Projects - Details View");
    cairo_save(cr);
    cairo_rectangle(cr, c.x, c.y, c.w, c.h);
    cairo_clip(cr);
    /* its menu bar */
    ui_fill(cr, (ui_rect){ c.x, c.y, c.w, lh + 6 }, k->face);
    const char *mb[] = { "File", "Edit", "View", "Selected", "Help" };
    double mx = c.x + 8;
    part((ui_rect){ c.x, c.y, c.w, lh + 6 }, "face");
    for (int i = 0; i < 5; i++) {
        p_text(cr, mx, c.y + 3, mb[i], k->text);
        part(text_rect(mx, c.y + 3, mb[i]), "text");
        mx += ui_text_width(UI_FONT_REGULAR, mb[i]) + 16;
    }
    ui_fill(cr, (ui_rect){ c.x, c.y + lh + 6, c.w, 1 }, k->shadow);
    /* the list: alternate rows, a selected one, a disabled one, a shadow */
    const char *names[] = { "plan.txt", "budget.ods", "photos", "readme.md", "old drafts (hidden)", "notes.txt" };
    double ly = c.y + lh + 10;
    for (int i = 0; i < 6; i++) {
        double y = ly + i * rh;
        ui_rect r = { c.x + 2, y, c.w - 4, rh };
        ui_color tc = k->text;
        const char *tk = "text";
        if (i == 1) { ui_fill(cr, r, k->selection); tc = k->selection_text; tk = "selection_text"; part(r, "selection"); }
        else if (i % 2) { ui_fill(cr, r, k->alt_row); part(r, "alt_row"); }
        if (i == 4) { tc = k->disabled_text; tk = "disabled_text"; }
        if (i == 5) { tc = k->shadow_text; tk = "shadow_text"; }
        ui_rect ic2 = { r.x + 6, y + 3, rh - 6, rh - 6 };
        ui_fill(cr, ic2, i == 2 ? (ui_color){ 0.96, 0.78, 0.2, 1 } : i == 4 ? k->placeholder : (ui_color){ 0.92, 0.92, 0.94, 1 });
        if (i == 4) part(ic2, "placeholder");
        p_text(cr, r.x + rh + 8, y + 2, names[i], tc);
        part(text_rect(r.x + rh + 8, y + 2, names[i]), tk);
    }
    /* its status line: a text field (the cursor) and a message */
    double sy = c.y + c.h - lh - 10;
    ui_fill(cr, (ui_rect){ c.x, sy - 2, c.w, lh + 12 }, k->face);
    part((ui_rect){ c.x, sy - 2, c.w, lh + 12 }, "face");
    ui_rect fld = { c.x + 4, sy, fmin(170, c.w / 2 - 8), lh + 6 };
    ui_bevel(cr, fld, false);
    part((ui_rect){ fld.x, fld.y, fld.w, 2 }, "shadow");   /* (its sunken edges) */
    part((ui_rect){ fld.x, fld.y + fld.h - 2, fld.w, 2 }, "light");
    ui_fill(cr, (ui_rect){ fld.x + 2, fld.y + 2, fld.w - 4, fld.h - 4 }, k->client_bg);
    part((ui_rect){ fld.x + 2, fld.y + 2, fld.w - 4, fld.h - 4 }, "client_bg");
    p_text(cr, fld.x + 6, fld.y + 3, "Find: bud", k->text);
    part(text_rect(fld.x + 6, fld.y + 3, "Find: bud"), "text");
    double cx = fld.x + 7 + ui_text_width(UI_FONT_REGULAR, "Find: bud");
    ui_fill(cr, (ui_rect){ cx, fld.y + 4, 1, lh - 1 }, k->cursor);
    part((ui_rect){ cx - 3, fld.y + 2, 7, lh + 2 }, "cursor");
    p_text(cr, fld.x + fld.w + 10, sy + 3, "6 objects, 1 selected", k->text);
    part(text_rect(fld.x + fld.w + 10, sy + 3, "6 objects, 1 selected"), "text");
    cairo_restore(cr);
    /* an open menu, its second item highlighted (the painter's) */
    ui_menu_item mi[] = { { 1, (char *)"Open", true, false, NULL, 0 }, { 2, (char *)"Properties", true, false, NULL, 0 },
                          { 3, (char *)"Create another", true, false, NULL, 0 }, { 0, (char *)"-", false, false, NULL, 0 },
                          { 4, (char *)"Delete...", true, false, NULL, 0 } };
    ui_menu_look look = { .items = mi, .n = 5 };
    double mw, mh;
    ui_menu_look_size(&look, &mw, &mh);
    double mxx = c.x + c.w - mw - 16, myy = ly + rh;
    cairo_save(cr);
    cairo_translate(cr, mxx, myy);
    ui_menu_look_draw(cr, &look, mw, mh, 1);
    cairo_restore(cr);
    part((ui_rect){ mxx, myy, mw, mh }, "menu_bg");
    for (size_t i = 0; i < 5; i++) {
        if (mi[i].label[0] == '-') continue;
        double iy = myy + ui_menu_look_item_y(&look, i), ih = ui_menu_look_item_h(&look);
        if (i == 1) part((ui_rect){ mxx + 2, iy, mw - 4, ih }, "menu_hilite");
        double lw = ui_text_width(ui_menu_font(), mi[i].label) + 8;
        part((ui_rect){ mxx + 14, iy + 2, lw, ih - 4 }, i == 1 ? "menu_hilite_text" : "menu_text");
    }
    /* a tooltip */
    const char *tip = "budget.ods, 12 kB";
    double tw = ui_text_width(UI_FONT_REGULAR, tip) + 12, tx = c.x + 60, ty = ly + 6 * rh + 12;
    ui_fill(cr, (ui_rect){ tx, ty, tw, lh + 6 }, k->tooltip_text);
    ui_fill(cr, (ui_rect){ tx + 1, ty + 1, tw - 2, lh + 4 }, k->tooltip_bg);
    p_text(cr, tx + 6, ty + 3, tip, k->tooltip_text);
    part((ui_rect){ tx, ty, tw, lh + 6 }, "tooltip_bg");
    part(text_rect(tx + 6, ty + 3, tip), "tooltip_text");
    /* an urgent notification, above TheBar */
    const char *urg = "Disk nearly full";
    double uw = ui_text_width(UI_FONT_REGULAR, urg) + 20, ux = P.x + P.w - uw - 10, uy = P.y + P.h - barh - lh - 14;
    ui_fill(cr, (ui_rect){ ux, uy, uw, lh + 8 }, k->urgent_text);
    ui_fill(cr, (ui_rect){ ux + 1, uy + 1, uw - 2, lh + 6 }, k->urgent_bg);
    p_text(cr, ux + 10, uy + 4, urg, k->urgent_text);
    part((ui_rect){ ux, uy, uw, lh + 8 }, "urgent_bg");
    part(text_rect(ux + 10, uy + 4, urg), "urgent_text");
    /* TheBar: its Desktop button, the meters, the clock */
    ui_rect bar = { P.x, P.y + P.h - barh, P.w, barh };
    ui_fill(cr, bar, k->bar);
    ui_fill(cr, (ui_rect){ bar.x, bar.y, bar.w, 1 }, k->light);
    part(bar, "bar");
    ui_scheme keep = ui_scheme_now;
    ui_scheme_now.face = k->bar;   /* (its button drawn on the bar's face, as TheBar does) */
    ui_scheme_now.text = k->bar_text;
    ui_rect db = { bar.x + 4, bar.y + 4, ui_text_width(UI_FONT_BOLD, "Desktop") + 24, barh - 8 };
    ui_draw_button(cr, db, false, false);
    text(cr, UI_FONT_BOLD, db.x + 12, db.y + (db.h - lh) / 2, "Desktop", k->bar_text, 0);
    part((ui_rect){ db.x + 10, db.y, ui_text_width(UI_FONT_BOLD, "Desktop") + 4, db.h }, "bar_text");
    ui_color meters[] = { keep.meter_cpu, keep.meter_memory, keep.meter_disk, keep.meter_network };
    double clock_w = ui_text_width(UI_FONT_REGULAR, "18:40");
    for (int i = 0; i < 4; i++) {
        ui_rect m = { bar.x + bar.w - clock_w - 24 - (4 - i) * 14, bar.y + 6, 10, barh - 12 };
        ui_bevel(cr, m, false);
        double f = 0.35 + 0.15 * i;
        ui_fill(cr, (ui_rect){ m.x + 2, m.y + 2 + (m.h - 4) * (1 - f), m.w - 4, (m.h - 4) * f }, meters[i]);
        static const char *const mk[] = { "meter_cpu", "meter_memory", "meter_disk", "meter_network" };
        part((ui_rect){ m.x - 1, m.y, m.w + 2, m.h }, mk[i]);
    }
    ui_scheme_now = keep;
    p_text(cr, bar.x + bar.w - clock_w - 10, bar.y + (barh - lh) / 2, "18:40", k->bar_text);
    part(text_rect(bar.x + bar.w - clock_w - 10, bar.y + (barh - lh) / 2, "18:40"), "bar_text");
}

/* The preview: the scheme being edited made the toolkit's for a moment
 * (the System's frame options on top, as everywhere), drawn, put back. */
static void draw_preview(cairo_t *cr, ui_rect P)
{
    char *d = se_values_describe(&E.cur);
    ui_scheme_define(PREVIEW_NAME, "classic", d);
    free(d);
    ui_scheme keep = ui_scheme_now;
    ui_scheme_use(PREVIEW_NAME);
    cairo_save(cr);
    cairo_rectangle(cr, P.x, P.y, P.w, P.h);
    cairo_clip(cr);
    nparts = 0;
    preview_scene(cr, P);
    /* the part under the pointer outlined (else the chosen one's), dotted, in both inks */
    ui_rect o = E.hover_r;
    if (E.hover >= 0 || part_rect(E.sel, &o)) {
        double dash = 3;
        cairo_set_line_width(cr, 2);
        for (int pass = 0; pass < 2; pass++) {
            cairo_set_dash(cr, &dash, 1, pass * 3);
            cairo_set_source_rgb(cr, pass, pass ? 0.9 : 0, pass ? 0.3 : 0);
            cairo_rectangle(cr, o.x + 1, o.y + 1, o.w - 2, o.h - 2);
            cairo_stroke(cr);
        }
        cairo_set_dash(cr, NULL, 0, 0);
    }
    cairo_restore(cr);
    ui_scheme_now = keep;
    if (E.debug && !E.parts_told) {
        E.parts_told = true;
        for (int i = 0; i < nparts; i++)
            fprintf(stderr, "schemeedit: part %s %.0f %.0f %.0f %.0f\n", se_props[parts[i].prop].key, parts[i].r.x, parts[i].r.y, parts[i].r.w, parts[i].r.h);
    }
}

/* ------------------------------------------------------------ the list */

/* A warning's mark: a triangle with "!" (red: a strong one). */
static void warn_mark(cairo_t *cr, double x, double y, double h, bool bad)
{
    cairo_save(cr);
    cairo_set_source_rgb(cr, bad ? 0.85 : 0.95, bad ? 0.1 : 0.6, bad ? 0.1 : 0.05);
    cairo_move_to(cr, x + h / 2, y);
    cairo_line_to(cr, x + h, y + h);
    cairo_line_to(cr, x, y + h);
    cairo_close_path(cr);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_rectangle(cr, x + h / 2 - 0.75, y + h * 0.35, 1.5, h * 0.35);
    cairo_rectangle(cr, x + h / 2 - 0.75, y + h * 0.78, 1.5, 1.5);
    cairo_fill(cr);
    cairo_restore(cr);
}

static void draw_list(cairo_t *cr, ui_rect l)
{
    const ui_scheme *k = &ui_scheme_now;
    se_warning w[24];
    size_t nw = se_warnings(&E.cur, w, 24);
    ui_fill(cr, l, k->client_bg);
    cairo_save(cr);
    cairo_rectangle(cr, l.x, l.y, l.w, l.h);
    cairo_clip(cr);
    list_row r[128];
    int n = rows(r, 128);
    double rh = row_h(), lh = line_h();
    for (int i = 0; i < n; i++) {
        double y = l.y + 4 + i * rh - E.scroll;
        if (y + rh < l.y || y > l.y + l.h) continue;
        if (r[i].prop < 0) {
            text(cr, UI_FONT_BOLD, l.x + 8, y + (rh - lh) / 2, r[i].group < 0 ? "Quick start: three colours" : se_groups[r[i].group], k->text, l.w - 16);
            continue;
        }
        bool chosen = r[i].prop == E.sel;
        ui_color tc = chosen ? k->selection_text : k->text;
        if (chosen) ui_fill(cr, (ui_rect){ l.x + 2, y, l.w - 4, rh }, k->selection);
        double vx = l.x + l.w - 8;
        char shown[160];
        if (is_qs(r[i].prop)) {   /* (the quick start's) */
            const char *qk = key_of(r[i].prop);
            if (qk) {
                const char *v = se_get(&E.cur, qk);
                ui_rect sw = { l.x + 16, y + 3, 28, rh - 6 };
                ui_fill(cr, sw, (ui_color){ 0, 0, 0, 1 });
                ui_fill(cr, (ui_rect){ sw.x + 1, sw.y + 1, sw.w - 2, sw.h - 2 }, color_of(v, k->face));
                snprintf(shown, sizeof shown, "%s", v);
            } else
                snprintf(shown, sizeof shown, "%s", E.style_like);
            double sw_ = ui_text_width(UI_FONT_REGULAR, shown), lx = l.x + 52;
            text(cr, UI_FONT_REGULAR, vx - sw_, y + (rh - lh) / 2, shown, tc, 0);
            text(cr, UI_FONT_BOLD, lx, y + (rh - lh) / 2, label_of(r[i].prop), tc, fmax(20, vx - sw_ - 12 - lx));
            continue;
        }
        const se_prop *p = &se_props[r[i].prop];
        const char *v = E.cur.v[r[i].prop] ? E.cur.v[r[i].prop] : "";
        if (p->kind == SE_COLOR || p->kind == SE_COLOR_OPT) {
            const char *eff = *v ? v : se_get(&E.cur, !strcmp(p->key, "bar") ? "face" : "text");
            ui_rect sw = { l.x + 16, y + 3, 28, rh - 6 };
            ui_fill(cr, sw, (ui_color){ 0, 0, 0, 1 });
            ui_fill(cr, (ui_rect){ sw.x + 1, sw.y + 1, sw.w - 2, sw.h - 2 }, color_of(eff, k->face));
            snprintf(shown, sizeof shown, "%s", *v ? v : !strcmp(p->key, "bar") ? "same as the face" : "same as the text");
        } else snprintf(shown, sizeof shown, "%s", *v ? v : "(none)");
        double sw_ = ui_text_width(UI_FONT_REGULAR, shown);
        text(cr, UI_FONT_REGULAR, vx - sw_, y + (rh - lh) / 2, shown, tc, 0);
        int wi = se_warning_of(w, nw, p->key);
        if (wi >= 0) { double mh = lh - 2; warn_mark(cr, vx - sw_ - mh - 8, y + (rh - mh) / 2, mh, w[wi].bad); sw_ += mh + 8; }
        double lx = l.x + 52;
        text(cr, UI_FONT_REGULAR, lx, y + (rh - lh) / 2, p->label, tc, fmax(20, vx - sw_ - 12 - lx));
    }
    cairo_restore(cr);
    /* where the list is: a thin bar at its right */
    double total = list_height() + 8;
    if (total > l.h) {
        double th = fmax(24, l.h * l.h / total), ty = l.y + (l.h - th) * (E.scroll / (total - l.h));
        ui_fill(cr, (ui_rect){ l.x + l.w - 5, ty, 4, th }, k->shadow);
    }
}

static void ask_export(void);
static void e_draw(ui_surface *s, cairo_t *cr, ui_rect clip)
{
    if (E.export_at_first) { E.export_at_first = false; ask_export(); }
    const ui_scheme *k = &ui_scheme_now;
    ui_frame_draw(s, cr, clip, ui_window_title(s));
    ui_rect c = ui_frame_client(s);
    ui_fill(cr, c, k->face);
    for (int i = 0; i < NMENUS; i++) {   /* the menu bar */
        ui_rect t = menu_title_rect(i);
        text(cr, UI_FONT_REGULAR, t.x + 7, t.y + (t.h - line_h()) / 2, menu_titles[i], k->text, 0);
        double uw = ui_text_width(UI_FONT_REGULAR, (char[]){ menu_titles[i][0], 0 });
        ui_fill(cr, (ui_rect){ t.x + 7, t.y + (t.h + line_h()) / 2 - 1, uw, 1 }, k->text);
    }
    ui_fill(cr, (ui_rect){ c.x, c.y + menubar_h(), c.w, 1 }, k->shadow);
    ui_fill(cr, (ui_rect){ c.x, c.y + menubar_h() + 1, c.w, 1 }, k->light);
    ui_rect p = preview_rect(), l = list_rect();
    ui_bevel(cr, (ui_rect){ p.x - 2, p.y - 2, p.w + 4, p.h + 4 }, false);
    draw_preview(cr, p);
    ui_bevel(cr, (ui_rect){ l.x - 2, l.y - 2, l.w + 4, l.h + 4 }, false);
    draw_list(cr, l);
    /* the buttons and the status line */
    for (int i = 1; i <= 3; i++) {
        ui_rect b = button_rect(i);
        bool on = i != 3 || E.nundo > 0;
        ui_draw_button(cr, b, E.pressed_btn == i, false);
        const char *lb = btn_labels[i - 1];
        char plain[64];
        size_t o = 0;
        for (const char *q = lb; *q && o + 1 < sizeof plain; q++) if (*q != '~') plain[o++] = *q;
        plain[o] = 0;
        double tw = ui_text_width(UI_FONT_REGULAR, plain), down = E.pressed_btn == i;
        text(cr, UI_FONT_REGULAR, b.x + (b.w - tw) / 2 + down, b.y + (b.h - line_h()) / 2 + down, plain, on ? k->text : k->disabled_text, 0);
        if (lb[0] == '~') ui_fill(cr, (ui_rect){ b.x + (b.w - tw) / 2 + down, b.y + (b.h + line_h()) / 2 - 1 + down, ui_text_width(UI_FONT_REGULAR, (char[]){ plain[0], 0 }), 1 }, k->text);
    }
    ui_rect b3 = button_rect(3);
    double sx = b3.x + b3.w + 12;
    ui_rect st = { sx, b3.y, c.x + c.w - PAD - sx, b3.h };
    ui_bevel(cr, st, false);
    se_warning w[24];
    size_t nw = se_warnings(&E.cur, w, 24);
    int wi = E.info && E.sel >= 0 && key_of(E.sel) ? se_warning_of(w, nw, key_of(E.sel)) : -1;
    if (wi >= 0) {
        char m[300];
        snprintf(m, sizeof m, "%s: %.1f:1, %s", se_pairs[w[wi].pair].what, w[wi].ratio, w[wi].bad ? "hard to read" : "could be easier to read");
        double mh = line_h() - 2;
        warn_mark(cr, st.x + 6, st.y + (st.h - mh) / 2, mh, w[wi].bad);
        text(cr, UI_FONT_REGULAR, st.x + 12 + mh, st.y + (st.h - line_h()) / 2, m, k->text, st.w - 18 - mh);
    } else
        text(cr, UI_FONT_REGULAR, st.x + 6, st.y + (st.h - line_h()) / 2, E.msg, k->text, st.w - 12);
}

/* ------------------------------------------------------------ osdd */

static void clear_schemes(void)
{
    for (int i = 0; i < E.nschemes; i++) free(E.schemes[i].values);
    E.nschemes = 0;
}

/* The schemes there are, the Scheme Palette's and its choice, the setup folder. */
static bool read_setup(void)
{
    cbuf b;
    cb_init(&b);
    cb_map(&b, 2);
    cb_text(&b, "id"); cb_int(&b, 1);
    cb_text(&b, "op"); cb_text(&b, "setup");
    cv m;
    bool ok = term_setup_call(&b, &m);
    cb_free(&b);
    if (!ok) return false;
    clear_schemes();
    const cv *res = cv_get(&m, "result"), *sch = res ? cv_get(res, "schemes") : NULL, *objs = res ? cv_get(res, "objects") : NULL;
    const char *f = res ? cv_text(res, "folder") : NULL;
    snprintf(E.setup_folder, sizeof E.setup_folder, "%s", f ? f : "");
    for (size_t i = 0; sch && sch->k == CV_ARRAY && i < sch->n && E.nschemes < 32; i++) {
        const char *t = cv_text(&sch->items[i], "title"), *a = cv_text(&sch->items[i], "address"), *v = cv_text(&sch->items[i], "values");
        if (!t || !a || !v) continue;
        scheme_ref *r = &E.schemes[E.nschemes++];
        snprintf(r->title, sizeof r->title, "%s", t);
        snprintf(r->address, sizeof r->address, "%s", a);
        r->values = strdup(v);
    }
    const cv *pal = objs ? cv_get(objs, "OsdSchemePalette") : NULL, *ps = pal ? cv_get(pal, "settings") : NULL;
    const char *pa = pal ? cv_text(pal, "address") : NULL, *use = ps ? cv_text(ps, "scheme") : NULL;
    snprintf(E.palette, sizeof E.palette, "%s", pa ? pa : "");
    snprintf(E.in_use, sizeof E.in_use, "%s", use ? use : "classic");
    cv_free(&m);
    return true;
}

static int scheme_find(const char *t)
{
    for (int i = 0; i < E.nschemes; i++)
        if (!strcasecmp(E.schemes[i].title, t) || !strcmp(E.schemes[i].address, t)) return i;
    return -1;
}

/* osd's "set": properties of an object ("key=value;..."). */
static bool set_props(const char *target, const char *values, char *err, size_t en)
{
    cbuf b;
    cb_init(&b);
    cb_map(&b, 4);
    cb_text(&b, "id"); cb_int(&b, 1);
    cb_text(&b, "op"); cb_text(&b, "set");
    cb_text(&b, "target"); cb_text(&b, target);
    cb_text(&b, "setup"); cb_text(&b, values);
    cv m;
    bool ok = term_setup_call(&b, &m);
    cb_free(&b);
    if (!ok) { snprintf(err, en, "osdd did not answer"); return false; }
    const cv *okv = cv_get(&m, "ok");
    bool yes = okv && okv->k == CV_BOOL && okv->b;
    if (!yes) { const char *e = cv_text(&m, "message"); snprintf(err, en, "%s", e ? e : "refused"); }
    cv_free(&m);
    return yes;
}

/* A new scheme in the Schemes folder: its address. */
static bool create_scheme(const char *title, char *addr, size_t an, char *err, size_t en)
{
    char folder[4200];
    snprintf(folder, sizeof folder, "%s/Schemes", E.setup_folder);
    cbuf b;
    cb_init(&b);
    cb_map(&b, 5);
    cb_text(&b, "id"); cb_int(&b, 1);
    cb_text(&b, "op"); cb_text(&b, "create");
    cb_text(&b, "folder"); cb_text(&b, folder);
    cb_text(&b, "class"); cb_text(&b, "OsdScheme");
    cb_text(&b, "title"); cb_text(&b, title);
    cv m;
    bool ok = term_setup_call(&b, &m);
    cb_free(&b);
    if (!ok) { snprintf(err, en, "osdd did not answer"); return false; }
    const cv *res = cv_get(&m, "result");
    const char *a = res ? cv_text(res, "address") : NULL;
    if (!a || !*a) a = res ? cv_text(res, "path") : NULL;
    bool made = a && *a;   /* (a is the reply's: read before it is freed) */
    if (made) snprintf(addr, an, "%s", a);
    else { const char *e = cv_text(&m, "message"); snprintf(err, en, "%s", e ? e : "not made"); }
    cv_free(&m);
    return made;
}

/* ------------------------------------------------------------ opening, saving */

static void clear_history(void)
{
    for (int i = 0; i < E.nundo; i++) se_values_free(&E.undo[i]);
    for (int i = 0; i < E.nredo; i++) se_values_free(&E.redo[i]);
    E.nundo = E.nredo = 0;
}

static void copy_title(const char *of, char *out, size_t n)
{
    snprintf(out, n, "%s (copy)", of);
    for (int k = 2; scheme_find(out) >= 0 && k < 100; k++) snprintf(out, n, "%s (copy %d)", of, k);
}

static void open_scheme(int i)
{
    scheme_ref *r = &E.schemes[i];
    E.is_new = E.quick = false;
    if (is_qs(E.sel)) E.sel = 0;
    se_values_free(&E.cur);
    se_values_free(&E.saved);
    se_values_read(&E.cur, r->values);
    se_values_read(&E.saved, r->values);
    clear_history();
    if (is_builtin(r->title)) {   /* Objectspace's own: edited as a copy */
        copy_title(r->title, E.title, sizeof E.title);
        E.address[0] = 0;
        say("%s is one of Objectspace's own: this is a copy, saved as a new scheme", r->title);
    } else {
        snprintf(E.title, sizeof E.title, "%s", r->title);
        snprintf(E.address, sizeof E.address, "%s", r->address);
        say_info("Click a part (in the preview or the list), then press Enter or double-click it to change it");
    }
    set_title();
}

/* The scheme's values of the scheme titled t (NULL: none). */
static const char *values_of(const char *t)
{
    for (int i = 0; i < E.nschemes; i++)
        if (!strcasecmp(E.schemes[i].title, t)) return E.schemes[i].values;
    return NULL;
}

/* A title no scheme has: "New scheme", "New scheme 2", ... */
static void new_title(char *out, size_t n)
{
    snprintf(out, n, "New scheme");
    for (int k = 2; scheme_find(out) >= 0 && k < 100; k++) snprintf(out, n, "New scheme %d", k);
}

/* A new scheme, from three colours (from < 0) or like a scheme. */
static void new_scheme(int from)
{
    se_values_free(&E.cur);
    se_values_free(&E.saved);
    clear_history();
    new_title(E.title, sizeof E.title);
    E.address[0] = 0;
    E.is_new = true;
    E.quick = from < 0;
    if (E.quick) {
        snprintf(E.style_like, sizeof E.style_like, "%s", scheme_find("Classic") >= 0 ? "Classic" : E.nschemes ? E.schemes[0].title : "");
        const char *sv = values_of(E.style_like);
        se_values style = { 0 };
        if (sv) se_values_read(&style, sv);
        se_derive(&E.cur, "#d4d8de", "#1f6f8b", "#20344a", sv ? &style : NULL);   /* (the sheet's first) */
        se_values_free(&style);
        se_values_copy(&E.saved, &E.cur);
        E.sel = QS_FACE;
        say_info("Choose the three colours (Enter or a double click); the rest is worked out, then change any part");
    } else {
        se_values_read(&E.cur, E.schemes[from].values);
        se_values_read(&E.saved, E.schemes[from].values);
        E.sel = 0;
        say_info("A new scheme like %s: change its parts, then Save", E.schemes[from].title);
    }
    E.scroll = 0;
    show_row(E.sel);
    set_title();
    if (E.debug) fprintf(stderr, "schemeedit: new '%s'%s\n", E.title, E.quick ? " from three colours" : "");
}

/* ------------------------------------------------------------ .osdscheme files (step 6) */

/* A built-in scheme's values, for a file's base (ui_scheme_describe's). */
static const char *builtin_values(const char *base)
{
    static char *kept;
    free(kept);
    kept = ui_scheme_describe(base);
    return kept;
}

/* A title no scheme has: t, "t (2)", "t (3)", ... */
static void free_title(const char *t, char *out, size_t n)
{
    snprintf(out, n, "%s", t);
    for (int k = 2; scheme_find(out) >= 0 && k < 100; k++) snprintf(out, n, "%s (%d)", t, k);
}

/* A file opened as a new scheme, not saved yet. */
static bool import_file(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) { say("Not opened: %s: %s", path, strerror(errno)); return false; }
    char *text = malloc(65536);
    size_t n = fread(text, 1, 65535, f);
    text[n] = 0;
    fclose(f);
    se_values v = { 0 };
    char title[128], sk[400];
    bool ok = se_file_read(text, builtin_values, &v, title, sizeof title, sk, sizeof sk);
    free(text);
    if (!ok) { se_values_free(&v); say("Not imported: %s: %s", path, sk); return false; }
    if (!title[0] || strchr(title, ';')) {   /* (none: the file's name) */
        const char *b = strrchr(path, '/');
        snprintf(title, sizeof title, "%s", b ? b + 1 : path);
        char *dot = strrchr(title, '.');
        if (dot && dot != title) *dot = 0;
    }
    se_values_free(&E.cur);
    se_values_free(&E.saved);
    clear_history();
    se_values_copy(&E.cur, &v);
    se_values_copy(&E.saved, &v);
    se_values_free(&v);
    free_title(title, E.title, sizeof E.title);
    E.address[0] = 0;
    E.is_new = true;
    E.quick = false;
    if (is_qs(E.sel)) E.sel = 0;
    set_title();
    if (E.debug) fprintf(stderr, "schemeedit: imported '%s' from %s; passed over: %s\n", E.title, path, sk[0] ? sk : "nothing");
    if (sk[0]) say("Imported %s (Save adds it); passed over: %s", E.title, sk);
    else say_info("Imported %s: Save adds it to the schemes", E.title);
    return true;
}

static void export_file(const char *path)
{
    char p[4200];
    if (path[0] == '~' && path[1] == '/') snprintf(p, sizeof p, "%s%s", getenv("HOME") ? getenv("HOME") : "", path + 1);
    else snprintf(p, sizeof p, "%s", path);
    size_t l = strlen(p);
    if (l < 10 || strcasecmp(p + l - 10, ".osdscheme")) snprintf(p + l, sizeof p - l, ".osdscheme");
    char *t = se_file_write(&E.cur, E.title, se_base_for(&E.cur));
    FILE *f = fopen(p, "w");
    bool ok = f && fputs(t, f) >= 0;
    if (f && fclose(f) != 0) ok = false;
    free(t);
    if (E.debug) fprintf(stderr, "schemeedit: exported %s: %s\n", p, ok ? "ok" : strerror(errno));
    if (ok) say("Exported to %s", p);
    else say("Not exported: %s: %s", p, strerror(errno));
}

static void dialog_done(void *ctx, int choice);
static void ask_file(int kind, const char *title, const char *message, const char *start, const char *ok)
{
    if (E.dlg) return;
    const char *const b[] = { ok, "Cancel" };
    E.dlg_kind = kind;
    E.dlg = ui_dialog_open_entry(E.app, title, message, false, b, 2, 0, dialog_done, NULL);
    if (E.dlg) ui_dialog_set_text(E.dlg, start);
}

static void ask_export(void)
{
    char start[400];
    snprintf(start, sizeof start, "~/%s.osdscheme", E.title);
    ask_file(D_EXPORT, "Export - Scheme Editor", "Export the scheme to the file (every part in it, as text):", start, "Export");
}

static bool save(void)
{
    char err[512] = "";
    if (!E.address[0]) {
        char addr[64];
        if (!create_scheme(E.title, addr, sizeof addr, err, sizeof err)) { say("Not saved: %s", err); return false; }
        snprintf(E.address, sizeof E.address, "%s", addr);
        char *all = se_values_describe(&E.cur);
        bool ok = set_props(E.address, all, err, sizeof err);
        if (E.debug) fprintf(stderr, "schemeedit: made %s '%s': %s\n", E.address, E.title, ok ? "saved" : err);
        free(all);
        if (!ok) { say("Made, but its colours not saved: %s", err); return false; }
    } else {
        char *ch = se_values_changed(&E.cur, &E.saved);
        bool ok = !*ch || set_props(E.address, ch, err, sizeof err);
        if (E.debug) fprintf(stderr, "schemeedit: saved %s '%s': %s %s\n", E.address, E.title, ch, ok ? "ok" : err);
        free(ch);
        if (!ok) { say("Not saved: %s", err); return false; }
    }
    se_values_copy(&E.saved, &E.cur);
    read_setup();
    if (E.quick) {   /* (the quick start's rows gone: from here, part by part) */
        E.quick = false;
        if (is_qs(E.sel)) E.sel = (int)(se_prop_of(key_of(E.sel) ? key_of(E.sel) : "face") - se_props);
        clamp_scroll();
    }
    E.is_new = false;
    set_title();
    say("Saved: %s%s", E.title, !strcasecmp(E.in_use, E.title) ? " (in use: every window follows)" : "");
    return true;
}

static void ask_name(void);
/* Save (the button, the menu, Ctrl+S): a new scheme's first asks its name. */
static void save_cmd(void)
{
    if (E.is_new) ask_name();
    else save();
}

static void use_scheme(void)
{
    if (dirty() && !save()) return;
    char v[200], err[300];
    snprintf(v, sizeof v, "scheme=%s", E.title);
    if (!E.palette[0] || !set_props(E.palette, v, err, sizeof err)) { say("Not chosen: %s", E.palette[0] ? err : "no Scheme Palette"); return; }
    snprintf(E.in_use, sizeof E.in_use, "%s", E.title);
    if (E.debug) fprintf(stderr, "schemeedit: in use '%s'\n", E.title);
    say("%s is the scheme in use", E.title);
}

/* ------------------------------------------------------------ changes, undo */

/* (debug) the warnings, when they change */
static void log_warnings(void)
{
    if (!E.debug) return;
    se_warning w[24];
    size_t nw = se_warnings(&E.cur, w, 24);
    char now[512] = "";
    for (size_t i = 0; i < nw; i++)
        snprintf(now + strlen(now), sizeof now - strlen(now), " %s/%s %.1f%s", se_pairs[w[i].pair].text, se_pairs[w[i].pair].bg, w[i].ratio, w[i].bad ? "!" : "");
    if (strcmp(now, E.warned)) { fprintf(stderr, "schemeedit: warnings:%s\n", now); snprintf(E.warned, sizeof E.warned, "%s", now); }
}

/* What the scheme was, kept for undo (u: taken). */
static void push_undo(se_values u)
{
    if (E.nundo == NUNDO) { se_values_free(&E.undo[0]); memmove(E.undo, E.undo + 1, sizeof E.undo[0] * (NUNDO - 1)); E.nundo--; }
    E.undo[E.nundo++] = u;
    for (int i = 0; i < E.nredo; i++) se_values_free(&E.redo[i]);
    E.nredo = 0;
}

/* The quick start: the whole scheme worked out again from its three
 * colours (one of them now `value`) and Style like's sizes. */
static bool quick_derive(int qs, const char *value)
{
    char f[8], a[8], d[8];
    snprintf(f, sizeof f, "%s", qs == QS_FACE ? value : se_get(&E.cur, "face"));
    snprintf(a, sizeof a, "%s", qs == QS_ACCENT ? value : se_get(&E.cur, "title_active"));
    snprintf(d, sizeof d, "%s", qs == QS_DESKTOP ? value : se_get(&E.cur, "desktop"));
    se_values style = { 0 }, out = { 0 };
    const char *sv = values_of(E.style_like);
    if (sv) se_values_read(&style, sv);
    bool ok = se_derive(&out, f, a, d, sv ? &style : NULL);
    se_values_free(&style);
    if (!ok) { se_values_free(&out); return false; }
    if (se_values_equal(&out, &E.cur)) { se_values_free(&out); return true; }
    se_values u = { 0 };
    se_values_copy(&u, &E.cur);
    push_undo(u);
    se_values_copy(&E.cur, &out);
    se_values_free(&out);
    if (E.debug) fprintf(stderr, "schemeedit: worked out from %s %s %s like %s\n", f, a, d, E.style_like);
    return true;
}

static void change(int prop, const char *value)
{
    if (is_qs(prop)) {
        if (prop == QS_STYLE) snprintf(E.style_like, sizeof E.style_like, "%s", value);
        if (!quick_derive(prop, value)) { say("Not a colour: %s", value); return; }
        set_title();
        say_info("%s: %s; the rest worked out from the three colours (Ctrl+Z: as it was)", label_of(prop), value);
        log_warnings();
        return;
    }
    if (prop < 0 || (size_t)prop >= se_nprops) return;
    const char *was = E.cur.v[prop] ? E.cur.v[prop] : "";
    if (!strcmp(was, value)) return;
    se_values u = { 0 };
    se_values_copy(&u, &E.cur);
    if (!se_set(&E.cur, se_props[prop].key, value)) {
        se_values_free(&u);
        say("Not a value for %s: %s", se_props[prop].label, value);
        return;
    }
    push_undo(u);
    set_title();
    say_info("%s: %s", se_props[prop].label, *E.cur.v[prop] ? E.cur.v[prop] : "the default");
    log_warnings();
}

static void undo(bool back)
{
    se_values *from = back ? E.undo : E.redo, *to = back ? E.redo : E.undo;
    int *nf = back ? &E.nundo : &E.nredo, *nt = back ? &E.nredo : &E.nundo;
    if (!*nf) { say(back ? "Nothing to undo" : "Nothing to redo"); return; }
    se_values keep = { 0 };
    se_values_copy(&keep, &E.cur);
    se_values_copy(&E.cur, &from[*nf - 1]);
    se_values_free(&from[--*nf]);
    if (*nt == NUNDO) { se_values_free(&to[0]); memmove(to, to + 1, sizeof to[0] * (NUNDO - 1)); (*nt)--; }
    to[(*nt)++] = keep;
    set_title();
    log_warnings();
    say_info(back ? "Undone" : "Redone");
}

/* ------------------------------------------------------------ editing a part */

static void dialog_done(void *ctx, int choice);

static void color_edited(void *ctx, const char *hex)
{
    int prop = (int)(intptr_t)ctx;
    if (hex) change(prop, hex);
    damage();
}

static void style_chosen(void *arg, int64_t id)
{
    (void)arg;
    if (id >= 1 && id <= E.nschemes) change(QS_STYLE, E.schemes[id - 1].title);
    damage();
}

static void choice_chosen(void *arg, int64_t id)
{
    int prop = (int)(intptr_t)arg;
    if (id < 1 || prop < 0) return;
    const char *c = se_props[prop].choices;
    for (int64_t k = 1; *c; k++) {
        size_t l = strcspn(c, ",");
        if (k == id) { char v[64]; snprintf(v, sizeof v, "%.*s", (int)l, c); change(prop, v); break; }
        c += l + (c[l] == ',');
    }
    damage();
}

static void edit_prop(int prop, uint32_t serial)
{
    if (prop < 0 || E.dlg) return;
    if (is_qs(prop)) {
        char t[200];
        if (prop != QS_STYLE) {
            snprintf(t, sizeof t, "Edit Colour - %s", label_of(prop));
            ui_color_edit(E.app, t, se_get(&E.cur, key_of(prop)), color_edited, (void *)(intptr_t)prop);
            return;
        }
        ui_menu_item it[32];
        int n = 0;
        for (int i = 0; i < E.nschemes && n < 32; i++, n++)
            it[n] = (ui_menu_item){ .id = i + 1, .label = E.schemes[i].title, .enabled = true,
                                    .checked = !strcasecmp(E.schemes[i].title, E.style_like) };
        ui_rect l = list_rect();
        ui_menu_popup(E.win, it, (size_t)n, l.x + 52, l.y + 4 + row_y_of(prop) - E.scroll + row_h(), serial, style_chosen, NULL);
        return;
    }
    const se_prop *p = &se_props[prop];
    const char *v = E.cur.v[prop] ? E.cur.v[prop] : "";
    char t[200];
    switch (p->kind) {
    case SE_COLOR:
    case SE_COLOR_OPT:
        snprintf(t, sizeof t, "Edit Colour - %s", p->label);
        ui_color_edit(E.app, t, *v ? v : se_get(&E.cur, !strcmp(p->key, "bar") ? "face" : "text"), color_edited, (void *)(intptr_t)prop);
        break;
    case SE_NUMBER: {
        const char *const b[] = { "OK", "Cancel" };
        char m[200];
        snprintf(m, sizeof m, "%s (%d to %d):", p->label, p->min, p->max);
        E.dlg_kind = D_NUMBER;
        E.dlg = ui_dialog_open_entry(E.app, "Scheme Editor", m, false, b, 2, 0, dialog_done, (void *)(intptr_t)prop);
        if (E.dlg) ui_dialog_set_text(E.dlg, v);
        break;
    }
    case SE_TEXT: {
        const char *const b[] = { "OK", "Cancel" };
        E.dlg_kind = D_TEXT;
        E.dlg = ui_dialog_open_entry(E.app, "Scheme Editor", p->label, false, b, 2, 0, dialog_done, (void *)(intptr_t)prop);
        if (E.dlg) ui_dialog_set_text(E.dlg, v);
        break;
    }
    case SE_CHOICE: {
        ui_menu_item it[16];
        char labels[16][64];
        size_t n = 0;
        for (const char *c = p->choices; *c && n < 16;) {
            size_t l = strcspn(c, ",");
            snprintf(labels[n], sizeof labels[n], "%.*s", (int)l, c);
            labels[n][0] = (char)(labels[n][0] >= 'a' && labels[n][0] <= 'z' ? labels[n][0] - 32 : labels[n][0]);
            it[n] = (ui_menu_item){ .id = (int64_t)n + 1, .label = labels[n], .enabled = true, .checked = !strncasecmp(c, v, l) && strlen(v) == l };
            n++;
            c += l + (c[l] == ',');
        }
        ui_rect l = list_rect();
        ui_menu_popup(E.win, it, n, l.x + 52, l.y + 4 + row_y_of(prop) - E.scroll + row_h(), serial, choice_chosen, (void *)(intptr_t)prop);
        break;
    }
    }
}

/* ------------------------------------------------------------ dialogs, menus */

static void after_saved_or_not(void)
{
    int p = E.pending;
    E.pending = 0;
    if (p == 1) ui_app_quit(E.app);
    else if (p == 2 && E.pending_open >= 0 && E.pending_open < E.nschemes) { open_scheme(E.pending_open); damage(); }
    else if (p == 3) { new_scheme(-1); damage(); }
    else if (p == 4 && E.pending_open >= 0 && E.pending_open < E.nschemes) { new_scheme(E.pending_open); damage(); }
    else if (p == 5) { import_file(E.pending_path); damage(); }
}

static void unless_changed(int what)
{
    E.pending = what;
    bool changed = E.address[0] ? dirty() : E.nundo > 0 || !se_values_equal(&E.cur, &E.saved);   /* (a copy not touched: nothing to keep) */
    if (!changed) { after_saved_or_not(); return; }
    if (E.dlg) return;
    const char *const buttons[] = { "~Save", "~Don't save", "Cancel" };
    char m[300];
    snprintf(m, sizeof m, "Save the changes to %s?", E.title);
    E.dlg_kind = D_ASK_SAVE;
    E.dlg = ui_dialog_open(E.app, "Scheme Editor", m, buttons, 3, 0, dialog_done, NULL);
}

static void dialog_done(void *ctx, int choice)
{
    ui_dialog *d = E.dlg;
    int kind = E.dlg_kind;
    E.dlg = NULL;
    char t[256] = "";
    if (d && (kind == D_NUMBER || kind == D_TEXT || kind == D_SAVE_NEW || kind == D_EXPORT || kind == D_IMPORT)) {
        const char *s = ui_dialog_text(d);
        snprintf(t, sizeof t, "%s", s ? s : "");
    }
    switch (kind) {
    case D_ASK_SAVE:
        if (choice == 0) { if (save()) after_saved_or_not(); else E.pending = 0; }
        else if (choice == 1) { se_values_copy(&E.cur, &E.saved); E.nundo = 0; after_saved_or_not(); }
        else E.pending = 0;
        break;
    case D_NUMBER:
    case D_TEXT:
        if (choice == 0) change((int)(intptr_t)ctx, t);
        break;
    case D_SAVE_NEW:
        if (choice == 0 && t[0] && E.is_new && !E.address[0] && !strcasecmp(t, E.title) && scheme_find(t) < 0) { save(); break; }
        if (choice == 0 && t[0]) {
            if (strchr(t, ';')) { say("A scheme's name cannot hold \";\""); break; }
            if (scheme_find(t) >= 0) { say("There is a scheme named %s already", t); break; }
            snprintf(E.title, sizeof E.title, "%s", t);
            E.address[0] = 0;
            save();
        }
        break;
    case D_EXPORT:
        if (choice == 0 && t[0]) export_file(t);
        break;
    case D_IMPORT:
        if (choice == 0 && t[0]) {
            if (t[0] == '~' && t[1] == '/') snprintf(E.pending_path, sizeof E.pending_path, "%s%s", getenv("HOME") ? getenv("HOME") : "", t + 1);
            else snprintf(E.pending_path, sizeof E.pending_path, "%s", t);
            unless_changed(5);
        }
        break;
    default:
        break;
    }
    damage();
}

static void about(void)
{
    if (E.dlg) return;
    const char *const b[] = { "OK" };
    E.dlg_kind = D_INFO;
    E.dlg = ui_dialog_open(E.app, "Scheme Editor",
                           "Scheme Editor, Objectspace's own: a scheme's colours, sizes and style, with a preview.\n"
                           "Choose a part on the right (a click, or Up and Down) and press Enter or double-click it to change it; "
                           "a colour from the Colour Palette dropped on a part sets it. Ctrl+Z undo, Ctrl+Y redo, Ctrl+S save.",
                           b, 1, 0, dialog_done, NULL);
    if (E.dlg) ui_dialog_set_kind(E.dlg, UI_DIALOG_INFO);
}

/* The name of a new scheme (title: the dialog's). */
static void name_dialog(const char *title, const char *start)
{
    if (E.dlg) return;
    const char *const b[] = { "Save", "Cancel" };
    E.dlg_kind = D_SAVE_NEW;
    E.dlg = ui_dialog_open_entry(E.app, title, "The new scheme's name:", false, b, 2, 0, dialog_done, NULL);
    if (E.dlg) ui_dialog_set_text(E.dlg, start);
}

static void ask_name(void) { name_dialog("Save the new scheme", E.title); }

static void menu_chosen(void *arg, int64_t id)
{
    (void)arg;
    switch (id) {
    case 101: save_cmd(); break;
    case 102: {
        char start[160];
        if (E.is_new) snprintf(start, sizeof start, "%s", E.title);
        else copy_title(E.title, start, sizeof start);
        name_dialog("Save as a new scheme", start);
        break;
    }
    case 105: unless_changed(3); break;
    case 106: ask_export(); break;
    case 107: ask_file(D_IMPORT, "Import - Scheme Editor", "Import a scheme from the file (.osdscheme):", "~/", "Import"); break;
    case 103: use_scheme(); break;
    case 104: unless_changed(1); break;
    case 201: undo(true); break;
    case 202: undo(false); break;
    case 203: edit_prop(E.sel, ui_app_input_serial(E.app)); break;
    case 301: about(); break;
    default:
        if (id >= 1000 && id < 1000 + E.nschemes) { E.pending_open = (int)id - 1000; unless_changed(2); }
        else if (id >= 2000 && id < 2000 + E.nschemes) { E.pending_open = (int)id - 2000; unless_changed(4); }
        break;
    }
    damage();
}

static void open_menu(int m, uint32_t serial)
{
    ui_menu_item it[16];
    ui_menu_item sub[32], nsub[33];
    char like[32][160];
    size_t n = 0;
#define ADD(i, l, on) it[n++] = (ui_menu_item){ .id = (i), .label = (char *)(l), .enabled = (on) }
#define SEP() it[n++] = (ui_menu_item){ .id = 0, .label = (char *)"-" }
    switch (m) {
    case 0:
        nsub[0] = (ui_menu_item){ .id = 105, .label = (char *)"From three colours...", .enabled = true };
        for (int i = 0; i < E.nschemes; i++) {
            snprintf(like[i], sizeof like[i], "Like %s", E.schemes[i].title);
            nsub[i + 1] = (ui_menu_item){ .id = 2000 + i, .label = like[i], .enabled = true };
        }
        it[n++] = (ui_menu_item){ .id = 0, .label = (char *)"New scheme", .enabled = true, .items = nsub, .nitems = (size_t)E.nschemes + 1 };
        for (int i = 0; i < E.nschemes; i++)
            sub[i] = (ui_menu_item){ .id = 1000 + i, .label = E.schemes[i].title, .enabled = true,
                                     .checked = !strcmp(E.schemes[i].address, E.address) };
        it[n++] = (ui_menu_item){ .id = 0, .label = (char *)"Open", .enabled = E.nschemes > 0, .items = sub, .nitems = (size_t)E.nschemes };
        SEP();
        ADD(101, "Save\tCtrl+S", true); ADD(102, "Save as a new scheme...", true); ADD(103, "Use this scheme", true);
        SEP(); ADD(107, "Import...", true); ADD(106, "Export...", true);
        SEP(); ADD(104, "Close", true);
        break;
    case 1:
        ADD(201, "Undo\tCtrl+Z", E.nundo > 0); ADD(202, "Redo\tCtrl+Y", E.nredo > 0); SEP();
        ADD(203, "Change...\tEnter", E.sel >= 0);
        break;
    default:
        ADD(301, "About and keys", true);
        break;
    }
#undef ADD
#undef SEP
    ui_rect t = menu_title_rect(m);
    ui_menu_popup(E.win, it, n, t.x, t.y + t.h, serial, menu_chosen, NULL);
}

static void row_menu_chosen(void *arg, int64_t id)
{
    (void)arg;
    if (id == 203) edit_prop(E.sel, ui_app_input_serial(E.app));
    else if (id == 204) change(E.sel, "");
    damage();
}

/* ------------------------------------------------------------ input */

static void choose(int prop)
{
    if (prop < 0) return;
    E.sel = prop;
    show_row(prop);
    if (E.debug) fprintf(stderr, "schemeedit: chosen %s\n", is_qs(prop) ? qs_labels[prop - QS_FACE] : se_props[prop].key);
    say_info("%s: Enter or a double click changes it%s", label_of(prop), is_qs(prop) ? " (the rest worked out again)" : "");
}

static void e_pointer(ui_surface *s, const ui_pointer_event *e)
{
    ui_hit h = ui_frame_hit(s, e->x, e->y);
    if (e->kind != UI_PRESS || h != UI_HIT_CLIENT) ui_frame_pointer(s, e);
    if (h != UI_HIT_CLIENT && e->kind != UI_RELEASE) return;
    if (e->kind == UI_WHEEL) {
        if (ui_rect_has(list_rect(), e->x, e->y)) { E.scroll += e->wheel * 2; clamp_scroll(); damage(); }
        return;
    }
    if (e->kind == UI_MOTION || e->kind == UI_LEAVE) {   /* the part under the pointer, outlined and named */
        ui_rect was = E.hover_r;
        int hv = e->kind == UI_MOTION && ui_rect_has(preview_rect(), e->x, e->y) ? part_at(e->x, e->y, &E.hover_r) : -1;
        if (hv != E.hover || memcmp(&was, &E.hover_r, sizeof was)) {
            E.hover = hv;
            if (hv >= 0) say_info("%s (a click chooses it)", se_props[hv].label);
            damage();
        }
        return;
    }
    if (e->kind == UI_RELEASE) {
        int b = E.pressed_btn;
        E.pressed_btn = 0;
        if (b && ui_rect_has(button_rect(b), e->x, e->y)) {
            if (b == 1) save_cmd();
            else if (b == 2) use_scheme();
            else undo(true);
        }
        damage();
        return;
    }
    if (e->kind != UI_PRESS) return;
    for (int m = 0; m < NMENUS; m++)
        if (ui_rect_has(menu_title_rect(m), e->x, e->y)) { open_menu(m, e->serial); return; }
    for (int b = 1; b <= 3; b++)
        if (ui_rect_has(button_rect(b), e->x, e->y) && e->button == UI_BTN1) { E.pressed_btn = b; damage(); return; }
    if (ui_rect_has(preview_rect(), e->x, e->y)) {   /* a part of the preview: chosen; twice: changed */
        int pp = part_at(e->x, e->y, NULL);
        if (pp >= 0) {
            choose(pp);
            if (e->button == UI_BTN1 && e->clicks == 2) edit_prop(pp, e->serial);
        }
        return;
    }
    int prop = prop_at(e->x, e->y);
    if (prop >= 0) {
        choose(prop);
        if (e->button == UI_BTN1 && e->clicks == 2) edit_prop(prop, e->serial);
        else if (e->button == UI_BTN2 && !is_qs(prop)) {
            const se_prop *p = &se_props[prop];
            ui_menu_item it[2];
            size_t n = 0;
            it[n++] = (ui_menu_item){ .id = 203, .label = (char *)(p->kind == SE_COLOR || p->kind == SE_COLOR_OPT ? "Edit colour..." : "Change..."), .enabled = true };
            if (p->kind == SE_COLOR_OPT)
                it[n++] = (ui_menu_item){ .id = 204, .label = (char *)(!strcmp(p->key, "bar") ? "Same as the face" : "Same as the text"),
                                          .enabled = *se_get(&E.cur, p->key) != 0 };
            ui_menu_popup(E.win, it, n, e->x, e->y, e->serial, row_menu_chosen, NULL);
        }
    }
}

static void e_key(ui_surface *s, const ui_key_event *e)
{
    (void)s;
    bool ctrl = e->mods & UI_MOD_CTRL, shift = e->mods & UI_MOD_SHIFT;
    uint32_t k = e->sym >= XKB_KEY_A && e->sym <= XKB_KEY_Z ? e->sym + 32 : e->sym;
    if (e->mods & UI_MOD_ALT) {
        if (k == XKB_KEY_s) { save_cmd(); return; }
        if (k == XKB_KEY_u) { use_scheme(); return; }
        for (int m = 0; m < NMENUS; m++) if (k == (uint32_t)(menu_titles[m][0] | 32)) { open_menu(m, ui_app_input_serial(E.app)); return; }
        return;
    }
    if (k == XKB_KEY_F10) { open_menu(0, ui_app_input_serial(E.app)); return; }
    if (ctrl) {
        if (k == XKB_KEY_z) undo(!shift);
        else if (k == XKB_KEY_y) undo(false);
        else if (k == XKB_KEY_s) save_cmd();
        damage();
        return;
    }
    /* Up and Down through the parts (headings passed over) */
    int step = k == XKB_KEY_Up ? -1 : k == XKB_KEY_Down ? 1 : k == XKB_KEY_Page_Up ? -8 : k == XKB_KEY_Page_Down ? 8 : 0;
    if (step) {
        list_row r[128];
        int n = rows(r, 128), at = 0;
        for (int i = 0; i < n; i++) if (r[i].prop == E.sel) at = i;
        int dir = step > 0 ? 1 : -1, left = abs(step), i = at;
        while (left > 0) {
            int j = i + dir;
            while (j >= 0 && j < n && r[j].prop < 0) j += dir;
            if (j < 0 || j >= n) break;
            i = j;
            left--;
        }
        choose(r[i].prop);
        return;
    }
    if (k == XKB_KEY_Home) { choose(E.quick ? QS_FACE : 0); return; }
    if (k == XKB_KEY_End) { choose((int)se_nprops - 1); return; }
    if (k == XKB_KEY_Return || k == XKB_KEY_KP_Enter || k == XKB_KEY_F2) { edit_prop(E.sel, ui_app_input_serial(E.app)); return; }
    if (k == XKB_KEY_Delete && E.sel >= 0 && !is_qs(E.sel) && se_props[E.sel].kind == SE_COLOR_OPT) { change(E.sel, ""); damage(); }
}

static void e_resized(ui_surface *s, double w, double h)
{
    (void)w; (void)h;
    clamp_scroll();
    ui_surface_damage_all(s);
}

static void e_close(ui_surface *s)
{
    (void)s;
    unless_changed(1);
}

/* a colour from the Colour Palette dropped on a part: set */
static uint32_t e_drag_motion(ui_surface *s, double x, double y, const char *const *mimes, size_t n, uint32_t src_actions,
                              unsigned mods, const char **mime)
{
    (void)s; (void)src_actions; (void)mods;
    int prop = prop_at(x, y);
    if (prop < 0 || prop == QS_STYLE || (!is_qs(prop) && se_props[prop].kind != SE_COLOR && se_props[prop].kind != SE_COLOR_OPT)) return 0;
    for (size_t i = 0; i < n; i++)
        if (!strcmp(mimes[i], UI_MIME_COLOR)) { *mime = mimes[i]; return UI_DND_COPY; }
    return 0;
}

static uint32_t e_drop(ui_surface *s, double x, double y, const char *mime, const char *data, size_t len, uint32_t action,
                       uint32_t start_action, unsigned mods)
{
    (void)s; (void)mime; (void)action; (void)start_action; (void)mods;
    int prop = prop_at(x, y);
    char hex[8];
    snprintf(hex, sizeof hex, "%.*s", (int)(len < 7 ? len : 7), data);
    if (prop < 0 || prop == QS_STYLE) return 0;
    choose(prop);
    change(prop, hex);
    damage();
    return UI_DND_COPY;
}

static const ui_surface_ops e_ops = {
    .draw = e_draw, .pointer = e_pointer, .key = e_key, .resized = e_resized, .close = e_close,
    .drag_motion = e_drag_motion, .drop = e_drop,
};

static void prefs_changed(void)
{
    term_prefs n;
    if (!term_setup_read(&n)) return;
    E.prefs = n;
    read_setup();
    ui_app_restyle(E.app);
    ui_frame_damage(E.win);
    damage();
}

int main(int argc, char **argv)
{
    const char *want = NULL, *select = NULL;
    bool new_one = false, export_now = false;
    const char *file = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) { printf("osd-schemeedit %s\n", OSD_VERSION); return 0; }
        if (!strcmp(argv[i], "--scheme") && i + 1 < argc) want = argv[++i];
        else if (!strcmp(argv[i], "--select") && i + 1 < argc) select = argv[++i];
        else if (!strcmp(argv[i], "--new")) new_one = true;
        else if (!strcmp(argv[i], "--export")) export_now = true;
        else if (argv[i][0] != '-' && !file) file = argv[i];
        else {
            fprintf(stderr, "usage: osd-schemeedit [--new | --scheme TITLE-OR-ADDRESS [--export] | FILE.osdscheme] [--select KEY]\n");
            return 2;
        }
    }
    E.debug = getenv("OSD_DEBUG_SCHEMEEDIT") != NULL;
    E.hover = -1;
    E.app = ui_app_new();
    if (!E.app) return 1;
    term_setup_read(&E.prefs);
    E.win = ui_window_new(E.app, &e_ops, NULL, "io.github.sungsookhim.Objectspace.SchemeEditor", 1040, 680);
    se_values_read(&E.cur, "");
    se_values_read(&E.saved, "");
    if (!read_setup() || !E.nschemes) {
        char *d = ui_scheme_describe("classic");   /* (no osdd: Classic's, nothing to save to) */
        se_values_read(&E.cur, d);
        se_values_read(&E.saved, d);
        free(d);
        snprintf(E.title, sizeof E.title, "Classic (copy)");
        say("Objectspace's service is not running: nothing can be saved");
        set_title();
    } else if (file) {   /* (a file: imported, a new scheme; unreadable: a new one from three colours) */
        if (!import_file(file)) {
            char why[400];
            snprintf(why, sizeof why, "%s", E.msg);
            new_scheme(-1);
            say("%s", why);
        }
    } else if (new_one || !want) {   /* (no scheme named: a new one, from three colours) */
        new_scheme(-1);
    } else {
        int i = scheme_find(want ? want : E.in_use);
        if (i < 0) i = scheme_find("Classic");
        open_scheme(i < 0 ? 0 : i);
        if (want && scheme_find(want) < 0) say("No scheme %s: %s opened", want, E.schemes[i < 0 ? 0 : i].title);
    }
    const se_prop *sp = select ? se_prop_of(select) : NULL;
    if (sp) E.sel = (int)(sp - se_props);
    else if (!E.quick) E.sel = 0;
    show_row(E.sel);
    term_setup_watch(E.app, &E.prefs, prefs_changed);
    E.export_at_first = export_now;   /* (a scheme's menu, Export...: asked at the first draw) */
    ui_app_run(E.app);
    clear_schemes();
    clear_history();
    se_values_free(&E.cur);
    se_values_free(&E.saved);
    return 0;
}
