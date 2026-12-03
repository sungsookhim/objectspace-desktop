/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * The Icon Editor (0.9 step 8; v0.9-design 5; the owner's mockup of
 * 2026-12-02): an icon's sizes, one edited big, all shown at their own
 * size; pencil, line, rectangle, ellipse, fill, picker, eraser, select
 * and move; a palette with transparency, the left button's colour and the
 * right's; undo; zoom; a grid. Opened on an icon package (.osdicon) or a
 * PNG, or on an object's icon (--object TARGET: saved as a package of the
 * user's, set as the object's icon through osd set).
 *
 *   osd-iconedit [FILE]
 *   osd-iconedit --object TARGET [--key icon] [--title TITLE] [--import IMAGE] [FILE]
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "iconedit_core.h"
#include "term_setup.h"
#include "ui.h"

extern char **environ;

enum { T_PENCIL, T_LINE, T_RECT, T_ELLIPSE, T_FILL, T_PICKER, T_ERASER, T_SELECT, NTOOLS };
static const char *const tool_names[NTOOLS] = { "Pencil", "Line", "Rectangle", "Ellipse", "Fill", "Picker", "Eraser", "Select" };
static const uint32_t tool_keys[NTOOLS] = { XKB_KEY_p, XKB_KEY_l, XKB_KEY_r, XKB_KEY_o, XKB_KEY_f, XKB_KEY_k, XKB_KEY_e, XKB_KEY_s };

#define NPAL 20
static const uint32_t palette[NPAL] = {
    0xFF000000, 0xFF808080, 0xFFC0C0C0, 0xFFFFFFFF, 0xFF800000, 0xFFFF0000, 0xFF808000, 0xFFFFFF00,
    0xFF008000, 0xFF00FF00, 0xFF008080, 0xFF00FFFF, 0xFF000080, 0xFF0000FF, 0xFF800080, 0xFFFF00FF,
    0xFFD23A30, 0xFFF2C42C, 0xFF3CA84A, 0xFF3A6CD2,
};

#define NUNDO 30
#define PAD 12
#define LEFT_W 96
#define RIGHT_W 344
#define TOOL_B 40
#define SWATCH 22

static struct {
    ui_app *app;
    ui_surface *win;
    ie_doc doc, snap;          /* snap: as it was when a stroke began (shapes, moving) */
    ie_doc undo[NUNDO], redo[NUNDO];
    int nundo, nredo;
    int cur;                   /* the size edited (ie_sizes[cur]) */
    int zoom;                  /* 0: to fit */
    int vx, vy;                /* the view's top left (icon pixels), when it is bigger than its room */
    bool grid;
    int tool;
    uint32_t col[2];           /* the left button's, the right's */
    /* a stroke */
    bool down;
    int btn, x0, y0, lx, ly;
    /* the selection (inclusive), and moving it */
    bool sel, moving;
    int sx0, sy0, sx1, sy1, mdx, mdy;
    uint32_t *clip;            /* copied pixels */
    int cw, ch;
    int hx, hy;                /* the pixel under the pointer (-1: none) */
    char path[PATH_MAX];       /* the package (or PNG) it was read from / saved to */
    char object[PATH_MAX], key[64], otitle[256];   /* --object: whose icon */
    bool dirty;
    char msg[400];
    ui_dialog *dlg;            /* the one open */
    int dlg_kind;
    term_prefs prefs;
} E;

/* ----------------------------------------------------------- geometry */

static double line_h(void) { return ceil(ui_font_line_h(UI_FONT_REGULAR)); }
static double menubar_h(void) { return line_h() + 8; }
static double status_h(void) { return line_h() + 8; }
static double top_y(void) { return ui_frame_client(E.win).y + menubar_h() + 8; }
static int px_now(void) { return ie_sizes[E.cur]; }

static const char *const menu_titles[] = { "File", "Edit", "Size", "View", "Help" };
#define NMENUS 5
static ui_rect menu_title_rect(int i)
{
    ui_rect c = ui_frame_client(E.win);
    double x = c.x + 6;
    for (int k = 0; k < i; k++) x += ui_text_width(UI_FONT_REGULAR, menu_titles[k]) + 18;
    return (ui_rect){ x, c.y + 2, ui_text_width(UI_FONT_REGULAR, menu_titles[i]) + 14, menubar_h() - 4 };
}

static ui_rect tool_rect(int i)
{
    ui_rect c = ui_frame_client(E.win);
    return (ui_rect){ c.x + PAD + (i % 2) * (TOOL_B + 4), top_y() + line_h() + 4 + (i / 2) * (TOOL_B + 4), TOOL_B, TOOL_B };
}

static double colours_y(void) { return tool_rect(NTOOLS - 1).y + TOOL_B + line_h() + 18; }

static ui_rect swatch_rect(int i)   /* NPAL: Transparent */
{
    ui_rect c = ui_frame_client(E.win);
    double y = colours_y() + line_h() + 4;
    if (i == NPAL) return (ui_rect){ c.x + PAD, y + 5 * SWATCH, 2 * SWATCH - 2, SWATCH - 2 };
    return (ui_rect){ c.x + PAD + (i % 4) * SWATCH, y + (i / 4) * SWATCH, SWATCH - 2, SWATCH - 2 };
}

static ui_rect chosen_rect(int b)   /* the left button's colour, the right's behind it */
{
    ui_rect t = swatch_rect(NPAL);
    double y = t.y + t.h + 14;
    return b == 0 ? (ui_rect){ t.x, y, 36, 36 } : (ui_rect){ t.x + 22, y + 18, 36, 36 };
}

/* the canvas's room, and the canvas in it (it may be bigger: then from vx, vy) */
static ui_rect canvas_room(void)
{
    ui_rect c = ui_frame_client(E.win);
    double x = c.x + PAD + LEFT_W + PAD, y = top_y() + line_h() + 4;
    double w = c.w - (x - c.x) - RIGHT_W - PAD, h = c.y + c.h - status_h() - PAD - y;
    return (ui_rect){ x, y, fmax(w, 40), fmax(h, 40) };
}

static int zoom_fit(void)
{
    ui_rect r = canvas_room();
    int z = (int)floor(fmin(r.w, r.h) / px_now());
    return z < 1 ? 1 : z;
}

static int zoom_now(void) { return E.zoom ? E.zoom : zoom_fit(); }

static void clamp_view(void)
{
    ui_rect r = canvas_room();
    int z = zoom_now(), px = px_now();
    int vw = (int)(r.w / z), vh = (int)(r.h / z);
    if (E.vx > px - vw) E.vx = px - vw;
    if (E.vy > px - vh) E.vy = px - vh;
    if (E.vx < 0) E.vx = 0;
    if (E.vy < 0) E.vy = 0;
}

static ui_rect canvas_rect(void)   /* (the part of the picture shown) */
{
    ui_rect r = canvas_room();
    int z = zoom_now(), px = px_now();
    double w = fmin(r.w, (px - E.vx) * z), h = fmin(r.h, (px - E.vy) * z);
    return (ui_rect){ r.x, r.y, floor(w / z) * z, floor(h / z) * z };
}

