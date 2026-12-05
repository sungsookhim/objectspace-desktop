/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Edit Colour dialog (ui.h ui_color_edit): a hue and saturation square,
 * the brightness, the new colour over the old, #rrggbb typed. Was the
 * Colour Palette's own (0.4); the toolkit's since 0.11, for the Scheme
 * Editor too. */
#define _GNU_SOURCE
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "ui.h"

#define M 8
#define ROW (24 + ui_dialog_grow())

static bool hex_ok(const char *t)
{
    double rgb[3];
    return t && t[0] == '#' && strlen(t) == 7 && ui_parse_color(t, rgb);
}

static void set_rgb(cairo_t *cr, const char *hex)
{
    double rgb[3] = { 0, 0, 0 };
    ui_parse_color(hex, rgb);
    cairo_set_source_rgb(cr, rgb[0], rgb[1], rgb[2]);
}

static void ring(cairo_t *cr, ui_rect r)
{
    ui_set_color(cr, ui_scheme_now.cursor);
    double dash = 1;
    cairo_save(cr);
    cairo_set_dash(cr, &dash, 1, 0);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, r.x + 2.5, r.y + 2.5, r.w - 5, r.h - 5);
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void button(cairo_t *cr, ui_rect r, const char *label, bool down, bool focus)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_fill(cr, r, k->face);
    ui_bevel(cr, r, !down);
    ui_set_color(cr, k->text);
    double tw = ui_text_width(UI_FONT_DIALOG, label);
    ui_text_draw(cr, UI_FONT_DIALOG, r.x + (r.w - tw) / 2 + down, r.y + (r.h + ui_font_ascent(UI_FONT_DIALOG)) / 2 - 1 + down, label, r.w - 6);
    if (focus) ring(cr, r);
}

/* ---------------------------------------------------------- hue, saturation, value */

