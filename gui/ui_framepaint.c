/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The window frame's geometry and painting, apart from any surface
 * (ui.h: ui_frame_geom): the toolkit's windows draw their own frames with
 * it, and osd-compositor draws other programs' frames with it, so both
 * look the same. Square by default (gui-design.md: Appearance). */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ui.h"

/* Title bars' font (the Font Palette's; the interface font's bold unless set). */
static ui_font title_font = UI_FONT_BOLD;
void ui_frame_set_title_font(ui_font f) { title_font = f; }

static double bw(void) { return ui_scheme_now.border; }

ui_rect ui_frame_geom_client(const ui_frame_geom *s)
{
    const ui_scheme *k = &ui_scheme_now;
    if (s->frameless) return (ui_rect){ 0, 0, s->w, s->h };
    double b = s->maximized ? 0 : bw();
    ui_rect r = { b, b + k->title_h, s->w - 2 * b, s->h - 2 * b - k->title_h };
    if (r.w < 0) r.w = 0;
    if (r.h < 0) r.h = 0;
    return r;
}

static ui_rect title_rect(const ui_frame_geom *s)
{
    double b = s->maximized ? 0 : bw();
    ui_rect r = { b, b, s->w - 2 * b, ui_scheme_now.title_h };
    return r;
}

/* which: 0 system menu (left), 1 minimize, 2 maximize, 3 close (right). */
ui_rect ui_frame_geom_button(const ui_frame_geom *s, int which)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_rect t = title_rect(s);
    double y = t.y + (t.h - k->button_h) / 2;
    ui_rect r = which == 0 ? (ui_rect){ t.x + 3, y, k->button_h, k->button_h }
                           : (ui_rect){ t.x + t.w - 3 - (4 - which) * (k->button_w + 2), y, k->button_w, k->button_h };
    /* Mirrored layout: the system menu on the right, close first on the left. */
    if (k->title_mirrored) r.x = t.x + t.w - (r.x - t.x) - r.w;
    return r;
}

static bool buttons_shown(const ui_frame_geom *s)
{
    if (!ui_scheme_now.buttons_on_hover) return true;
    return s->pointer_inside && s->hover >= UI_HIT_TITLE && s->hover <= UI_HIT_CLOSE;
}

ui_hit ui_frame_geom_hit(const ui_frame_geom *s, double x, double y)
{
    if (x < 0 || y < 0 || x >= s->w || y >= s->h) return UI_HIT_NONE;
    if (s->frameless) return UI_HIT_CLIENT;
    double b = s->maximized ? 0 : bw();
    if (x < b || y < b || x >= s->w - b || y >= s->h - b) return UI_HIT_BORDER;
    ui_rect t = title_rect(s);
    if (ui_rect_has(t, x, y)) {
        for (int i = 0; i < 4; i++)
            if (!(s->close_only && (i == 1 || i == 2)) && ui_rect_has(ui_frame_geom_button(s, i), x, y)) {
                if (i && !buttons_shown(s) && ui_scheme_now.buttons_on_hover) return UI_HIT_TITLE;
                return (ui_hit)(UI_HIT_SYSMENU + i);
            }
        return UI_HIT_TITLE;
    }
    return UI_HIT_CLIENT;
}