static void pixel_at(double x, double y, int *px, int *py)
{
    ui_rect r = canvas_rect();
    int z = zoom_now();
    *px = (int)floor((x - r.x) / z) + E.vx;
    *py = (int)floor((y - r.y) / z) + E.vy;
}

/* where each size is shown at its own size: 256; 128 and 96; 64 to 16 */
static ui_rect size_rect(int i)
{
    ui_rect c = ui_frame_client(E.win);
    double rx = c.x + c.w - RIGHT_W, y0 = top_y() + line_h() + 4, lab = line_h() + 10;
    int px = ie_sizes[i];
    if (px == 256) return (ui_rect){ rx, y0, 256, 256 };
    double y1 = y0 + 256 + lab;
    if (px == 128) return (ui_rect){ rx, y1, 128, 128 };
    if (px == 96) return (ui_rect){ rx + 128 + 20, y1 + 32, 96, 96 };
    double y2 = y1 + 128 + lab, x = rx;
    for (int k = 3; k < i; k++) {   /* (room for its label: "24: none") */
        char l[16];
        snprintf(l, sizeof l, "%d: none", ie_sizes[k]);
        x += fmax(ie_sizes[k], ui_text_width(UI_FONT_REGULAR, l)) + 12;
    }
    return (ui_rect){ x, y2 + 64 - px, px, px };
}

static ui_rect size_button(int b)   /* 0 Make from another..., 1 Remove */
{
    ui_rect r = size_rect(IE_NSIZES - 1);
    double y = r.y + r.h + line_h() + 16, x = ui_frame_client(E.win).x + ui_frame_client(E.win).w - RIGHT_W;
    double w0 = ui_text_width(UI_FONT_REGULAR, "Make from another...") + 28;
    return b == 0 ? (ui_rect){ x, y, w0, line_h() + 12 } : (ui_rect){ x + w0 + 8, y, ui_text_width(UI_FONT_REGULAR, "Remove") + 28, line_h() + 12 };
}

/* ----------------------------------------------------------- state */

static void damage(void) { ui_surface_damage_all(E.win); }

static void set_title(void)
{
    char t[PATH_MAX + 300];
    const char *b = strrchr(E.path, '/');
    if (E.object[0]) snprintf(t, sizeof t, "%s's icon - Icon Editor", E.otitle[0] ? E.otitle : "The object");
    else snprintf(t, sizeof t, "%s - Icon Editor", E.path[0] ? (b ? b + 1 : E.path) : "Untitled");
    ui_window_set_title(E.win, t);
    ui_frame_damage(E.win);
}

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(E.msg, sizeof E.msg, fmt, ap);
    va_end(ap);
    damage();
}

static void push_undo(void)
{
    if (E.nundo == NUNDO) {   /* (the oldest goes) */
        ie_free(&E.undo[0]);
        memmove(&E.undo[0], &E.undo[1], sizeof E.undo[0] * (NUNDO - 1));
        memset(&E.undo[NUNDO - 1], 0, sizeof E.undo[0]);
        E.nundo--;
    }
    ie_copy(&E.undo[E.nundo++], &E.doc);
    for (int k = 0; k < E.nredo; k++) ie_free(&E.redo[k]);
    E.nredo = 0;
    E.dirty = true;
}

static void undo(bool back)
{
    ie_doc *from = back ? E.undo : E.redo, *to = back ? E.redo : E.undo;
    int *nf = back ? &E.nundo : &E.nredo, *nt = back ? &E.nredo : &E.nundo;
    if (!*nf) { say("Nothing to %s", back ? "undo" : "redo"); return; }
    if (*nt == NUNDO) { ie_free(&to[0]); memmove(&to[0], &to[1], sizeof to[0] * (NUNDO - 1)); memset(&to[NUNDO - 1], 0, sizeof to[0]); (*nt)--; }
    ie_copy(&to[(*nt)++], &E.doc);
    ie_copy(&E.doc, &from[--*nf]);
    ie_free(&from[*nf]);
    E.sel = false;
    E.dirty = true;
    say("%s", back ? "Undone" : "Redone");
}

static void clear_history(void)
{
    for (int k = 0; k < E.nundo; k++) ie_free(&E.undo[k]);
    for (int k = 0; k < E.nredo; k++) ie_free(&E.redo[k]);
    E.nundo = E.nredo = 0;
}

static void choose_size(int i)
{
    if (i < 0 || i >= IE_NSIZES || i == E.cur) return;
    E.cur = i;
    E.sel = false;
    E.vx = E.vy = 0;
    if (E.zoom && E.zoom > zoom_fit() * 4) E.zoom = 0;
    say("%d x %d%s", ie_sizes[i], ie_sizes[i], E.doc.have[i] ? "" : ": none yet (drawn on, or Make from another...)");
}

/* ----------------------------------------------------------- drawing the window */

static void checker(cairo_t *cr, ui_rect r, double sq)
{
    ui_fill(cr, r, (ui_color){ 1, 1, 1, 1 });
    cairo_save(cr);
    cairo_rectangle(cr, r.x, r.y, r.w, r.h);
    cairo_clip(cr);
    cairo_set_source_rgb(cr, 0.86, 0.86, 0.86);
    for (double y = 0; y < r.h; y += sq)
        for (double x = ((int)(y / sq) % 2) * sq; x < r.w; x += 2 * sq) cairo_rectangle(cr, r.x + x, r.y + y, sq, sq);
    cairo_fill(cr);
    cairo_restore(cr);
}

static void draw_image(cairo_t *cr, int i, double x, double y, double scale, int vx, int vy, ui_rect clip_to)
{
    cairo_save(cr);
    cairo_rectangle(cr, clip_to.x, clip_to.y, clip_to.w, clip_to.h);
    cairo_clip(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, scale, scale);
    cairo_surface_flush(E.doc.img[i]);
    cairo_set_source_surface(cr, E.doc.img[i], -vx, -vy);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
    cairo_paint(cr);
    cairo_restore(cr);
}

