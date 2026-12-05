/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Colour Palette (colorpal.h). */
#define _GNU_SOURCE
#include "colorpal.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "events.h"

#define COLS 6
#define CELL_W 52
#define CELL_H 40
#define M 8
#define BTN_W (110 * ui_dialog_wider())
#define ROW (24 + ui_dialog_grow())
#define STATUS_H (20 + ui_dialog_grow())
#define MAX_SAMPLES 30

static ui_app *app;
static colorpal_apply_fn apply;

static char samples[MAX_SAMPLES][8];
static size_t nsamples;

static struct pal {
    ui_surface *s;
    size_t sel;
    bool closing;
    /* a press on a sample: a drag once it moves, a menu if released (button 2) */
    bool armed, popup_armed;
    size_t press_i;
    double px, py;
    uint32_t serial;
    char drag[8];
    bool edit_down;
} pal;

static bool hex_ok(const char *t)
{
    double rgb[3];
    return t && t[0] == '#' && strlen(t) == 7 && ui_parse_color(t, rgb);
}

/* ---------------------------------------------------------- the samples */

void colorpal_set_samples(const char *list)
{
    nsamples = 0;
    char copy[1024];
    snprintf(copy, sizeof copy, "%s", list ? list : "");
    for (char *q = copy, *t; nsamples < MAX_SAMPLES && (t = strsep(&q, ";"));) {
        while (*t == ' ') t++;
        if (!hex_ok(t)) continue;
        snprintf(samples[nsamples], sizeof samples[0], "%s", t);
        for (char *c = samples[nsamples]; *c; c++) if (*c >= 'A' && *c <= 'F') *c = (char)(*c - 'A' + 'a');
        nsamples++;
    }
    if (pal.sel >= nsamples) pal.sel = 0;
    if (pal.s && !pal.closing) ui_surface_damage_all(pal.s);
}

static void save_samples(void)
{
    char list[1024] = "";
    for (size_t i = 0; i < nsamples; i++)
        snprintf(list + strlen(list), sizeof list - strlen(list), "%s%s", i ? ";" : "", samples[i]);
    if (apply) apply("samples", list);
}

static void set_rgb(cairo_t *cr, const char *hex)
{
    double rgb[3] = { 0, 0, 0 };
    ui_parse_color(hex, rgb);
    cairo_set_source_rgb(cr, rgb[0], rgb[1], rgb[2]);
}

/* ------------------------------------------------------------ small parts */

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

/* ------------------------------------------------------- Edit colour (the toolkit's) */

static void edited(void *ctx, const char *hex)
{
    size_t i = (size_t)(uintptr_t)ctx;
    if (!hex || i >= nsamples) return;
    snprintf(samples[i], sizeof samples[0], "%s", hex);
    save_samples();
    if (pal.s && !pal.closing) ui_surface_damage_all(pal.s);
}

bool colorpal_edit(size_t i)
{
    if (i >= nsamples) return false;
    ui_color_edit(app, "Edit Colour", samples[i], edited, (void *)(uintptr_t)i);
    return true;
}

bool colorpal_edit_is_open(void) { return ui_color_edit_is_open(); }
bool colorpal_edit_pick(double x, double y) { return ui_color_edit_pick(x, y); }
bool colorpal_edit_bright(double v) { return ui_color_edit_bright(v); }
const char *colorpal_edit_hex(void) { return ui_color_edit_hex(); }
bool colorpal_edit_type(const char *hex) { return ui_color_edit_type(hex); }
bool colorpal_edit_ok(void) { return ui_color_edit_ok(); }
bool colorpal_edit_snapshot(const char *png) { return ui_color_edit_snapshot(png); }

/* ------------------------------------------------------------ the palette */

static ui_rect cell(size_t i)
{
    ui_rect c = ui_frame_client(pal.s);
    return (ui_rect){ c.x + M + (double)(i % COLS) * CELL_W, c.y + M + (double)(i / COLS) * CELL_H, CELL_W - 6, CELL_H - 6 };
}

static ui_rect edit_btn(void)
{
    ui_rect c = ui_frame_client(pal.s);
    size_t rows = (MAX_SAMPLES + COLS - 1) / COLS;
    return (ui_rect){ c.x + M, c.y + M + (double)rows * CELL_H + 2, BTN_W, ROW };
}

static size_t sample_at(double x, double y)
{
    for (size_t i = 0; i < nsamples; i++) if (ui_rect_has(cell(i), x, y)) return i;
    return SIZE_MAX;
}