static void hsv_rgb(double h, double s, double v, double rgb[3])
{
    h = fmod(h, 360);
    if (h < 0) h += 360;
    double c = v * s, x = c * (1 - fabs(fmod(h / 60, 2) - 1)), m = v - c;
    double r = 0, g = 0, b = 0;
    if (h < 60) { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else { r = c; b = x; }
    rgb[0] = r + m; rgb[1] = g + m; rgb[2] = b + m;
}

static void rgb_hsv(const double rgb[3], double *h, double *s, double *v)
{
    double mx = fmax(rgb[0], fmax(rgb[1], rgb[2])), mn = fmin(rgb[0], fmin(rgb[1], rgb[2])), d = mx - mn;
    *v = mx;
    *s = mx > 0 ? d / mx : 0;
    if (d <= 0) return;   /* (a grey: the hue stays as it was) */
    double hh;
    if (mx == rgb[0]) hh = fmod((rgb[1] - rgb[2]) / d, 6);
    else if (mx == rgb[1]) hh = (rgb[2] - rgb[0]) / d + 2;
    else hh = (rgb[0] - rgb[1]) / d + 4;
    *h = hh * 60;
    if (*h < 0) *h += 360;
}

/* ------------------------------------------------------- the Edit Colour dialog */

#define EC_W 430
#define SQ_W 240
#define SQ_H 180
#define BR_W 20
static struct ec {
    ui_app *app;
    ui_surface *s;
    char title[128];
    ui_color_edit_fn done;
    void *ctx;
    char old[8];
    double h, sat, v;
    ui_entry *hex;
    int focus;                 /* 0 the square, 1 brightness, 2 #rrggbb, 3 OK, 4 Cancel */
    int pressed;               /* a button held: 3 or 4 */
    int dragging;              /* 1 in the square, 2 on the brightness, 0 none */
    bool closing;
    cairo_surface_t *sq;       /* the square at full brightness (made once) */
    char shown[8];
} ec;

struct ec_rects { ui_rect sq, br, preview, hex_l, hex, ok, cancel; };
static struct ec_rects ec_rects(void)
{
    ui_rect c = ui_frame_client(ec.s);
    struct ec_rects r;
    r.sq = (ui_rect){ c.x + M, c.y + M, SQ_W, SQ_H };
    r.br = (ui_rect){ r.sq.x + SQ_W + 10, c.y + M, BR_W, SQ_H };
    double rx = r.br.x + BR_W + 14, rw = c.x + c.w - M - rx;
    r.preview = (ui_rect){ rx, c.y + M, rw, 80 };
    r.hex_l = (ui_rect){ rx, c.y + M + 92, rw, ROW };
    r.hex = (ui_rect){ rx, c.y + M + 92 + ROW, rw, ROW };
    r.ok = (ui_rect){ c.x + c.w - M - 2 * 90 - 8, c.y + c.h - M - ROW, 90, ROW };
    r.cancel = (ui_rect){ c.x + c.w - M - 90, c.y + c.h - M - ROW, 90, ROW };
    return r;
}

static void ec_hex_now(char out[8])
{
    double rgb[3];
    hsv_rgb(ec.h, ec.sat, ec.v, rgb);
    snprintf(out, 8, "#%02x%02x%02x", (int)lround(rgb[0] * 255), (int)lround(rgb[1] * 255), (int)lround(rgb[2] * 255));
}

/* The #rrggbb field follows the square and the brightness. */
static void ec_sync_hex(void)
{
    ec_hex_now(ec.shown);
    if (ec.focus != 2 || strcmp(ui_entry_text(ec.hex), ec.shown)) ui_entry_set_text(ec.hex, ec.shown);
}

static void ec_from_hex(const char *t)
{
    double rgb[3];
    char h[8];
    snprintf(h, sizeof h, "%s%s", t[0] == '#' ? "" : "#", t);
    if (!hex_ok(h)) return;
    ui_parse_color(h, rgb);
    rgb_hsv(rgb, &ec.h, &ec.sat, &ec.v);
    snprintf(ec.shown, sizeof ec.shown, "%s", h);
}

static void make_square(void)
{
    if (ec.sq) return;
    ec.sq = cairo_image_surface_create(CAIRO_FORMAT_RGB24, SQ_W, SQ_H);
    unsigned char *d = cairo_image_surface_get_data(ec.sq);
    int st = cairo_image_surface_get_stride(ec.sq);
    cairo_surface_flush(ec.sq);
    for (int y = 0; y < SQ_H; y++)
        for (int x = 0; x < SQ_W; x++) {
            double rgb[3];
            hsv_rgb(360.0 * x / SQ_W, 1 - (double)y / (SQ_H - 1), 1, rgb);
            uint32_t px = (uint32_t)lround(rgb[0] * 255) << 16 | (uint32_t)lround(rgb[1] * 255) << 8 | (uint32_t)lround(rgb[2] * 255);
            memcpy(d + y * st + x * 4, &px, 4);
        }
    cairo_surface_mark_dirty(ec.sq);
}

static void ec_draw(ui_surface *s, cairo_t *cr, ui_rect clip)
{
    (void)s;
    const ui_scheme *k = &ui_scheme_now;
    ui_frame_draw(ec.s, cr, clip, ec.title);
    ui_rect c = ui_frame_client(ec.s);
    ui_fill(cr, c, k->face);
    struct ec_rects r = ec_rects();
    /* the hue (across) and saturation (down) square; its mark */
    make_square();
    cairo_save(cr);
    cairo_set_source_surface(cr, ec.sq, r.sq.x, r.sq.y);
    cairo_paint(cr);
    cairo_restore(cr);
    ui_bevel(cr, (ui_rect){ r.sq.x - 2, r.sq.y - 2, r.sq.w + 4, r.sq.h + 4 }, false);
    double mx = r.sq.x + ec.h / 360 * SQ_W, my = r.sq.y + (1 - ec.sat) * (SQ_H - 1);
    cairo_save(cr);
    cairo_rectangle(cr, r.sq.x, r.sq.y, r.sq.w, r.sq.h);
    cairo_clip(cr);
    cairo_set_line_width(cr, 3);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_arc(cr, mx, my, 6, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_set_line_width(cr, 1);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_arc(cr, mx, my, 6, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_restore(cr);
    if (ec.focus == 0) ring(cr, (ui_rect){ r.sq.x - 5, r.sq.y - 5, r.sq.w + 10, r.sq.h + 10 });
    /* the brightness: this hue and saturation, light at the top */
    double top[3];
    hsv_rgb(ec.h, ec.sat, 1, top);
    cairo_pattern_t *g = cairo_pattern_create_linear(0, r.br.y, 0, r.br.y + r.br.h);
    cairo_pattern_add_color_stop_rgb(g, 0, top[0], top[1], top[2]);
    cairo_pattern_add_color_stop_rgb(g, 1, 0, 0, 0);
    cairo_set_source(cr, g);
    cairo_rectangle(cr, r.br.x, r.br.y, r.br.w, r.br.h);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    ui_bevel(cr, (ui_rect){ r.br.x - 2, r.br.y - 2, r.br.w + 4, r.br.h + 4 }, false);
    double by = r.br.y + (1 - ec.v) * r.br.h;
    ui_set_color(cr, k->text);
    cairo_move_to(cr, r.br.x + r.br.w + 2, by);
    cairo_line_to(cr, r.br.x + r.br.w + 9, by - 5);
    cairo_line_to(cr, r.br.x + r.br.w + 9, by + 5);
    cairo_close_path(cr);
    cairo_fill(cr);
    if (ec.focus == 1) ring(cr, (ui_rect){ r.br.x - 5, r.br.y - 5, r.br.w + 10, r.br.h + 10 });
    /* the new colour over the old one */
    char now[8];
    ec_hex_now(now);
    ui_rect top_h = { r.preview.x, r.preview.y, r.preview.w, r.preview.h / 2 }, bot = { r.preview.x, r.preview.y + r.preview.h / 2, r.preview.w, r.preview.h / 2 };
    set_rgb(cr, now);
    cairo_rectangle(cr, top_h.x, top_h.y, top_h.w, top_h.h);
    cairo_fill(cr);
    set_rgb(cr, ec.old);
    cairo_rectangle(cr, bot.x, bot.y, bot.w, bot.h);
    cairo_fill(cr);
    ui_bevel(cr, r.preview, false);
    ui_set_color(cr, k->text);
    ui_text_draw(cr, UI_FONT_DIALOG, r.hex_l.x, r.hex_l.y + (ROW + ui_font_ascent(UI_FONT_DIALOG)) / 2 - 1, "Colour (#rrggbb)", r.hex_l.w);
    ui_entry_draw(ec.hex, cr, r.hex, ec.focus == 2);
    button(cr, r.ok, "OK", ec.pressed == 3, ec.focus == 3);
    button(cr, r.cancel, "Cancel", ec.pressed == 4, ec.focus == 4);
}

static void ec_set_focus(int f)
{
    ec.focus = f;
    ui_text_input_focus(ec.s, f == 2 ? ec.hex : NULL, ec_rects().hex);
    if (f == 2) ui_entry_select_all(ec.hex);
    ui_surface_damage_all(ec.s);
}

static void ec_close(void);

static void ec_ok(void)
{
    if (!ec.s || ec.closing) return;
    if (ec.focus == 2) ec_from_hex(ui_entry_text(ec.hex));
    char now[8];
    ec_hex_now(now);
    ui_color_edit_fn fn = ec.done;
    void *ctx = ec.ctx;
    ec.done = NULL;
    ec_close();
    if (fn) fn(ctx, now);
}

static void ec_track(double x, double y)
{
    struct ec_rects r = ec_rects();
    if (ec.dragging == 1) {
        ec.h = fmin(359.9, fmax(0, (x - r.sq.x) / SQ_W * 360));
        ec.sat = fmin(1, fmax(0, 1 - (y - r.sq.y) / (SQ_H - 1)));
        if (ec.v < 0.05) ec.v = 1;   /* (picked from black: its colour seen) */
    } else if (ec.dragging == 2) {
        ec.v = fmin(1, fmax(0, 1 - (y - r.br.y) / r.br.h));
    }
    ec_sync_hex();
    ui_surface_damage_all(ec.s);
}

static void ec_pointer(ui_surface *s, const ui_pointer_event *e)
{
    ui_hit h = ui_frame_hit(s, e->x, e->y);
    bool used = false;
    if (e->kind != UI_PRESS || h != UI_HIT_CLIENT) used = ui_frame_pointer(s, e);
    struct ec_rects r = ec_rects();
    if (e->kind == UI_PRESS && !used && h == UI_HIT_CLIENT) {
        if (e->button != UI_BTN1) return;
        ui_rect sq = { r.sq.x - 4, r.sq.y - 4, r.sq.w + 8, r.sq.h + 8 }, br = { r.br.x - 4, r.br.y - 4, r.br.w + 14, r.br.h + 8 };
        if (ui_rect_has(sq, e->x, e->y)) { ec.dragging = 1; ec_set_focus(0); ec_track(e->x, e->y); return; }
        if (ui_rect_has(br, e->x, e->y)) { ec.dragging = 2; ec_set_focus(1); ec_track(e->x, e->y); return; }
        if (ui_rect_has(r.hex, e->x, e->y)) { ec_set_focus(2); ui_entry_pointer(ec.hex, e, r.hex); return; }
        if (ui_rect_has(r.ok, e->x, e->y)) { ec.pressed = 3; ec_set_focus(3); return; }
        if (ui_rect_has(r.cancel, e->x, e->y)) { ec.pressed = 4; ec_set_focus(4); return; }
        return;
    }
    if (e->kind == UI_MOTION && ec.dragging) { ec_track(e->x, e->y); return; }
    if (e->kind == UI_RELEASE && ec.dragging) { ec.dragging = 0; return; }
    if (e->kind == UI_RELEASE && ec.pressed) {
        int p = ec.pressed;
        ec.pressed = 0;
        ui_surface_damage_all(s);
        if (p == 3 && ui_rect_has(r.ok, e->x, e->y)) ec_ok();
        else if (p == 4 && ui_rect_has(r.cancel, e->x, e->y)) ec_close();
        return;
    }
    if (ec.focus == 2 && (e->kind == UI_MOTION || e->kind == UI_RELEASE) && ui_entry_pointer(ec.hex, e, r.hex) != UI_ENTRY_NONE)
        ui_surface_damage_all(s);
}

static void ec_key(ui_surface *s, const ui_key_event *e)
{
    if (e->sym == XKB_KEY_Escape) { ec_close(); return; }
    if (e->sym == XKB_KEY_Tab || e->sym == XKB_KEY_ISO_Left_Tab) {
        bool back = e->sym == XKB_KEY_ISO_Left_Tab || (e->mods & UI_MOD_SHIFT);
        if (ec.focus == 2) { ec_from_hex(ui_entry_text(ec.hex)); ec_sync_hex(); }
        ec_set_focus((ec.focus + (back ? 4 : 1)) % 5);
        return;
    }
    bool enter = e->sym == XKB_KEY_Return || e->sym == XKB_KEY_KP_Enter;
    if (enter && ec.focus != 4) { ec_ok(); return; }
    switch (ec.focus) {
    case 0: {
        double step = e->mods & UI_MOD_SHIFT ? 10 : 2;
        if (e->sym == XKB_KEY_Left) ec.h = fmax(0, ec.h - step);
        else if (e->sym == XKB_KEY_Right) ec.h = fmin(359.9, ec.h + step);
        else if (e->sym == XKB_KEY_Up) ec.sat = fmin(1, ec.sat + step / 100);
        else if (e->sym == XKB_KEY_Down) ec.sat = fmax(0, ec.sat - step / 100);
        else return;
        break;
    }
    case 1:
        if (e->sym == XKB_KEY_Up) ec.v = fmin(1, ec.v + 0.02);
        else if (e->sym == XKB_KEY_Down) ec.v = fmax(0, ec.v - 0.02);
        else return;
        break;
    case 2: {
        ui_entry_result res = ui_entry_key(ec.hex, e);
        if (res == UI_ENTRY_CHANGED) ec_from_hex(ui_entry_text(ec.hex));   /* (a whole colour: the square follows) */
        if (res != UI_ENTRY_NONE) ui_surface_damage_all(s);
        return;
    }
    case 3: if (e->sym == XKB_KEY_space) ec_ok(); return;
    default: if (enter || e->sym == XKB_KEY_space) ec_close(); return;
    }
    ec_sync_hex();
    ui_surface_damage_all(s);
}

static void ec_free_later(void *arg)
{
    (void)arg;
    ui_entry_free(ec.hex);
    ui_surface_destroy(ec.s);
    ec.s = NULL;
    ec.hex = NULL;
    ec.closing = false;
}

static void ec_close(void)
{
    if (!ec.s || ec.closing) return;
    if (ec.done) { ui_color_edit_fn fn = ec.done; ec.done = NULL; fn(ec.ctx, NULL); }   /* (cancelled) */
    ec.closing = true;
    ui_app_post(ec.app, ec_free_later, NULL);
}

static void ec_close_req(ui_surface *s) { (void)s; ec_close(); }
static void ec_resized(ui_surface *s, double w, double h) { (void)w; (void)h; ui_surface_damage_all(s); }
static void ec_focus_ev(ui_surface *s, bool on) { (void)on; ui_frame_damage(s); }
static const ui_surface_ops ec_ops = { .draw = ec_draw, .pointer = ec_pointer, .key = ec_key, .resized = ec_resized,
                                       .close = ec_close_req, .focus = ec_focus_ev,
                                       .drag_motion = ui_font_drag_motion, .drop = ui_font_drop };   /* a font: the Dialogs font */

void ui_color_edit(ui_app *a, const char *title, const char *hex, ui_color_edit_fn done, void *ctx)
{
    char h[8];
    snprintf(h, sizeof h, "%s", hex_ok(hex) ? hex : "#000000");
    if (ec.s && !ec.closing && ec.done && ec.done != done) ec.done(ec.ctx, NULL);   /* (the one open: given up) */
    ec.app = a;
    ec.done = done;
    ec.ctx = ctx;
    snprintf(ec.title, sizeof ec.title, "%s", title && *title ? title : "Edit Colour");
    snprintf(ec.old, sizeof ec.old, "%s", h);
    ec.h = 0;
    ec_from_hex(h);
    if (ec.s && !ec.closing) {
        ec_sync_hex();
        ui_window_set_title(ec.s, ec.title);
        ui_window_activate(ec.s);
        ui_surface_damage_all(ec.s);
        return;
    }
    ec.hex = ui_entry_new(h);
    ec.pressed = ec.dragging = 0;
    double fr = ui_scheme_now.title_h + 2 * ui_scheme_now.border;
    ec.s = ui_window_new(a, &ec_ops, NULL, "io.github.sungsookhim.Objectspace.EditColour", EC_W, 3 * M + SQ_H + 10 + ROW + fr);
    ui_window_set_title(ec.s, ec.title);
    ec_set_focus(0);
    ec_sync_hex();
}

bool ui_color_edit_is_open(void) { return ec.s && !ec.closing; }

bool ui_color_edit_pick(double x, double y)
{
    if (!ui_color_edit_is_open()) return false;
    struct ec_rects r = ec_rects();
    ec.dragging = 1;
    ec_track(r.sq.x + x * SQ_W, r.sq.y + y * (SQ_H - 1));
    ec.dragging = 0;
    return true;
}

bool ui_color_edit_bright(double v)
{
    if (!ui_color_edit_is_open()) return false;
    struct ec_rects r = ec_rects();
    ec.dragging = 2;
    ec_track(0, r.br.y + (1 - v) * r.br.h);
    ec.dragging = 0;
    return true;
}

const char *ui_color_edit_hex(void) { return ui_color_edit_is_open() ? ui_entry_text(ec.hex) : NULL; }

bool ui_color_edit_type(const char *hex)
{
    if (!ui_color_edit_is_open()) return false;
    ec_set_focus(2);
    ui_entry_set_text(ec.hex, hex);
    ec_from_hex(hex);
    ui_surface_damage_all(ec.s);
    return true;
}

bool ui_color_edit_ok(void)
{
    if (!ui_color_edit_is_open()) return false;
    ec_ok();
    return true;
}

bool ui_color_edit_snapshot(const char *png) { return ui_color_edit_is_open() && ui_surface_snapshot(ec.s, png); }