static void tool_glyph(cairo_t *cr, int t, ui_rect r)
{
    double x = r.x + 8, y = r.y + 8, s = r.w - 16;
    cairo_save(cr);
    cairo_set_line_width(cr, 2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    ui_set_color(cr, ui_scheme_now.text);
    switch (t) {
    case T_PENCIL:
        cairo_set_source_rgb(cr, 0.95, 0.77, 0.17);
        cairo_set_line_width(cr, 5);
        cairo_move_to(cr, x + s * 0.2, y + s * 0.8); cairo_line_to(cr, x + s * 0.8, y + s * 0.2); cairo_stroke(cr);
        ui_set_color(cr, ui_scheme_now.text);
        cairo_set_line_width(cr, 3);
        cairo_move_to(cr, x + s * 0.12, y + s * 0.88); cairo_line_to(cr, x + s * 0.24, y + s * 0.76); cairo_stroke(cr);
        break;
    case T_LINE: cairo_move_to(cr, x + 2, y + s - 2); cairo_line_to(cr, x + s - 2, y + 2); cairo_stroke(cr); break;
    case T_RECT: cairo_rectangle(cr, x + 2, y + s * 0.25, s - 4, s * 0.5); cairo_stroke(cr); break;
    case T_ELLIPSE:
        cairo_save(cr); cairo_translate(cr, x + s / 2, y + s / 2); cairo_scale(cr, 1, 0.7);
        cairo_arc(cr, 0, 0, s / 2 - 2, 0, 2 * M_PI); cairo_restore(cr); cairo_stroke(cr); break;
    case T_FILL:
        cairo_move_to(cr, x + s * 0.15, y + s * 0.45); cairo_line_to(cr, x + s * 0.55, y + s * 0.15);
        cairo_line_to(cr, x + s * 0.85, y + s * 0.55); cairo_line_to(cr, x + s * 0.45, y + s * 0.85); cairo_close_path(cr); cairo_stroke(cr);
        cairo_set_source_rgb(cr, 0.23, 0.42, 0.82);
        cairo_arc(cr, x + s * 0.85, y + s * 0.85, s * 0.13, 0, 2 * M_PI); cairo_fill(cr);
        break;
    case T_PICKER:
        cairo_set_line_width(cr, 3);
        cairo_move_to(cr, x + s * 0.15, y + s * 0.85); cairo_line_to(cr, x + s * 0.65, y + s * 0.35); cairo_stroke(cr);
        cairo_arc(cr, x + s * 0.75, y + s * 0.25, s * 0.17, 0, 2 * M_PI); cairo_fill(cr);
        break;
    case T_ERASER:
        cairo_move_to(cr, x + s * 0.1, y + s * 0.6); cairo_line_to(cr, x + s * 0.5, y + s * 0.2);
        cairo_line_to(cr, x + s * 0.9, y + s * 0.6); cairo_line_to(cr, x + s * 0.5, y + s); cairo_close_path(cr);
        cairo_set_source_rgb(cr, 0.9, 0.51, 0.59); cairo_fill_preserve(cr);
        ui_set_color(cr, ui_scheme_now.text); cairo_stroke(cr);
        break;
    case T_SELECT: {
        double dash[] = { 3, 3 };
        cairo_set_line_width(cr, 1.5);
        cairo_set_dash(cr, dash, 2, 0);
        cairo_rectangle(cr, x + 2.5, y + 4.5, s - 5, s - 9); cairo_stroke(cr);
        break;
    }
    }
    cairo_restore(cr);
}

static void swatch(cairo_t *cr, ui_rect r, uint32_t c)
{
    if ((c >> 24) < 255) checker(cr, r, 5);
    cairo_set_source_rgba(cr, ((c >> 16) & 255) / 255.0, ((c >> 8) & 255) / 255.0, (c & 255) / 255.0, (c >> 24) / 255.0);
    cairo_rectangle(cr, r.x, r.y, r.w, r.h);
    cairo_fill(cr);
    ui_bevel(cr, (ui_rect){ r.x - 1, r.y - 1, r.w + 2, r.h + 2 }, false);
}

static void text(cairo_t *cr, ui_font f, double x, double y, const char *s, ui_color c)
{
    ui_set_color(cr, c);
    ui_text_draw(cr, f, x, y + ui_font_ascent(f), s, 0);
}

static void e_draw(ui_surface *s, cairo_t *cr, ui_rect clip)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_frame_draw(s, cr, clip, ui_window_title(s));
    ui_rect c = ui_frame_client(s);
    ui_fill(cr, c, k->face);
    /* the menu bar */
    for (int i = 0; i < NMENUS; i++) {
        ui_rect t = menu_title_rect(i);
        text(cr, UI_FONT_REGULAR, t.x + 7, t.y + (t.h - line_h()) / 2, menu_titles[i], k->text);
        double ux = t.x + 7, uw = ui_text_width(UI_FONT_REGULAR, (char[]){ menu_titles[i][0], 0 });
        ui_fill(cr, (ui_rect){ ux, t.y + (t.h + line_h()) / 2 - 1, uw, 1 }, k->text);   /* (its Alt letter) */
    }
    ui_fill(cr, (ui_rect){ c.x, c.y + menubar_h(), c.w, 1 }, k->shadow);
    ui_fill(cr, (ui_rect){ c.x, c.y + menubar_h() + 1, c.w, 1 }, k->light);
    /* tools */
    double ty = top_y();
    text(cr, UI_FONT_BOLD, c.x + PAD, ty, "Tools", k->text);
    for (int i = 0; i < NTOOLS; i++) {
        ui_rect r = tool_rect(i);
        ui_draw_button(cr, r, i == E.tool, false);
        tool_glyph(cr, i, i == E.tool ? (ui_rect){ r.x + 1, r.y + 1, r.w, r.h } : r);
    }
    text(cr, UI_FONT_REGULAR, c.x + PAD, tool_rect(NTOOLS - 1).y + TOOL_B + 6, tool_names[E.tool], k->text);
    /* colours */
    text(cr, UI_FONT_BOLD, c.x + PAD, colours_y(), "Colours", k->text);
    for (int i = 0; i < NPAL; i++) swatch(cr, swatch_rect(i), palette[i]);
    ui_rect tr = swatch_rect(NPAL);
    swatch(cr, tr, 0);
    text(cr, UI_FONT_REGULAR, tr.x + tr.w + 6, tr.y + (tr.h - line_h()) / 2, "Clear", k->text);
    swatch(cr, chosen_rect(1), E.col[1]);
    swatch(cr, chosen_rect(0), E.col[0]);
    char a[16], b[16], l[64];
    ie_color_text(E.col[0], a, sizeof a);
    ie_color_text(E.col[1], b, sizeof b);
    ui_rect cr1 = chosen_rect(1);
    snprintf(l, sizeof l, "Left %s", (E.col[0] >> 24) ? a : "clear");
    text(cr, UI_FONT_REGULAR, c.x + PAD, cr1.y + cr1.h + 6, l, k->text);
    snprintf(l, sizeof l, "Right %s", (E.col[1] >> 24) ? b : "clear");
    text(cr, UI_FONT_REGULAR, c.x + PAD, cr1.y + cr1.h + 6 + line_h(), l, k->text);
    /* the canvas */
    int z = zoom_now(), px = px_now();
    ui_rect room = canvas_room(), cv = canvas_rect();
    char head[80];
    snprintf(head, sizeof head, "%d x %d, at %d%%", px, px, z * 100);
    text(cr, UI_FONT_BOLD, room.x, ty, head, k->text);
    ui_draw_sunken(cr, (ui_rect){ cv.x - 2, cv.y - 2, cv.w + 4, cv.h + 4 });
    checker(cr, cv, z >= 8 ? z / 2.0 : 8);
    draw_image(cr, E.cur, cv.x, cv.y, z, E.vx, E.vy, cv);
    if (E.grid && z >= 4) {
        cairo_save(cr);
        cairo_set_source_rgba(cr, 0.55, 0.55, 0.6, 0.55);
        cairo_set_line_width(cr, 1);
        for (double x = cv.x; x <= cv.x + cv.w + 0.5; x += z) { cairo_move_to(cr, floor(x) + 0.5, cv.y); cairo_line_to(cr, floor(x) + 0.5, cv.y + cv.h); }
        for (double y = cv.y; y <= cv.y + cv.h + 0.5; y += z) { cairo_move_to(cr, cv.x, floor(y) + 0.5); cairo_line_to(cr, cv.x + cv.w, floor(y) + 0.5); }
        cairo_stroke(cr);
        cairo_restore(cr);
    }
    if (E.sel) {   /* the selection: a dashed rectangle */
        int x0 = E.sx0 < E.sx1 ? E.sx0 : E.sx1, x1 = E.sx0 < E.sx1 ? E.sx1 : E.sx0;
        int y0 = E.sy0 < E.sy1 ? E.sy0 : E.sy1, y1 = E.sy0 < E.sy1 ? E.sy1 : E.sy0;
        double rx = cv.x + (x0 + E.mdx - E.vx) * z, ry = cv.y + (y0 + E.mdy - E.vy) * z;
        cairo_save(cr);
        cairo_rectangle(cr, cv.x, cv.y, cv.w, cv.h);
        cairo_clip(cr);
        double dash[] = { 4, 4 };
        cairo_set_line_width(cr, 1);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_rectangle(cr, floor(rx) + 0.5, floor(ry) + 0.5, (x1 - x0 + 1) * z - 1, (y1 - y0 + 1) * z - 1);
        cairo_stroke_preserve(cr);
        cairo_set_dash(cr, dash, 2, 0);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_stroke(cr);
        cairo_restore(cr);
    }
    if (E.hx >= 0 && z >= 6 && !E.down) {   /* the pixel under the pointer */
        cairo_save(cr);
        cairo_rectangle(cr, cv.x, cv.y, cv.w, cv.h);
        cairo_clip(cr);
        cairo_set_source_rgb(cr, 1, 0.9, 0);
        cairo_set_line_width(cr, 2);
        cairo_rectangle(cr, cv.x + (E.hx - E.vx) * z + 1, cv.y + (E.hy - E.vy) * z + 1, z - 2, z - 2);
        cairo_stroke(cr);
        cairo_restore(cr);
    }
    /* the sizes, each at its own size */
    ui_rect s0 = size_rect(0);
    text(cr, UI_FONT_BOLD, s0.x, ty, "Sizes (each at its size)", k->text);
    for (int i = 0; i < IE_NSIZES; i++) {
        ui_rect r = size_rect(i);
        char lab[32];
        if (E.doc.have[i]) {
            checker(cr, r, 8);
            draw_image(cr, i, r.x, r.y, 1, 0, 0, r);
            snprintf(lab, sizeof lab, "%d", ie_sizes[i]);
        } else {
            cairo_save(cr);
            double dash[] = { 3, 3 };
            cairo_set_dash(cr, dash, 2, 0);
            cairo_set_line_width(cr, 1);
            ui_set_color(cr, k->shadow);
            cairo_rectangle(cr, r.x + 0.5, r.y + 0.5, r.w - 1, r.h - 1);
            cairo_stroke(cr);
            cairo_restore(cr);
            snprintf(lab, sizeof lab, "%d: none", ie_sizes[i]);
        }
        text(cr, UI_FONT_REGULAR, r.x, r.y + r.h + 3, lab, E.doc.have[i] ? k->text : k->shadow);
        if (i == E.cur) {
            cairo_save(cr);
            ui_set_color(cr, k->selection);
            cairo_set_line_width(cr, 2);
            cairo_rectangle(cr, r.x - 4, r.y - 4, r.w + 8, r.h + 8);
            cairo_stroke(cr);
            cairo_restore(cr);
        }
    }
    for (int b = 0; b < 2; b++) {
        ui_rect r = size_button(b);
        ui_draw_button(cr, r, false, false);
        const char *l2 = b ? "Remove" : "Make from another...";
        text(cr, UI_FONT_REGULAR, r.x + (r.w - ui_text_width(UI_FONT_REGULAR, l2)) / 2, r.y + (r.h - line_h()) / 2, l2, k->text);
    }
    /* the status line */
    ui_rect st = { c.x + 4, c.y + c.h - status_h() - 2, c.w - 8, status_h() };
    ui_bevel(cr, st, false);
    char line[700], where[64] = "", col[20] = "";
    if (E.hx >= 0) {
        snprintf(where, sizeof where, "x %d, y %d   ", E.hx, E.hy);
        uint32_t p = ie_get(&E.doc, E.cur, E.hx, E.hy);
        if (p >> 24) ie_color_text(p, col, sizeof col);
        else snprintf(col, sizeof col, "clear");
    }
    snprintf(line, sizeof line, "%s%s%s%s", where, col, col[0] ? "   " : "", E.msg);
    text(cr, UI_FONT_REGULAR, st.x + 6, st.y + (st.h - line_h()) / 2, line, k->text);
}