static void rounded(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

/* A colour lighter (f > 1, toward white) or darker (f < 1). */
static ui_color shade(ui_color c, double f)
{
    if (f < 1) return (ui_color){ c.r * f, c.g * f, c.b * f, c.a };
    double t = fmin(1, f - 1);
    return (ui_color){ c.r + (1 - c.r) * t, c.g + (1 - c.g) * t, c.b + (1 - c.b) * t, c.a };
}

static void square_glyph(cairo_t *cr, const ui_frame_geom *s, int which, ui_rect r, double o)
{
    cairo_set_line_width(cr, 1.5);
    switch (which) {
    case 0:   /* system menu: a small window */
        cairo_rectangle(cr, r.x + 3.5 + o, r.y + 4.5 + o, r.w - 7, r.h - 8);
        cairo_stroke(cr);
        cairo_rectangle(cr, r.x + 3.5 + o, r.y + 4.5 + o, r.w - 7, 2);
        cairo_fill(cr);
        break;
    case 1:   /* minimize: a dot low down */
        cairo_rectangle(cr, r.x + r.w / 2 - 2 + o, r.y + r.h - 6 + o, 4, 3);
        cairo_fill(cr);
        break;
    case 2:   /* maximize or restore */
        if (s->maximized) {
            cairo_rectangle(cr, r.x + 6.5 + o, r.y + 3.5 + o, r.w - 10, r.h - 9);
            cairo_rectangle(cr, r.x + 3.5 + o, r.y + 6.5 + o, r.w - 10, r.h - 9);
        } else {
            cairo_rectangle(cr, r.x + 4.5 + o, r.y + 3.5 + o, r.w - 9, r.h - 7);
        }
        cairo_stroke(cr);
        break;
    case 3:   /* close */
        cairo_move_to(cr, r.x + 5 + o, r.y + 4 + o);
        cairo_line_to(cr, r.x + r.w - 5 + o, r.y + r.h - 4 + o);
        cairo_move_to(cr, r.x + r.w - 5 + o, r.y + 4 + o);
        cairo_line_to(cr, r.x + 5 + o, r.y + r.h - 4 + o);
        cairo_stroke(cr);
        break;
    }
}

/* The Pipes' glyphs before 0.11, Warp 4's set in round buttons: drawn round a centre. */
static void round_glyph(cairo_t *cr, const ui_frame_geom *s, int which, double cx, double cy, double o)
{
    cairo_set_line_width(cr, 1.5);
    cx += o;
    cy += o;
    switch (which) {
    case 1: cairo_move_to(cr, cx - 3.5, cy + 0.5); cairo_line_to(cr, cx + 3.5, cy + 0.5); break;
    case 2:
        if (s->maximized) {
            cairo_rectangle(cr, cx - 3, cy - 1.5, 4.5, 4.5);
            cairo_move_to(cr, cx - 1.5, cy - 1.5);
            cairo_line_to(cr, cx - 1.5, cy - 3);
            cairo_line_to(cr, cx + 3, cy - 3);
            cairo_line_to(cr, cx + 3, cy + 1.5);
            cairo_line_to(cr, cx + 1.5, cy + 1.5);
        } else {
            cairo_rectangle(cr, cx - 3, cy - 3, 6, 6);
        }
        break;
    case 3:
        cairo_move_to(cr, cx - 3, cy - 3); cairo_line_to(cr, cx + 3, cy + 3);
        cairo_move_to(cr, cx + 3, cy - 3); cairo_line_to(cr, cx - 3, cy + 3);
        break;
    }
    cairo_stroke(cr);
}

/* The minimize, maximize (restore) and close glyphs (0.11): the scheme's
 * set (ui_title_buttons), drawn round the button's centre in units of the
 * 1x button (about 10 x 10); the round buttons draw them smaller. */
static void sq_stroke(cairo_t *cr, double w)
{
    cairo_set_line_width(cr, w);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_SQUARE);
    cairo_stroke(cr);
}

static void cross(cairo_t *cr, double cx, double cy, double h, double w)
{
    cairo_move_to(cr, cx - h, cy - h);
    cairo_line_to(cr, cx + h, cy + h);
    cairo_move_to(cr, cx + h, cy - h);
    cairo_line_to(cr, cx - h, cy + h);
    sq_stroke(cr, w);
}

static void little_window(cairo_t *cr, double x, double y, double w, double h)
{
    cairo_rectangle(cr, x + 0.5, y + 0.5, w, h);
    sq_stroke(cr, 1);
    cairo_rectangle(cr, x, y, w + 1, 2);   /* (whole pixels: sharp at 1x) */
    cairo_fill(cr);
}

static void triangle(cairo_t *cr, double cx, double base, double tip, double half)
{
    cairo_move_to(cr, cx - half, base);
    cairo_line_to(cr, cx + half, base);
    cairo_line_to(cr, cx, tip);
    cairo_close_path(cr);
    cairo_fill(cr);
}