static void pal_draw(ui_surface *s, cairo_t *cr, ui_rect clip)
{
    (void)s;
    const ui_scheme *k = &ui_scheme_now;
    ui_frame_draw(pal.s, cr, clip, "Colour Palette");
    ui_rect c = ui_frame_client(pal.s);
    ui_fill(cr, c, k->face);
    for (size_t i = 0; i < nsamples; i++) {
        ui_rect r = cell(i);
        if (i == pal.sel) {   /* (chosen: a frame round it) */
            ui_fill(cr, (ui_rect){ r.x - 3, r.y - 3, r.w + 6, r.h + 6 }, k->selection);
        }
        set_rgb(cr, samples[i]);
        cairo_rectangle(cr, r.x, r.y, r.w, r.h);
        cairo_fill(cr);
        ui_bevel(cr, r, false);
    }
    button(cr, edit_btn(), "Edit colour...", pal.edit_down, false);
    ui_rect st = { c.x, c.y + c.h - STATUS_H, c.w, STATUS_H };
    ui_bevel(cr, (ui_rect){ st.x + 1, st.y + 1, st.w - 2, st.h - 2 }, false);
    ui_set_color(cr, k->text);
    cairo_save(cr);
    cairo_rectangle(cr, st.x + 2, st.y + 2, st.w - 4, st.h - 4);
    cairo_clip(cr);
    char msg[160];
    if (nsamples) snprintf(msg, sizeof msg, "%s: drag it onto a folder or its title bar (Ctrl: titles; Shift: all)", samples[pal.sel]);
    else snprintf(msg, sizeof msg, "No colours: add them in its Properties");
    ui_text_draw(cr, UI_FONT_DIALOG, st.x + 6, st.y + (STATUS_H + ui_font_ascent(UI_FONT_DIALOG)) / 2 - 1, msg, st.w - 12);
    cairo_restore(cr);
}

static void drag_send(void *ctx, const char *mime, int fd)
{
    (void)ctx; (void)mime;
    ui_app_write_async(app, fd, pal.drag, strlen(pal.drag));
}

static void drag_end(void *ctx, bool dropped, uint32_t action) { (void)ctx; (void)dropped; (void)action; }

static void start_drag(size_t i)
{
    snprintf(pal.drag, sizeof pal.drag, "%s", samples[i]);
    int sc = ui_surface_scale(pal.s);
    double w = 32, h = 24;
    cairo_surface_t *img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, (int)w * sc, (int)h * sc);
    cairo_surface_set_device_scale(img, sc, sc);
    cairo_t *cr = cairo_create(img);
    set_rgb(cr, samples[i]);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_fill(cr);
    ui_bevel(cr, (ui_rect){ 0, 0, w, h }, true);
    cairo_destroy(cr);
    const char *mimes[] = { UI_MIME_COLOR };
    ui_drag_start(pal.s, pal.serial, mimes, 1, UI_DND_COPY, img, sc, drag_send, drag_end, NULL);
    cairo_surface_destroy(img);
}

enum { PM_EDIT = 1 };

static void menu_chosen(void *ctx, int64_t id)
{
    size_t i = (size_t)(uintptr_t)ctx;
    if (i < nsamples && id == PM_EDIT) colorpal_edit(i);
}

static void sample_menu(size_t i, double x, double y, uint32_t serial)
{
    ui_menu_item items[] = { { PM_EDIT, "Edit colour...", true, false, NULL, 0 } };
    ui_menu_popup(pal.s, items, sizeof items / sizeof *items, x, y, serial, menu_chosen, (void *)(uintptr_t)i);
}