/* ----------------------------------------------------------- files and dialogs */

static void quit_now(void) { ui_app_quit(E.app); }

static bool load(const char *path)
{
    char err[512];
    if (!ie_load(&E.doc, path, err, sizeof err)) { say("Not opened: %s", err); return false; }
    clear_history();
    snprintf(E.path, sizeof E.path, "%s", path);
    E.dirty = false;
    E.sel = false;
    E.cur = ie_index(32) >= 0 && E.doc.have[ie_index(32)] ? ie_index(32) : 0;
    for (int i = 0; !E.doc.have[E.cur] && i < IE_NSIZES; i++) if (E.doc.have[i]) E.cur = i;
    set_title();
    int n = 0;
    for (int i = 0; i < IE_NSIZES; i++) n += E.doc.have[i];
    say("Opened: %d sizes", n);
    return true;
}

/* osd set TARGET 'KEY=PATH' (the program next to this one, else on the PATH) */
static bool osd_set(const char *target, const char *key, const char *value)
{
    char exe[PATH_MAX], osd[PATH_MAX + 8] = "osd";
    ssize_t l = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (l > 0) {
        exe[l] = 0;
        char *sl = strrchr(exe, '/');
        if (sl) { *sl = 0; snprintf(osd, sizeof osd, "%s/osd", exe); }
        if (access(osd, X_OK) != 0) snprintf(osd, sizeof osd, "osd");
    }
    char kv[PATH_MAX + 80];
    snprintf(kv, sizeof kv, "%s=%s", key, value);
    char *argv[] = { osd, (char *)"set", (char *)target, kv, NULL };
    pid_t pid;
    if (posix_spawnp(&pid, osd, NULL, NULL, argv, environ) != 0) return false;
    int st = 0;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

static void icons_dir(char *out, size_t n)
{
    const char *x = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (x && *x) snprintf(out, n, "%s/objectspace/icons", x);
    else snprintf(out, n, "%s/.local/share/objectspace/icons", home ? home : "/tmp");
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s", out);
    for (char *p = tmp + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
    mkdir(tmp, 0755);
}

static bool save_to(const char *path)
{
    char err[512];
    if (!ie_save(&E.doc, path, err, sizeof err)) { say("Not saved: %s", err); return false; }
    E.dirty = false;
    return true;
}

/* Save: to the object's icon (a new package of the user's, set on it), or the package */
static void save_as(void);
static bool save(void)
{
    if (E.object[0]) {
        char dir[PATH_MAX], p[PATH_MAX + 64];
        icons_dir(dir, sizeof dir);
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        snprintf(p, sizeof p, "%s/edited-%lld%03ld.osdicon", dir, (long long)ts.tv_sec, ts.tv_nsec / 1000000);
        if (!save_to(p)) return false;
        if (!osd_set(E.object, E.key, p)) { say("Saved as %s, but not set as the icon (osd set refused)", p); E.dirty = true; return false; }
        snprintf(E.path, sizeof E.path, "%s", p);
        say("Saved: %s's icon", E.otitle[0] ? E.otitle : "the object");
        return true;
    }
    if (!E.path[0] || strcasecmp(E.path + (strlen(E.path) > 8 ? strlen(E.path) - 8 : 0), ".osdicon")) { save_as(); return false; }
    if (!save_to(E.path)) return false;
    say("Saved: %s", E.path);
    return true;
}

enum { D_OPEN = 1, D_SAVE_AS, D_IMPORT, D_EXPORT, D_MAKE, D_ASK_SAVE, D_INFO };
static int pending;   /* what to do after "Save the changes?": 1 new, 2 open, 3 close */

static void after_saved_or_not(void);

static void dialog_done(void *ctx, int choice)
{
    (void)ctx;
    ui_dialog *d = E.dlg;
    int kind = E.dlg_kind;
    E.dlg = NULL;
    char t[PATH_MAX] = "";
    if (d && (kind == D_OPEN || kind == D_SAVE_AS || kind == D_IMPORT || kind == D_EXPORT)) {
        const char *s = ui_dialog_text(d);
        if (s) snprintf(t, sizeof t, "%s", s);
        if (t[0] == '~' && getenv("HOME")) { char u[PATH_MAX]; snprintf(u, sizeof u, "%s%s", getenv("HOME"), t + 1); snprintf(t, sizeof t, "%s", u); }
    }
    char err[512];
    switch (kind) {
    case D_OPEN:
        if (choice == 0 && t[0]) load(t);
        break;
    case D_SAVE_AS:
        if (choice == 0 && t[0]) {
            if (strlen(t) < 8 || strcasecmp(t + strlen(t) - 8, ".osdicon")) strncat(t, ".osdicon", sizeof t - strlen(t) - 1);
            if (save_to(t)) { snprintf(E.path, sizeof E.path, "%s", t); E.object[0] = 0; set_title(); say("Saved: %s", t); after_saved_or_not(); }
        } else pending = 0;
        break;
    case D_IMPORT:
        if (choice == 0 && t[0]) {
            push_undo();   /* (a failed import changes nothing: its undo copy dropped) */
            if (!ie_import(&E.doc, t, err, sizeof err)) { ie_free(&E.undo[--E.nundo]); say("Not imported: %s", err); }
            else say("Imported %s at every size", t);
        }
        break;
    case D_EXPORT:
        if (choice == 0 && t[0]) {
            if (ie_export_png(&E.doc, E.cur, t, err, sizeof err)) say("Exported %d x %d: %s", px_now(), px_now(), t);
            else say("Not exported: %s", err);
        }
        break;
    case D_MAKE: {   /* the buttons: the sizes there (largest first), Cancel */
        int k = 0;
        for (int i = 0; i < IE_NSIZES; i++) {
            if (!E.doc.have[i] || i == E.cur) continue;
            if (k++ == choice) {
                push_undo();
                ie_make_from(&E.doc, E.cur, i);
                say("%d x %d made from %d x %d: touch it up", px_now(), px_now(), ie_sizes[i], ie_sizes[i]);
                break;
            }
        }
        break;
    }
    case D_ASK_SAVE:
        if (choice == 0) { if (save()) after_saved_or_not(); }       /* Save */
        else if (choice == 1) { E.dirty = false; after_saved_or_not(); }   /* Don't save */
        else pending = 0;
        break;
    default:
        break;
    }
    damage();
}

static void ask_path(int kind, const char *title, const char *message, const char *start, const char *ok)
{
    if (E.dlg) return;
    const char *const buttons[] = { ok, "Cancel" };
    E.dlg_kind = kind;
    E.dlg = ui_dialog_open_entry(E.app, title, message, false, buttons, 2, 0, dialog_done, NULL);
    if (E.dlg) ui_dialog_set_text(E.dlg, start);
}

static void home_file(const char *name, char *out, size_t n)
{
    const char *h = getenv("HOME");
    snprintf(out, n, "%s/%s", h && *h ? h : "/tmp", name);
}

static void do_new(void)
{
    ie_free(&E.doc);
    ie_init(&E.doc);
    clear_history();
    E.path[0] = 0;
    E.object[0] = 0;
    E.dirty = false;
    E.sel = false;
    E.cur = ie_index(32);
    set_title();
    say("A new icon: draw on any size; the standard ones missing are made from the largest when saved");
}

static void after_saved_or_not(void)
{
    int p = pending;
    pending = 0;
    if (p == 1) do_new();
    else if (p == 2) {
        char s[PATH_MAX];
        home_file("", s, sizeof s);
        ask_path(D_OPEN, "Open - Icon Editor", "Open an icon package (.osdicon) or a PNG:", s, "Open");
    } else if (p == 3) quit_now();
}

/* New, Open, Close: the changes saved first, if the user wants */
static void unless_changed(int what)
{
    pending = what;
    if (!E.dirty) { after_saved_or_not(); return; }
    if (E.dlg) return;
    const char *const buttons[] = { "~Save", "~Don't save", "Cancel" };
    char m[PATH_MAX + 80];
    const char *b = strrchr(E.path, '/');
    snprintf(m, sizeof m, "Save the changes to %s?", E.object[0] ? "the object's icon" : E.path[0] ? (b ? b + 1 : E.path) : "the new icon");
    E.dlg_kind = D_ASK_SAVE;
    E.dlg = ui_dialog_open(E.app, "Icon Editor", m, buttons, 3, 0, dialog_done, NULL);
}

static void save_as(void)
{
    char s[PATH_MAX];
    if (E.path[0] && !E.object[0]) snprintf(s, sizeof s, "%s", E.path);
    else home_file("Icon.osdicon", s, sizeof s);
    char *dot = strrchr(s, '.');
    if (dot && strcasecmp(dot, ".osdicon") && !strchr(dot, '/')) snprintf(dot, sizeof s - (dot - s), ".osdicon");
    ask_path(D_SAVE_AS, "Save as package - Icon Editor", "Save the icon as a package (.osdicon), every size in it:", s, "Save");
}

static void make_from(void)
{
    if (E.dlg) return;
    const char *buttons[IE_NSIZES + 1];
    char labels[IE_NSIZES][16];
    size_t n = 0;
    for (int i = 0; i < IE_NSIZES; i++) {
        if (!E.doc.have[i] || i == E.cur) continue;
        snprintf(labels[n], sizeof labels[n], "%d", ie_sizes[i]);
        buttons[n] = labels[n];
        n++;
    }
    if (!n) { say("No other size to make it from: draw one, or Import"); return; }
    buttons[n++] = "Cancel";
    char m[160];
    snprintf(m, sizeof m, "Make %d x %d from another size?\nScaled to %d x %d, to be touched up after (small sizes: bigger details).", px_now(), px_now(), px_now(), px_now());
    E.dlg_kind = D_MAKE;
    E.dlg = ui_dialog_open(E.app, "Make from another - Icon Editor", m, buttons, n, 0, dialog_done, NULL);
}

static void remove_size(void)
{
    if (!E.doc.have[E.cur]) { say("%d x %d is not there", px_now(), px_now()); return; }
    push_undo();
    ie_clear(&E.doc, E.cur);
    E.sel = false;
    say("%d x %d removed%s", px_now(), px_now(), px_now() >= 32 && (px_now() == 256 || px_now() == 128 || px_now() == 96 || px_now() == 64 || px_now() == 32)
                                             ? " (a standard size: made from the largest when saved)" : "");
}

/* ----------------------------------------------------------- the selection */

static void sel_norm(int *x0, int *y0, int *x1, int *y1)
{
    *x0 = E.sx0 < E.sx1 ? E.sx0 : E.sx1; *x1 = E.sx0 < E.sx1 ? E.sx1 : E.sx0;
    *y0 = E.sy0 < E.sy1 ? E.sy0 : E.sy1; *y1 = E.sy0 < E.sy1 ? E.sy1 : E.sy0;
}

static void copy_sel(bool cut)
{
    int x0 = 0, y0 = 0, x1 = px_now() - 1, y1 = px_now() - 1;
    if (E.sel) sel_norm(&x0, &y0, &x1, &y1);
    free(E.clip);
    E.cw = x1 - x0 + 1;
    E.ch = y1 - y0 + 1;
    E.clip = malloc(sizeof(uint32_t) * E.cw * E.ch);
    for (int y = 0; y < E.ch; y++) for (int x = 0; x < E.cw; x++) E.clip[y * E.cw + x] = ie_get(&E.doc, E.cur, x0 + x, y0 + y);
    if (cut) {
        push_undo();
        for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) ie_set(&E.doc, E.cur, x, y, 0);
    }
    say("%s %d x %d", cut ? "Cut" : "Copied", E.cw, E.ch);
}

static void paste(void)
{
    if (!E.clip) { say("Nothing copied"); return; }
    int x0 = 0, y0 = 0, x1, y1;
    if (E.sel) sel_norm(&x0, &y0, &x1, &y1);
    push_undo();
    for (int y = 0; y < E.ch; y++) for (int x = 0; x < E.cw; x++) if (E.clip[y * E.cw + x]) ie_set(&E.doc, E.cur, x0 + x, y0 + y, E.clip[y * E.cw + x]);
    E.sel = true;   /* (selected: to be moved where it belongs) */
    E.sx0 = x0; E.sy0 = y0; E.sx1 = x0 + E.cw - 1; E.sy1 = y0 + E.ch - 1;
    E.tool = T_SELECT;
    say("Pasted %d x %d: drag it where it belongs", E.cw, E.ch);
}

static void delete_sel(void)
{
    if (!E.sel) { say("Nothing selected"); return; }
    int x0, y0, x1, y1;
    sel_norm(&x0, &y0, &x1, &y1);
    push_undo();
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) ie_set(&E.doc, E.cur, x, y, 0);
    E.sel = false;
}