static void set_glyph(cairo_t *cr, int set, int which, double cx, double cy, bool maxed)
{
    cairo_new_path(cr);
    cairo_save(cr);
    switch (set) {
    case UI_BUTTONS_WINDOWS:   /* a small window at the bottom left, a big one, a bolder X */
        if (which == 1) little_window(cr, cx - 5, cy, 5, 4);
        else if (which == 2 && maxed) { little_window(cr, cx - 2, cy - 5, 7, 6); little_window(cr, cx - 5, cy - 1, 7, 6); }
        else if (which == 2) little_window(cr, cx - 5, cy - 5, 10, 9);
        else cross(cr, cx, cy, 4, 2);
        break;
    case UI_BUTTONS_ARROWS:    /* down to minimize, up to maximize, up and down to restore */
        if (which == 1) triangle(cr, cx, cy - 2, cy + 3, 4.5);
        else if (which == 2 && maxed) { triangle(cr, cx, cy - 1, cy - 5, 3.5); triangle(cr, cx, cy + 1, cy + 5, 3.5); }
        else if (which == 2) triangle(cr, cx, cy + 2, cy - 3, 4.5);
        else cross(cr, cx, cy, 4, 1.5);
        break;
    case UI_BUTTONS_THIN:      /* 1 px: a line, a square, a cross, a little larger */
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
        cairo_set_line_width(cr, 1);
        if (which == 1) { cairo_move_to(cr, cx - 5, cy + 0.5); cairo_line_to(cr, cx + 5, cy + 0.5); }
        else if (which == 2 && maxed) { cairo_rectangle(cr, cx - 1.5, cy - 4.5, 7, 7); cairo_rectangle(cr, cx - 4.5, cy - 1.5, 7, 7); }
        else if (which == 2) cairo_rectangle(cr, cx - 4.5, cy - 4.5, 9, 9);
        else { cairo_move_to(cr, cx - 5, cy - 5); cairo_line_to(cr, cx + 5, cy + 5); cairo_move_to(cr, cx + 5, cy - 5); cairo_line_to(cr, cx - 5, cy + 5); }
        cairo_stroke(cr);
        break;
    case UI_BUTTONS_HEAVY:     /* thick strokes, to be read at a distance */
        /* (on whole pixels, even widths round the centre: sharp at 1x) */
        if (which == 1) { cairo_rectangle(cr, cx - 4, cy + 2, 8, 3); cairo_fill(cr); }
        else if (which == 2 && maxed) { cairo_rectangle(cr, cx - 2, cy - 5, 7, 7); cairo_rectangle(cr, cx - 5, cy - 2, 7, 7); sq_stroke(cr, 2); }
        else if (which == 2) { cairo_rectangle(cr, cx - 4, cy - 4, 8, 8); sq_stroke(cr, 2); }
        else cross(cr, cx, cy, 4, 3);
        break;
    default:                   /* Warp 4's: a dot low down, a window, an X */
        if (which == 1) { cairo_rectangle(cr, cx - 2, cy + 2, 4, 3); cairo_fill(cr); }
        else if (which == 2 && maxed) { cairo_rectangle(cr, cx - 2.5, cy - 4.5, 6, 6); cairo_rectangle(cr, cx - 5.5, cy - 1.5, 6, 6); sq_stroke(cr, 1.5); }
        else if (which == 2) { cairo_rectangle(cr, cx - 4.5, cy - 4.5, 9, 9); sq_stroke(cr, 1.5); }
        else cross(cr, cx, cy, 4, 1.5);
        break;
    }
    cairo_restore(cr);
}

/* A glyph in a square button (o: pressed, down a pixel), or in a round one (smaller). */
static void button_glyph(cairo_t *cr, const ui_frame_geom *s, int which, ui_rect r, double o)
{
    if (which == 0 || ui_scheme_now.title_buttons == UI_BUTTONS_WARP4) { square_glyph(cr, s, which, r, o); return; }   /* (as before 0.11) */
    set_glyph(cr, ui_scheme_now.title_buttons, which, floor(r.x + r.w / 2) + o, floor(r.y + r.h / 2) + o, s->maximized);
}