static void pal_pointer(ui_surface *s, const ui_pointer_event *e)
{
    ui_hit h = ui_frame_hit(s, e->x, e->y);
    if ((e->kind != UI_PRESS || h != UI_HIT_CLIENT) && ui_frame_pointer(s, e) && e->kind == UI_PRESS) return;
    if (e->kind == UI_PRESS && h == UI_HIT_CLIENT) {
        size_t i = sample_at(e->x, e->y);
        if (i != SIZE_MAX) {
            pal.sel = i;
            ui_surface_damage_all(s);
            if (e->button == UI_BTN1 && e->clicks == 2) { colorpal_edit(i); return; }
            if (ui_mouse_is(UI_ACT_DRAG, e) || ui_mouse_is(UI_ACT_POPUP, e)) {
                pal.armed = ui_mouse_is(UI_ACT_DRAG, e);
                pal.popup_armed = ui_mouse_is(UI_ACT_POPUP, e);
                pal.press_i = i;
                pal.px = e->x;
                pal.py = e->y;
                pal.serial = e->serial;
            }
            return;
        }
        if (e->button == UI_BTN1 && ui_rect_has(edit_btn(), e->x, e->y)) { pal.edit_down = true; ui_surface_damage_all(s); }
        return;
    }
    if (e->kind == UI_MOTION && pal.armed && hypot(e->x - pal.px, e->y - pal.py) > 4) {
        pal.armed = pal.popup_armed = false;
        start_drag(pal.press_i);
        return;
    }
    if (e->kind == UI_RELEASE) {
        if (pal.popup_armed) sample_menu(pal.press_i, e->x, e->y, e->serial);
        pal.armed = pal.popup_armed = false;
        if (pal.edit_down) {
            pal.edit_down = false;
            ui_surface_damage_all(s);
            if (ui_rect_has(edit_btn(), e->x, e->y)) colorpal_edit(pal.sel);
        }
    }
}

static void pal_key(ui_surface *s, const ui_key_event *e)
{
    if (!nsamples) return;
    size_t n = nsamples;
    switch (e->sym) {
    case XKB_KEY_Right: pal.sel = (pal.sel + 1) % n; break;
    case XKB_KEY_Left: pal.sel = (pal.sel + n - 1) % n; break;
    case XKB_KEY_Down: if (pal.sel + COLS < n) pal.sel += COLS; break;
    case XKB_KEY_Up: if (pal.sel >= COLS) pal.sel -= COLS; break;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: colorpal_edit(pal.sel); return;
    default: return;
    }
    ui_surface_damage_all(s);
}

static void pal_free_later(void *arg)
{
    (void)arg;
    ui_surface_destroy(pal.s);
    pal.s = NULL;
    pal.closing = false;
}

static void pal_close(ui_surface *s)
{
    (void)s;
    if (!pal.s || pal.closing) return;
    pal.closing = true;
    events_raise("window.close", "Colour Palette", "window", (ui_rect){ 0, 0, 0, 0 });
    ui_app_post(app, pal_free_later, NULL);
}

static void pal_resized(ui_surface *s, double w, double h) { (void)w; (void)h; ui_surface_damage_all(s); }
static void pal_focus(ui_surface *s, bool on) { (void)on; ui_frame_damage(s); }
static const ui_surface_ops pal_ops = { .draw = pal_draw, .pointer = pal_pointer, .key = pal_key, .resized = pal_resized,
                                        .close = pal_close, .focus = pal_focus,
                                       .drag_motion = ui_font_drag_motion, .drop = ui_font_drop };   /* a font: the Dialogs font */

void colorpal_init(ui_app *a, colorpal_apply_fn fn)
{
    app = a;
    apply = fn;
    if (!nsamples)
        colorpal_set_samples("#ffffff;#c0c0c0;#808080;#404040;#000000;#008080;#ff0000;#800000;#ffff00;#808000;#00ff00;#008000;"
                             "#00ffff;#0000ff;#000080;#ff00ff;#800080;#ff8000;#804000;#ffc0c0;#c0ffc0;#c0c0ff;#ffffc0;#c0ffff;"
                             "#3a6ea5;#5f9ea0;#cccccc;#e0d8b0;#b0c4de;#2f4f4f");
}

void colorpal_open(void)
{
    if (pal.s && !pal.closing) { ui_window_activate(pal.s); return; }
    double fr = ui_scheme_now.title_h + 2 * ui_scheme_now.border;
    size_t rows = (MAX_SAMPLES + COLS - 1) / COLS;
    double w = 2 * M + COLS * CELL_W + 2 * ui_scheme_now.border + 120;
    double h = 2 * M + (double)rows * CELL_H + ROW + 2 * M + STATUS_H + fr;
    pal.s = ui_window_new(app, &pal_ops, NULL, "io.github.sungsookhim.Objectspace.ColourPalette", w, h);
    ui_window_set_title(pal.s, "Colour Palette");
    events_raise("window.open", "Colour Palette", "window", (ui_rect){ 0, 0, 0, 0 });
}

bool colorpal_is_open(void) { return pal.s && !pal.closing; }
size_t colorpal_count(void) { return nsamples; }
const char *colorpal_sample(size_t i) { return i < nsamples ? samples[i] : NULL; }
bool colorpal_snapshot(const char *png) { return pal.s && ui_surface_snapshot(pal.s, png); }