/* ----------------------------------------------------------- menus */

static void zoom_by(int dir, double ax, double ay)
{
    int z = zoom_now(), nz = dir > 0 ? z * 2 : z / 2;
    if (nz < 1) nz = 1;
    if (nz > 64) nz = 64;
    if (nz == z) return;
    int hx, hy;   /* (the pixel under the pointer stays under it) */
    pixel_at(ax, ay, &hx, &hy);
    ui_rect r = canvas_room();
    E.zoom = nz;
    E.vx = hx - (int)((ax - r.x) / nz);
    E.vy = hy - (int)((ay - r.y) / nz);
    clamp_view();
    say("At %d%%", nz * 100);
}

static void about(void)
{
    if (E.dlg) return;
    const char *const b[] = { "OK" };
    E.dlg_kind = D_INFO;
    E.dlg = ui_dialog_open(E.app, "Icon Editor",
                           "Icon Editor, Objectspace's own.\n"
                           "Keys: P pencil, L line, R rectangle, O ellipse, F fill, K picker, E eraser, S select; "
                           "the left button draws in the left colour, the right in the right; "
                           "Ctrl+Z undo, Ctrl+Y redo; Ctrl+wheel or + and - zoom, 0 to fit; G the grid; "
                           "Page Up and Page Down the next size.", b, 1, 0, dialog_done, NULL);
    if (E.dlg) ui_dialog_set_kind(E.dlg, UI_DIALOG_INFO);
}