static void round_button_glyph(cairo_t *cr, const ui_frame_geom *s, int which, double cx, double cy)
{
    if (ui_scheme_now.title_buttons == UI_BUTTONS_WARP4) { round_glyph(cr, s, which, cx, cy, 0); return; }   /* (as before 0.11) */
    cairo_save(cr);
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, 0.72, 0.72);
    set_glyph(cr, ui_scheme_now.title_buttons, which, 0, 0, s->maximized);
    cairo_restore(cr);
}

static void draw_button(cairo_t *cr, const ui_frame_geom *s, int which)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_rect r = ui_frame_geom_button(s, which);
    ui_hit me = (ui_hit)(UI_HIT_SYSMENU + which);
    bool down = s->pressed == me && s->hover == s->pressed;
    bool over = s->pointer_inside && s->hover == me;
    ui_color on_title = s->activated ? k->title_text : k->title_text_inactive;
    const ui_color red = { 0.85, 0.19, 0.17, 1 };
    if (which == 0 && s->icon) {
        /* the window's own icon, as OS/2's title bars showed it: no button
         * round it, a little larger than the buttons, down a pixel when pressed */
        double d = fmin(k->title_h - 4, r.h + 2), o = down ? 1 : 0;
        double iw = cairo_image_surface_get_width(s->icon), ih = cairo_image_surface_get_height(s->icon);
        if (iw > 0 && ih > 0) {
            double sc = d / fmax(iw, ih);
            cairo_save(cr);
            cairo_translate(cr, r.x + (r.w - iw * sc) / 2 + o, r.y + (r.h - ih * sc) / 2 + o);
            cairo_scale(cr, sc, sc);
            cairo_set_source_surface(cr, s->icon, 0, 0);
            cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
            cairo_paint(cr);
            cairo_restore(cr);
        }
        return;
    }
    switch (k->frame_style) {
    case UI_STYLE_FLAT: {
        /* flat: the glyph on the title bar, a light patch under the pointer */
        if (over || down) {
            ui_color h = on_title;
            h.a = down ? 0.35 : 0.2;
            ui_fill(cr, r, which == 3 && over ? red : h);
        }
        ui_set_color(cr, on_title);
        button_glyph(cr, s, which, r, down ? 1 : 0);
        return;
    }
    case UI_STYLE_PIPE: {
        if (which == 0) { ui_set_color(cr, on_title); square_glyph(cr, s, 0, r, 0); return; }
        /* round, shaded buttons; close red under the pointer */
        double d = fmin(r.w, r.h), cx = r.x + r.w / 2, cy = r.y + r.h / 2, rr = d / 2 - 0.5;
        ui_color base = which == 3 && over ? red : k->face;
        cairo_pattern_t *g = cairo_pattern_create_radial(cx - rr / 3, cy - rr / 2, 1, cx, cy, rr + 1);
        ui_color hi = shade(base, down ? 0.85 : 1.3), lo = shade(base, down ? 1.1 : 0.78);
        cairo_pattern_add_color_stop_rgba(g, 0, hi.r, hi.g, hi.b, 1);
        cairo_pattern_add_color_stop_rgba(g, 1, lo.r, lo.g, lo.b, 1);
        cairo_set_source(cr, g);
        cairo_arc(cr, cx, cy, rr, 0, 2 * M_PI);
        cairo_fill_preserve(cr);
        cairo_pattern_destroy(g);
        ui_set_color(cr, k->dark);
        cairo_set_line_width(cr, 0.8);
        cairo_stroke(cr);
        ui_set_color(cr, which == 3 && over ? (ui_color){ 1, 1, 1, 1 } : k->text);
        round_button_glyph(cr, s, which, cx, cy);
        return;
    }
    case UI_STYLE_SLIM_PIPE: {
        if (which == 0) { ui_set_color(cr, on_title); square_glyph(cr, s, 0, r, 0); return; }
        double d = fmin(r.w, r.h), cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        if (over || down) {
            ui_color h = on_title;
            h.a = down ? 0.35 : 0.22;
            ui_set_color(cr, which == 3 && over ? red : h);
            cairo_arc(cr, cx, cy, d / 2, 0, 2 * M_PI);
            cairo_fill(cr);
        }
        ui_set_color(cr, which == 3 && over ? (ui_color){ 1, 1, 1, 1 } : on_title);
        round_button_glyph(cr, s, which, cx, cy);
        return;
    }
    default:
        break;
    }
    ui_fill(cr, r, k->face);
    ui_bevel(cr, r, !down);
    ui_set_color(cr, k->text);
    button_glyph(cr, s, which, r, down ? 1 : 0);
}