static void menu_chosen(void *arg, int64_t id)
{
    (void)arg;
    char s[PATH_MAX];
    switch (id) {
    case 101: unless_changed(1); break;
    case 102: unless_changed(2); break;
    case 103: save(); break;
    case 104: save_as(); break;
    case 105: home_file("", s, sizeof s);
              ask_path(D_IMPORT, "Import - Icon Editor", "Import a PNG or an SVG (drawn at each size; every size replaced):", s, "Import"); break;
    case 106: { char n[64]; snprintf(n, sizeof n, "icon-%d.png", px_now()); home_file(n, s, sizeof s);
              char m[80]; snprintf(m, sizeof m, "Export the %d x %d size as a PNG:", px_now(), px_now());
              ask_path(D_EXPORT, "Export PNG - Icon Editor", m, s, "Export"); break; }
    case 107: unless_changed(3); break;
    case 201: undo(true); break;
    case 202: undo(false); break;
    case 203: copy_sel(true); break;
    case 204: copy_sel(false); break;
    case 205: paste(); break;
    case 206: E.sel = true; E.sx0 = E.sy0 = 0; E.sx1 = E.sy1 = px_now() - 1; E.mdx = E.mdy = 0; E.tool = T_SELECT; break;
    case 207: delete_sel(); break;
    case 301: make_from(); break;
    case 302: remove_size(); break;
    case 401: { ui_rect r = canvas_rect(); zoom_by(1, r.x + r.w / 2, r.y + r.h / 2); break; }
    case 402: { ui_rect r = canvas_rect(); zoom_by(-1, r.x + r.w / 2, r.y + r.h / 2); break; }
    case 403: E.zoom = 0; E.vx = E.vy = 0; break;
    case 404: E.grid = !E.grid; break;
    case 501: about(); break;
    default:
        if (id >= 310 && id < 310 + IE_NSIZES) choose_size((int)id - 310);
        break;
    }
    damage();
}

static void open_menu(int m, uint32_t serial)
{
    ui_menu_item it[16];
    size_t n = 0;
    char sizes[IE_NSIZES][32];
#define ADD(i, l, on) it[n++] = (ui_menu_item){ .id = (i), .label = (char *)(l), .enabled = (on) }
#define SEP() it[n++] = (ui_menu_item){ .id = 0, .label = (char *)"-" }
    switch (m) {
    case 0:
        ADD(101, "New\tCtrl+N", true); ADD(102, "Open...\tCtrl+O", true); ADD(103, "Save\tCtrl+S", true);
        ADD(104, "Save as package...", true); SEP(); ADD(105, "Import PNG or SVG...", true); ADD(106, "Export PNG...", true);
        SEP(); ADD(107, "Close", true);
        break;
    case 1:
        ADD(201, "Undo\tCtrl+Z", E.nundo > 0); ADD(202, "Redo\tCtrl+Y", E.nredo > 0); SEP();
        ADD(203, "Cut\tCtrl+X", true); ADD(204, "Copy\tCtrl+C", true); ADD(205, "Paste\tCtrl+V", E.clip != NULL); SEP();
        ADD(206, "Select all\tCtrl+A", true); ADD(207, "Delete\tDelete", E.sel);
        break;
    case 2:
        for (int i = 0; i < IE_NSIZES; i++) {
            snprintf(sizes[i], sizeof sizes[i], "%d x %d%s", ie_sizes[i], ie_sizes[i], E.doc.have[i] ? "" : " (none)");
            ADD(310 + i, sizes[i], true);
            it[n - 1].checked = i == E.cur;
        }
        SEP(); ADD(301, "Make from another...", true); ADD(302, "Remove", E.doc.have[E.cur]);
        break;
    case 3:
        ADD(401, "Zoom in\t+", true); ADD(402, "Zoom out\t-", true); ADD(403, "Zoom to fit\t0", true); SEP();
        ADD(404, "Grid\tG", true);
        it[n - 1].checked = E.grid;
        break;
    default:
        ADD(501, "About and keys", true);
        break;
    }
#undef ADD
#undef SEP
    ui_rect t = menu_title_rect(m);
    ui_menu_popup(E.win, it, n, t.x, t.y + t.h, serial, menu_chosen, NULL);
}