static void line_rect(cairo_t *cr, double x, double y, double w, double h, ui_color c)
{
    ui_set_color(cr, c);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, h - 1);
    cairo_stroke(cr);
}

/* The border, in the frame's style: drawn in the border's width b. */
static void draw_border(cairo_t *cr, const ui_frame_geom *s, double b, double rad, ui_color tc)
{
    const ui_scheme *k = &ui_scheme_now;
    double w = s->w, h = s->h;
    ui_rect inner = { b - 1, b - 1, w - 2 * b + 2, h - 2 * b + 2 };
    switch (k->frame_style) {
    case UI_STYLE_ETCHED:
    case UI_STYLE_RIDGE: {
        bool ridge = k->frame_style == UI_STYLE_RIDGE;
        ui_bevel(cr, (ui_rect){ 0, 0, w, h }, ridge);
        if (b > 2) {
            ui_bevel(cr, (ui_rect){ 1, 1, w - 2, h - 2 }, !ridge);
            ui_bevel(cr, inner, false);
        }
        break;
    }
    case UI_STYLE_DOUBLE: {
        if (b <= 2) { line_rect(cr, 0, 0, w, h, k->dark); break; }
        line_rect(cr, 0, 0, w, h, k->dark);
        ui_bevel(cr, (ui_rect){ 1, 1, w - 2, h - 2 }, true);
        ui_bevel(cr, (ui_rect){ 3, 3, w - 6, h - 6 }, true);
        ui_bevel(cr, inner, false);
        /* notches across the border near each corner: where a drag sizes both ways */
        double n = k->title_h + b;
        double seg[8][4] = {
            { n, 0, n, b }, { w - n, 0, w - n, b }, { n, h - b, n, h }, { w - n, h - b, w - n, h },
            { 0, n, b, n }, { w - b, n, w, n }, { 0, h - n, b, h - n }, { w - b, h - n, w, h - n },
        };
        cairo_set_line_width(cr, 1);
        for (int i = 0; i < 8; i++) {
            bool vert = seg[i][0] == seg[i][2];
            ui_set_color(cr, k->shadow);
            cairo_move_to(cr, seg[i][0] + 0.5, seg[i][1] + 0.5);
            cairo_line_to(cr, seg[i][2] + 0.5, seg[i][3] - (vert ? 0.5 : 0) + (vert ? 0 : 0.5));
            cairo_stroke(cr);
            ui_set_color(cr, k->light);
            if (vert) { cairo_move_to(cr, seg[i][0] + 1.5, seg[i][1] + 0.5); cairo_line_to(cr, seg[i][2] + 1.5, seg[i][3] - 0.5); }
            else { cairo_move_to(cr, seg[i][0] + 0.5, seg[i][1] + 1.5); cairo_line_to(cr, seg[i][2] - 0.5, seg[i][3] + 1.5); }
            cairo_stroke(cr);
        }
        break;
    }
    case UI_STYLE_FLAT:
        if (rad > 0) break;   /* (the rounded outline, drawn last) */
        line_rect(cr, 0, 0, w, h, k->dark);
        break;
    case UI_STYLE_PIPE:
        /* a tube: rings shaded across its width as a cylinder, dark at both
         * edges, a highlight a third in, in the title bar's colour */
        for (int i = 0; i < (int)b; i++) {
            double t = (i + 0.5) / b;
            double f = b <= 2 ? 0.7 : 0.55 + 0.9 * exp(-((t - 0.33) / 0.25) * ((t - 0.33) / 0.25));
            ui_set_color(cr, shade(tc, f));
            cairo_set_line_width(cr, 1);
            rounded(cr, i + 0.5, i + 0.5, w - 2 * i - 1, h - 2 * i - 1, fmax(0.5, rad - i));
            cairo_stroke(cr);
        }
        break;
    case UI_STYLE_SLIM_PIPE:
        ui_set_color(cr, shade(tc, 0.7));
        cairo_set_line_width(cr, 1);
        rounded(cr, 0.5, 0.5, w - 1, h - 1, fmax(0.5, rad));
        cairo_stroke(cr);
        break;
    default:   /* Raised: Warp 4's */
        ui_bevel(cr, (ui_rect){ 0, 0, w, h }, true);
        ui_bevel(cr, inner, false);
        break;
    }
}