/* ----------------------------------------------------------- input */

static void stroke_to(int x, int y)
{
    uint32_t c = E.col[E.btn];
    switch (E.tool) {
    case T_PENCIL: ie_line(&E.doc, E.cur, E.lx, E.ly, x, y, c); break;
    case T_ERASER: ie_line(&E.doc, E.cur, E.lx, E.ly, x, y, 0); break;
    case T_LINE: ie_copy(&E.doc, &E.snap); ie_line(&E.doc, E.cur, E.x0, E.y0, x, y, c); break;
    case T_RECT: ie_copy(&E.doc, &E.snap); ie_rect(&E.doc, E.cur, E.x0, E.y0, x, y, c); break;
    case T_ELLIPSE: ie_copy(&E.doc, &E.snap); ie_ellipse(&E.doc, E.cur, E.x0, E.y0, x, y, c); break;
    case T_SELECT:
        if (E.moving) {
            int x0, y0, x1, y1;
            sel_norm(&x0, &y0, &x1, &y1);
            ie_copy(&E.doc, &E.snap);
            E.mdx = x - E.x0;
            E.mdy = y - E.y0;
            ie_move(&E.doc, E.cur, x0, y0, x1, y1, E.mdx, E.mdy);
        } else {
            int px = px_now();
            E.sx1 = x < 0 ? 0 : x >= px ? px - 1 : x;
            E.sy1 = y < 0 ? 0 : y >= px ? px - 1 : y;
        }
        break;
    }
    E.lx = x;
    E.ly = y;
}

static void press_canvas(int x, int y, int btn)
{
    E.btn = btn == UI_BTN2 ? 1 : 0;
    E.x0 = E.lx = x;
    E.y0 = E.ly = y;
    int px = px_now();
    if (E.tool == T_PICKER) {
        E.col[E.btn] = ie_get(&E.doc, E.cur, x, y);
        char t[20];
        ie_color_text(E.col[E.btn], t, sizeof t);
        say("The %s colour: %s", E.btn ? "right" : "left", (E.col[E.btn] >> 24) ? t : "clear");
        return;
    }
    if (E.tool == T_SELECT) {
        int x0, y0, x1, y1;
        sel_norm(&x0, &y0, &x1, &y1);
        if (E.sel && x >= x0 && x <= x1 && y >= y0 && y <= y1) {   /* in it: moved */
            push_undo();
            ie_copy(&E.snap, &E.doc);
            E.moving = true;
            E.mdx = E.mdy = 0;
        } else {
            if (x < 0 || y < 0 || x >= px || y >= px) { E.sel = false; return; }
            E.sel = true;
            E.moving = false;
            E.sx0 = E.sx1 = x;
            E.sy0 = E.sy1 = y;
            E.mdx = E.mdy = 0;
        }
        E.down = true;
        return;
    }
    if (x < 0 || y < 0 || x >= px || y >= px) return;
    push_undo();
    E.down = true;
    if (E.tool == T_FILL) { ie_fill(&E.doc, E.cur, x, y, E.col[E.btn]); E.down = false; return; }
    if (E.tool == T_LINE || E.tool == T_RECT || E.tool == T_ELLIPSE) ie_copy(&E.snap, &E.doc);
    stroke_to(x, y);
}

static void release_canvas(void)
{
    if (!E.down) return;
    E.down = false;
    if (E.tool == T_SELECT && E.moving) {
        E.moving = false;
        E.sx0 += E.mdx; E.sx1 += E.mdx; E.sy0 += E.mdy; E.sy1 += E.mdy;
        int px = px_now();
        if (E.sx0 < 0) E.sx0 = 0;
        if (E.sy0 < 0) E.sy0 = 0;
        if (E.sx1 >= px) E.sx1 = px - 1;
        if (E.sy1 >= px) E.sy1 = px - 1;
        E.mdx = E.mdy = 0;
    }
}

static void e_pointer(ui_surface *s, const ui_pointer_event *e)
{
    ui_hit h = ui_frame_hit(s, e->x, e->y);
    if ((e->kind != UI_PRESS || h != UI_HIT_CLIENT) && !E.down) ui_frame_pointer(s, e);
    if (h != UI_HIT_CLIENT && !E.down) return;
    ui_rect cv = canvas_rect();
    int x, y;
    pixel_at(e->x, e->y, &x, &y);
    bool on = ui_rect_has(cv, e->x, e->y);
    int ohx = E.hx, ohy = E.hy;
    E.hx = on ? x : -1;
    E.hy = on ? y : -1;
    if (e->kind == UI_WHEEL) {
        if (e->mods & UI_MOD_CTRL) zoom_by(e->wheel < 0 ? 1 : -1, e->x, e->y);
        else if (e->mods & UI_MOD_SHIFT) { E.vx += e->wheel > 0 ? 4 : -4; clamp_view(); }
        else { E.vy += e->wheel > 0 ? 4 : -4; clamp_view(); }
        damage();
        return;
    }
    if (e->kind == UI_MOTION) {
        if (E.down) { stroke_to(x, y); damage(); }
        else if (ohx != E.hx || ohy != E.hy) damage();
        return;
    }
    if (e->kind == UI_LEAVE) { E.hx = E.hy = -1; damage(); return; }
    if (e->kind == UI_RELEASE) { release_canvas(); damage(); return; }
    if (e->kind != UI_PRESS) return;
    for (int m = 0; m < NMENUS; m++)
        if (ui_rect_has(menu_title_rect(m), e->x, e->y)) { open_menu(m, e->serial); return; }
    for (int i = 0; i < NTOOLS; i++)
        if (ui_rect_has(tool_rect(i), e->x, e->y)) { E.tool = i; if (i != T_SELECT) E.sel = false; damage(); return; }
    for (int i = 0; i <= NPAL; i++)
        if (ui_rect_has(swatch_rect(i), e->x, e->y)) { E.col[e->button == UI_BTN2 ? 1 : 0] = i == NPAL ? 0 : palette[i]; damage(); return; }
    if (ui_rect_has(chosen_rect(0), e->x, e->y) || ui_rect_has(chosen_rect(1), e->x, e->y)) {   /* (swapped) */
        uint32_t t = E.col[0]; E.col[0] = E.col[1]; E.col[1] = t; damage(); return;
    }
    for (int i = 0; i < IE_NSIZES; i++)
        if (ui_rect_has(size_rect(i), e->x, e->y)) { choose_size(i); damage(); return; }
    if (ui_rect_has(size_button(0), e->x, e->y)) { make_from(); return; }
    if (ui_rect_has(size_button(1), e->x, e->y)) { remove_size(); damage(); return; }
    if (on || E.tool == T_SELECT) {
        if (e->button == UI_BTN1 || e->button == UI_BTN2) press_canvas(x, y, e->button);
        damage();
    }
}