void ui_frame_geom_draw(const ui_frame_geom *s, cairo_t *cr, ui_rect clip, const char *title)
{
    const ui_scheme *k = &ui_scheme_now;
    if (s->frameless) return;
    double rad = s->maximized ? 0 : ui_frame_radius();
    ui_rect c = ui_frame_geom_client(s);
    /* Only the frame: the client area is the owner's. */
    bool frame_part = clip.x < c.x || clip.y < c.y || clip.x + clip.w > c.x + c.w || clip.y + clip.h > c.y + c.h;
    if (!frame_part) return;
    bool pipe = k->frame_style == UI_STYLE_PIPE || k->frame_style == UI_STYLE_SLIM_PIPE;
    ui_color tc = !s->activated ? k->title_inactive : s->own_title_color ? s->title_color : k->title_active;
    cairo_save(cr);
    if (rad > 0) {
        /* Rounded corners (a setting, or a Pipe's): outside is clear. */
        cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
        cairo_paint(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
        rounded(cr, 0, 0, s->w, s->h, rad);
        cairo_clip(cr);
    }
    cairo_rectangle(cr, 0, 0, s->w, s->h);
    cairo_rectangle(cr, c.x, c.y, c.w, c.h);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    /* the Pipes: the frame in the title bar's colour, the title bar grown out of it */
    ui_set_color(cr, pipe && k->translucency != 1 ? tc : k->face);
    cairo_fill(cr);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
    if (!s->maximized && bw() > 0) draw_border(cr, s, bw(), rad, tc);
    ui_rect t = title_rect(s);
    if (k->translucency == 1) {
        /* Translucent title bar: what is behind the window shows through. */
        tc.a = 0.8;
        cairo_save(cr);
        cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
        ui_fill(cr, t, tc);
        cairo_restore(cr);
    } else {
        ui_fill(cr, t, tc);
    }
    ui_rect sys = ui_frame_geom_button(s, 0), mn = ui_frame_geom_button(s, s->close_only ? 3 : 1);
    double left, right;
    if (!k->title_mirrored) {
        left = sys.x + sys.w + 6;
        right = buttons_shown(s) ? mn.x - 6 : t.x + t.w - 6;
    } else {
        left = buttons_shown(s) ? mn.x + mn.w + 6 : t.x + 6;
        right = sys.x - 6;
    }
    ui_set_color(cr, s->activated ? k->title_text : k->title_text_inactive);
    ui_font tf = s->own_title_font ? s->title_font : title_font;
    double tw = ui_text_width(tf, title);
    double tx = left + fmax(0, ((right - left) - tw) / 2);   /* centred, as in Warp 4 */
    ui_text_draw(cr, tf, tx, t.y + (t.h + ui_font_ascent(tf)) / 2 - 1, title, right - tx);
    draw_button(cr, s, 0);
    if (buttons_shown(s))
        for (int i = 1; i < 4; i++)
            if (!(s->close_only && (i == 1 || i == 2))) draw_button(cr, s, i);
    if (rad > 0 && !pipe) {
        rounded(cr, 0.5, 0.5, s->w - 1, s->h - 1, rad);
        ui_set_color(cr, k->dark);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}