static void e_key(ui_surface *s, const ui_key_event *e)
{
    (void)s;
    bool ctrl = e->mods & UI_MOD_CTRL, shift = e->mods & UI_MOD_SHIFT;
    uint32_t k = e->sym >= XKB_KEY_A && e->sym <= XKB_KEY_Z ? e->sym + 32 : e->sym;
    if (e->mods & UI_MOD_ALT) {   /* a menu by its letter */
        for (int m = 0; m < NMENUS; m++) if (k == (uint32_t)(menu_titles[m][0] | 32)) { open_menu(m, ui_app_input_serial(E.app)); return; }
        return;
    }
    if (k == XKB_KEY_F10) { open_menu(0, ui_app_input_serial(E.app)); return; }
    if (ctrl) {
        switch (k) {
        case XKB_KEY_z: undo(!shift); break;
        case XKB_KEY_y: undo(false); break;
        case XKB_KEY_s: save(); break;
        case XKB_KEY_o: unless_changed(2); break;
        case XKB_KEY_n: unless_changed(1); break;
        case XKB_KEY_c: copy_sel(false); break;
        case XKB_KEY_x: copy_sel(true); break;
        case XKB_KEY_v: paste(); break;
        case XKB_KEY_a: menu_chosen(NULL, 206); break;
        default: return;
        }
        damage();
        return;
    }
    switch (k) {
    case XKB_KEY_Escape: E.sel = false; break;
    case XKB_KEY_Delete: delete_sel(); break;
    case XKB_KEY_plus: case XKB_KEY_equal: case XKB_KEY_KP_Add: menu_chosen(NULL, 401); return;
    case XKB_KEY_minus: case XKB_KEY_KP_Subtract: menu_chosen(NULL, 402); return;
    case XKB_KEY_0: menu_chosen(NULL, 403); return;
    case XKB_KEY_g: E.grid = !E.grid; break;
    case XKB_KEY_Page_Up: choose_size(E.cur > 0 ? E.cur - 1 : E.cur); break;
    case XKB_KEY_Page_Down: choose_size(E.cur < IE_NSIZES - 1 ? E.cur + 1 : E.cur); break;
    default:
        for (int i = 0; i < NTOOLS; i++) if (k == tool_keys[i]) { E.tool = i; if (i != T_SELECT) E.sel = false; }
        break;
    }
    damage();
}

static void e_resized(ui_surface *s, double w, double h)
{
    (void)w; (void)h;
    clamp_view();
    ui_surface_damage_all(s);
}

static void e_close(ui_surface *s)
{
    (void)s;
    unless_changed(3);
}

/* an image or a package dropped: opened (a package) or imported */
static uint32_t e_drag_motion(ui_surface *s, double x, double y, const char *const *mimes, size_t n, uint32_t src_actions,
                              unsigned mods, const char **mime)
{
    (void)s; (void)x; (void)y; (void)src_actions; (void)mods;
    for (size_t i = 0; i < n; i++)
        if (!strcmp(mimes[i], "text/uri-list")) { *mime = mimes[i]; return UI_DND_COPY; }
    return 0;
}

static uint32_t e_drop(ui_surface *s, double x, double y, const char *mime, const char *data, size_t len, uint32_t action,
                       uint32_t start_action, unsigned mods)
{
    (void)s; (void)x; (void)y; (void)mime; (void)action; (void)start_action; (void)mods;
    char p[PATH_MAX] = "";
    size_t o = 0;
    const char *q = data, *end = data + len;
    if (len > 7 && !strncmp(q, "file://", 7)) q += 7;
    while (q < end && *q != '\r' && *q != '\n' && o + 1 < sizeof p) {   /* (the first, %-decoded) */
        if (*q == '%' && q + 2 < end) { char h[3] = { q[1], q[2], 0 }; p[o++] = (char)strtol(h, NULL, 16); q += 3; }
        else p[o++] = *q++;
    }
    p[o] = 0;
    if (!p[0]) return 0;
    char err[512];
    size_t l = strlen(p);
    if (l > 8 && !strcasecmp(p + l - 8, ".osdicon")) { if (!E.dirty) load(p); else say("Save or undo the changes first, then drop it again"); }
    else {
        push_undo();
        if (!ie_import(&E.doc, p, err, sizeof err)) { ie_free(&E.undo[--E.nundo]); say("Not imported: %s", err); }
        else say("Imported %s at every size", p);
    }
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
    ui_app_restyle(E.app);
    ui_frame_damage(E.win);
    damage();
}

static void usage(void)
{
    fprintf(stderr, "usage: osd-iconedit [FILE]\n"
                    "       osd-iconedit --object TARGET [--key KEY] [--title TITLE] [--import IMAGE] [FILE]\n");
}

int main(int argc, char **argv)
{
    const char *file = NULL, *import = NULL;
    snprintf(E.key, sizeof E.key, "icon");
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) { printf("osd-iconedit %s\n", OSD_VERSION); return 0; }
        if (!strcmp(argv[i], "--object") && i + 1 < argc) snprintf(E.object, sizeof E.object, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--key") && i + 1 < argc) snprintf(E.key, sizeof E.key, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--title") && i + 1 < argc) snprintf(E.otitle, sizeof E.otitle, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--import") && i + 1 < argc) import = argv[++i];
        else if (argv[i][0] == '-' && argv[i][1]) { usage(); return 2; }
        else file = argv[i];
    }
    E.app = ui_app_new();
    if (!E.app) return 1;
    term_setup_read(&E.prefs);   /* the scheme in use, the System's frame options */
    ie_init(&E.doc);
    E.cur = ie_index(32);
    E.col[0] = 0xFF000000;
    E.col[1] = 0;   /* (the right button: clear) */
    E.grid = true;
    E.hx = E.hy = -1;
    double w = 1120, h = 800;
    E.win = ui_window_new(E.app, &e_ops, NULL, "io.github.sungsookhim.Objectspace.IconEditor", w, h);
    char obj[PATH_MAX];
    snprintf(obj, sizeof obj, "%s", E.object);
    if (file) load(file);
    snprintf(E.object, sizeof E.object, "%s", obj);   /* (opened for an object: saved to it) */
    if (import) {
        char err[512];
        if (ie_import(&E.doc, import, err, sizeof err)) say("The object's icon, at every size: edit any of them");
        else say("Its icon could not be read (%s): draw a new one", err);
    }
    if (!file && !import) say("A new icon: draw on any size; the standard ones missing are made from the largest when saved");
    set_title();
    term_setup_watch(E.app, &E.prefs, prefs_changed);
    ui_app_run(E.app);
    return 0;
}
