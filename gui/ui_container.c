/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Containers: icon and details views over a model of any size
 * (gui-design.md, Widget set 2). Rows are fetched through the source as
 * they come into view; unloaded rows are placeholders. */
#define _GNU_SOURCE
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <poll.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "ui_internal.h"

/* A row (details, tree) and a line of an icon's title: from the
 * container's font (the folder's, from the Font Palette). */
#define ROW_H row_h_of(c)
#define LABEL_H label_h_of(c)
#define LABEL_MAX 12             /* lines of a whole title shown */
#define HEAD_H 20
#define SB_W 16
#define SBW(c) ((c)->no_scrollbars ? 0 : SB_W)
#define CELL_W (iset(c)->cell_w)
#define CELL_H (iset(c)->cell_h)
#define ICON (iset(c)->large)
#define INDENT 20                /* tree view: per level */

struct ui_container {
    bool no_scrollbars;      /* the desktop: none drawn, none taken */
    ui_layer_draw_fn backdrop;   /* behind the items, if set (the desktop) */
    void *backdrop_ctx;
    ui_layer_draw_fn background; /* a folder window's (scrolls with the items) */
    void *background_ctx;
    bool bg_picture;             /* a picture behind: titles as on the desktop */
    bool whole_titles;           /* every title whole, cells as tall as they need */
    ui_font font;                /* the items' titles (the interface font unless set) */
    bool has_title_color;        /* its titles' own colour (a folder's Title colour) */
    ui_color title_color;
    bool own_set;                /* its own icon set, else the System's */
    ui_icon_set set;
    ui_surface *s;
    const ui_container_src *src;
    void *ctx;
    ui_view view;
    ui_rect r;
    double scroll;            /* whole logical pixels */
    double hscroll;           /* free icon view only */
    bool hthumb_drag;
    size_t count;
    uint8_t *sel;             /* selection bitmap */
    size_t selcap, nsel;
    size_t cursor, anchor;
    bool has_cursor, focused;
    bool thumb_drag;
    double thumb_off;
    int arrow_down;           /* -1 up, +1 down, 0 none */
    int trough_down;          /* paging while held: -1 up, +1 down, 0 none */
    double trough_y;          /* the pointer, while paging: the thumb stops there */
    int rep_fd;               /* held arrow or trough: the repeat, -1 none yet */
    ui_rect over;             /* a box over the list, in window coordinates (w 0: none) */
    ui_layer_draw_fn over_draw;
    void *over_ctx;
    int emph;                 /* a pop-up menu's: 1 for emph_i (and the selection
                               * with it), 2 for the folder itself, 0 none */
    size_t emph_i;
    bool band;
    double bx0, by0, bx1, by1;   /* rubber band, content coordinates */
    bool b2_down;
    double b2x, b2y;
    uint32_t b2_serial;
    const char *name_head;
    char ta[64];             /* type-ahead: what was typed, the last key's time */
    double ta_ms;   /* details view: the second column's title (NULL: "Name") */   /* the press's: GNOME grants a menu's grab for a press, not a release */
    size_t vis_first, vis_last;
    ui_layer *layer;          /* rows are drawn here; NULL: on the surface */
    ui_entry *rename;         /* in-place rename, if active */
    size_t rename_i;
    size_t drag_i;            /* the drag button went down on this item */
    double drag_x, drag_y;
    uint32_t drag_serial;
    size_t drop_i;            /* target emphasis, as in OS/2 */
    /* details view (v0.3-design 4): columns 1 title .. 5 last write */
    unsigned col_shown;       /* bits 1 real name, 2 type, 4 size, 8 last write */
    double col_w[6];          /* dragged widths (0: as it fits) */
    int sort_col;             /* the column shown sorted (-1 none) */
    bool sort_desc;
    void (*head_clicked)(void *ctx, int col);
    void (*cols_resized)(void *ctx, const double *widths);
    void *head_ctx;
    int head_down;            /* a heading pressed (-1 none) */
    int col_drag;             /* a column's right edge dragged (-1 none) */
    double col_drag_x0, col_drag_w0;
};

/* -------------------------------------------------------------- geometry */

static ui_rect head_rect(ui_container *c)
{
    return (ui_rect){ c->r.x, c->r.y, c->r.w - SBW(c), c->view == UI_VIEW_DETAILS ? HEAD_H : 0 };
}

static bool free_icons(ui_container *c) { return c->view == UI_VIEW_ICON && c->src->item_pos && c->src->items_in; }

static double content_w(ui_container *c)
{
    double w = 0, h = 0;
    if (free_icons(c) && c->src->content_size) c->src->content_size(c->ctx, &w, &h);
    return w + 8;
}

/* A horizontal scroll bar when placed icons reach past the window. */
static bool has_hsb(ui_container *c)
{
    return !c->no_scrollbars && free_icons(c) && content_w(c) > c->r.w - SBW(c);
}

static ui_rect list_rect(ui_container *c)
{
    ui_rect h = head_rect(c);
    double hb = has_hsb(c) ? SB_W : 0;
    return (ui_rect){ c->r.x, c->r.y + h.h, c->r.w - SBW(c), c->r.h - h.h - hb };
}

static ui_rect hsb_rect(ui_container *c)
{
    return (ui_rect){ c->r.x, c->r.y + c->r.h - SB_W, c->r.w - SB_W, SB_W };
}

static double max_hscroll(ui_container *c)
{
    double m = content_w(c) - list_rect(c).w;
    return m > 0 ? floor(m) : 0;
}

static ui_rect sb_rect(ui_container *c) { return (ui_rect){ c->r.x + c->r.w - SBW(c), c->r.y, SBW(c), c->r.h }; }

static const ui_icon_set *iset(const ui_container *c) { return c->own_set ? &c->set : ui_icons(); }

/* The icon of a row: the Details view's the set's small, a tree's its
 * middle size. */
static double row_icon(const ui_container *c) { return c->view == UI_VIEW_TREE ? iset(c)->middle : iset(c)->small; }

/* (the interface font's as always; a palette font's as it needs; at
 * least its icon's) */
static double row_h_of(const ui_container *c)
{
    double h = ui_font_is_interface(c->font) ? 20 : fmax(20, ceil(ui_font_line_h(c->font)) + 4);
    return fmax(h, row_icon(c) + 4);
}
static double label_h_of(const ui_container *c) { return ui_font_is_interface(c->font) ? 16 : fmax(16, ceil(ui_font_line_h(c->font))); }

static size_t cols(ui_container *c)
{
    if (c->view != UI_VIEW_ICON) return 1;
    size_t n = (size_t)(list_rect(c).w / CELL_W);
    return n ? n : 1;
}

static double line_h(ui_container *c) { return c->view == UI_VIEW_ICON ? CELL_H : ROW_H; }

static size_t nlines(ui_container *c) { return (c->count + cols(c) - 1) / cols(c); }

static double content_h(ui_container *c)
{
    if (free_icons(c)) {
        double w = 0, h = 0;
        if (c->src->content_size) c->src->content_size(c->ctx, &w, &h);
        return h + 8;
    }
    return (double)nlines(c) * line_h(c) + (c->view == UI_VIEW_ICON ? 8 : 0);
}

static double max_scroll(ui_container *c)
{
    double m = content_h(c) - list_rect(c).h;
    return m > 0 ? floor(m) : 0;
}

/* Item i's cell width: its own in the free layout (OS/2's), else a cell's. */
static double cell_w(ui_container *c, size_t i)
{
    if (!free_icons(c) || !c->src->item_w) return CELL_W;
    double w = c->src->item_w(c->ctx, i);
    return w > 8 ? w : CELL_W;
}

static double cell_h(ui_container *c, size_t i)
{
    if (free_icons(c) && c->src->item_h) {   /* (0.12) the free layout: as its title needs, a one-line title's shorter */
        double fh = c->src->item_h(c->ctx, i);
        return fh > 0 ? fh : CELL_H;
    }
    if (!c->whole_titles || !c->src->item_h) return CELL_H;
    double h = c->src->item_h(c->ctx, i);
    return h > CELL_H ? h : CELL_H;
}

/* Item i's rectangle in content coordinates: x as on the surface, y from
 * the top of the content (independent of scrolling). */
static ui_rect item_crect(ui_container *c, size_t i)
{
    ui_rect l = list_rect(c);
    if (c->view != UI_VIEW_ICON) return (ui_rect){ l.x, (double)i * ROW_H, l.w, ROW_H };
    if (free_icons(c)) {
        double x = 0, y = 0;
        c->src->item_pos(c->ctx, i, &x, &y);
        return (ui_rect){ l.x + 4 + x - c->hscroll, 4 + y, cell_w(c, i), cell_h(c, i) };
    }
    size_t k = cols(c), row = i / k, col = i % k;
    return (ui_rect){ l.x + 4 + (double)col * CELL_W, 4 + (double)row * CELL_H, CELL_W, CELL_H };
}

/* ... and in surface coordinates (may be off screen). */
static ui_rect item_rect(ui_container *c, size_t i)
{
    ui_rect r = item_crect(c, i);
    r.y += list_rect(c).y - c->scroll;
    return r;
}

/* The visible part of the content, in content coordinates. */
static ui_rect window_crect(ui_container *c)
{
    ui_rect l = list_rect(c);
    return (ui_rect){ l.x, c->scroll, l.w, l.h };
}

static void columns(ui_container *c, double *x);
static void open_menu(ui_container *c, size_t i, double x, double y, uint32_t serial);
static void set_emph(ui_container *c, int mode, size_t i);

/* Where the rename entry sits: over the title (details: the Title column;
 * icons: the label), content coordinates. */
static ui_rect rename_crect(ui_container *c, size_t i)
{
    ui_rect r = item_crect(c, i);
    if (c->view == UI_VIEW_DETAILS) {
        double x[7];
        columns(c, x);
        return (ui_rect){ x[1] - 3, r.y, x[2] - x[1] - 3, ROW_H };
    }
    if (c->view == UI_VIEW_TREE) {
        ui_item it = { 0 };
        c->src->item(c->ctx, i, &it);
        double x = r.x + 4 + it.depth * INDENT + INDENT + row_icon(c) + 4;
        return (ui_rect){ x - 3, r.y, fmax(120, r.x + r.w - x - 8), ROW_H };
    }
    if (c->view == UI_VIEW_LIST) {
        double x = r.x + 4 + row_icon(c) + 4;
        return (ui_rect){ x - 3, r.y, fmax(80, r.x + r.w - x - 20), ROW_H };
    }
    return (ui_rect){ r.x + 2, r.y + ICON + 6, r.w - 4, ROW_H + 2 };
}

/* Damage content (content coordinates). */
static void damage_content(ui_container *c, ui_rect r)
{
    if (c->layer) { ui_layer_damage(c->layer, r); return; }
    ui_rect l = list_rect(c);
    r.y += l.y - c->scroll;
    /* Only the list's part: a cell half scrolled out must not damage the
     * title bar above it. */
    double x0 = fmax(r.x, l.x), y0 = fmax(r.y, l.y), x1 = fmin(r.x + r.w, l.x + l.w), y1 = fmin(r.y + r.h, l.y + l.h);
    if (x1 > x0 && y1 > y0) ui_surface_damage(c->s, (ui_rect){ x0, y0, x1 - x0, y1 - y0 });
}

static size_t item_at(ui_container *c, double x, double y)
{
    ui_rect l = list_rect(c);
    if (!ui_rect_has(l, x, y)) return SIZE_MAX;
    double cy = y - l.y + c->scroll;
    if (c->view != UI_VIEW_ICON) {
        size_t i = (size_t)(cy / ROW_H);
        return i < c->count ? i : SIZE_MAX;
    }
    if (free_icons(c)) {
        /* The topmost (last drawn) item whose icon or label is under the point. */
        double lx = x - l.x - 4 + c->hscroll, ly = cy - 4;
        double up = c->whole_titles ? LABEL_MAX * LABEL_H : 0;   /* (a cell reaching down from above) */
        double wide = fmax(CELL_W, 4.0 * iset(c)->large);   /* (the widest a free cell is) */
        size_t found[64], n = c->src->items_in(c->ctx, (ui_rect){ lx - wide, ly - CELL_H - up, 2 * wide, 2 * CELL_H + up }, found, 64);
        size_t hit = SIZE_MAX;
        for (size_t k = 0; k < n; k++) {
            double ix, iy;
            c->src->item_pos(c->ctx, found[k], &ix, &iy);
            double ox = lx - ix, oy = ly - iy;
            if (ox >= 8 && ox <= cell_w(c, found[k]) - 8 && oy >= 0 && oy <= cell_h(c, found[k]) - 8 && (hit == SIZE_MAX || found[k] > hit)) hit = found[k];
        }
        return hit < c->count ? hit : SIZE_MAX;
    }
    double cx = x - l.x - 4;
    cy -= 4;
    if (cx < 0 || cy < 0) return SIZE_MAX;
    size_t col = (size_t)(cx / CELL_W), row = (size_t)(cy / CELL_H);
    if (col >= cols(c)) return SIZE_MAX;
    /* Only the icon and its label count, not the empty part of the cell. */
    double ox = cx - (double)col * CELL_W, oy = cy - (double)row * CELL_H;
    if (ox < 8 || ox > CELL_W - 8 || oy > CELL_H - 8) return SIZE_MAX;
    size_t i = row * cols(c) + col;
    return i < c->count ? i : SIZE_MAX;
}

static void visible_range(ui_container *c, size_t *first, size_t *last)
{
    ui_rect l = list_rect(c);
    size_t k = cols(c);
    size_t r0 = (size_t)(c->scroll / line_h(c)), r1 = (size_t)((c->scroll + l.h) / line_h(c));
    *first = r0 * k;
    *last = (r1 + 1) * k;
    if (*last > c->count) *last = c->count ? c->count - 1 : 0;
}

static void report_visible(ui_container *c)
{
    if (!c->count || !c->src->visible) return;
    if (free_icons(c)) {
        ui_rect l = list_rect(c);
        size_t found[4096], n = c->src->items_in(c->ctx, (ui_rect){ c->hscroll - 4, c->scroll - 4, l.w, l.h }, found, 4096);
        for (size_t k = 0; k < n; k++) c->src->visible(c->ctx, found[k], found[k]);   /* the source groups them by page */
        c->vis_first = c->vis_last = SIZE_MAX;
        return;
    }
    size_t f, l;
    visible_range(c, &f, &l);
    if (f == c->vis_first && l == c->vis_last) return;
    c->vis_first = f;
    c->vis_last = l;
    c->src->visible(c->ctx, f, l);
}

/* ------------------------------------------------------------- selection */

static bool sel_get(ui_container *c, size_t i) { return i / 8 < c->selcap && (c->sel[i / 8] >> (i % 8)) & 1; }

static void sel_set(ui_container *c, size_t i, bool on)
{
    if (i / 8 >= c->selcap) {
        if (!on) return;
        size_t n = c->selcap ? c->selcap : 1024;
        while (n <= i / 8) n *= 2;
        c->sel = realloc(c->sel, n);
        memset(c->sel + c->selcap, 0, n - c->selcap);
        c->selcap = n;
    }
    bool was = sel_get(c, i);
    if (was == on) return;
    if (on) { c->sel[i / 8] |= (uint8_t)(1u << (i % 8)); c->nsel++; }
    else { c->sel[i / 8] &= (uint8_t)~(1u << (i % 8)); c->nsel--; }
}

/* The box over the list (a floating search field): where it is in content
 * coordinates, with the list scrolled to `scroll`. */
static ui_rect over_crect(ui_container *c, double scroll)
{
    ui_rect l = list_rect(c);
    return (ui_rect){ c->over.x, c->over.y - l.y + scroll, c->over.w, c->over.h };
}

static void damage_item(ui_container *c, size_t i)
{
    ui_rect r = item_crect(c, i);
    if (c->view == UI_VIEW_ICON) r.h += LABEL_MAX * LABEL_H;   /* a whole title reaches below the cell */
    if (ui_rect_meets(r, window_crect(c))) damage_content(c, r);
}

static void damage_list(ui_container *c) { damage_content(c, window_crect(c)); }

static void sel_clear(ui_container *c)
{
    if (!c->nsel) return;
    memset(c->sel, 0, c->selcap);
    c->nsel = 0;
    damage_list(c);
}

static void sel_range(ui_container *c, size_t a, size_t b, bool on)
{
    if (a > b) { size_t t = a; a = b; b = t; }
    for (size_t i = a; i <= b && i < c->count; i++) sel_set(c, i, on);
    damage_list(c);
}

size_t ui_container_selected_count(ui_container *c) { return c->nsel; }
bool ui_container_is_selected(ui_container *c, size_t i) { return sel_get(c, i); }

/* -------------------------------------------------------------- scrolling */

static void damage_sb(ui_container *c) { ui_surface_damage(c->s, sb_rect(c)); }

static void scroll_to(ui_container *c, double y)
{
    double m = max_scroll(c);
    y = floor(y < 0 ? 0 : y > m ? m : y);
    double d = y - c->scroll;
    if (d == 0) return;
    double was = c->scroll;
    c->scroll = y;
    if (c->layer) ui_layer_set_offset(c->layer, y);
    else ui_surface_scroll(c->s, list_rect(c), d);
    if (c->over.w > 0) {   /* (it stays put: drawn again where it is, and where it was moved with the rest) */
        damage_content(c, over_crect(c, y));
        damage_content(c, over_crect(c, was));
    }
    damage_sb(c);
    report_visible(c);
}

static void damage_hsb(ui_container *c) { if (has_hsb(c)) ui_surface_damage(c->s, hsb_rect(c)); }

static void hscroll_to(ui_container *c, double x)
{
    double m = max_hscroll(c);
    x = floor(x < 0 ? 0 : x > m ? m : x);
    if (x == c->hscroll) return;
    c->hscroll = x;
    /* The layer scrolls vertically only; a sideways move redraws the list. */
    if (c->layer) ui_layer_damage_all(c->layer);
    else ui_surface_damage(c->s, list_rect(c));
    damage_hsb(c);
    report_visible(c);
}

void ui_container_scroll_by(ui_container *c, double dy) { scroll_to(c, c->scroll + dy); }
void ui_container_scroll_to_fraction(ui_container *c, double f) { scroll_to(c, f * max_scroll(c)); }
double ui_container_scroll_y(ui_container *c) { return c->scroll; }

static void ensure_visible(ui_container *c, size_t i)
{
    ui_rect r = item_rect(c, i), l = list_rect(c);
    if (free_icons(c)) {
        if (r.x < l.x) hscroll_to(c, c->hscroll - (l.x - r.x) - 4);
        else if (r.x + r.w > l.x + l.w) hscroll_to(c, c->hscroll + (r.x + r.w - (l.x + l.w)) + 4);
        r = item_rect(c, i);
    }
    if (r.y < l.y) scroll_to(c, c->scroll - (l.y - r.y) - (c->view == UI_VIEW_ICON ? 4 : 0));
    else if (r.y + r.h > l.y + l.h) scroll_to(c, c->scroll + (r.y + r.h - (l.y + l.h)) + (c->view == UI_VIEW_ICON ? 4 : 0));
}

static void thumb(ui_container *c, double *y, double *h)
{
    ui_rect t = sb_rect(c);
    t.y += SB_W;
    t.h -= 2 * SB_W;
    double ch = content_h(c), vh = list_rect(c).h;
    *h = ch > vh ? fmax(20, t.h * vh / ch) : t.h;
    if (*h > t.h) *h = t.h;
    double m = max_scroll(c);
    *y = t.y + (m > 0 ? (t.h - *h) * c->scroll / m : 0);
}

/* A held arrow or trough repeats, as OS/2's do: the first step on the
 * press, more after a pause; the trough pages until the thumb reaches the
 * pointer. A click alone moves one step. */
static void rep_arm(ui_container *c, long first_ms, long every_ms)
{
    if (c->rep_fd < 0) return;
    struct itimerspec its = { .it_value = { first_ms / 1000, (first_ms % 1000) * 1000000L },
                              .it_interval = { every_ms / 1000, (every_ms % 1000) * 1000000L } };
    timerfd_settime(c->rep_fd, 0, &its, NULL);
}

static void rep_stop(ui_container *c)
{
    c->trough_down = 0;
    rep_arm(c, 0, 0);
}

/* One page toward the pointer; false once the thumb is under it. */
static bool trough_step(ui_container *c)
{
    double ty, th;
    thumb(c, &ty, &th);
    if (c->trough_down < 0 && c->trough_y < ty) ui_container_scroll_by(c, -list_rect(c).h);
    else if (c->trough_down > 0 && c->trough_y >= ty + th) ui_container_scroll_by(c, list_rect(c).h);
    else return false;
    return true;
}

static void on_rep(void *arg, int fd, short revents)
{
    (void)revents;
    ui_container *c = arg;
    uint64_t n;
    if (read(fd, &n, sizeof n) != sizeof n) return;
    if (c->arrow_down) {
        double before = c->scroll;
        ui_container_scroll_by(c, c->arrow_down * line_h(c));
        if (c->scroll == before) rep_stop(c);
    } else if (!c->trough_down || !trough_step(c)) rep_stop(c);
}

static void rep_start(ui_container *c)
{
    if (c->rep_fd < 0) {
        c->rep_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
        if (c->rep_fd < 0) return;
        ui_app_watch_fd(ui_surface_app(c->s), c->rep_fd, POLLIN, on_rep, c);
    }
    rep_arm(c, 400, 60);
}

/* ------------------------------------------------------------------ icons */

/* Simple vector icons of our own; real icons come with the icon objects. */
static void draw_icon_paths(cairo_t *cr, ui_kind k, double x, double y, double sz);
static void shadow_mark(cairo_t *cr, double x, double y, double size);

/* In-use emphasis (OS/2): diagonal hatching behind the icon of an object
 * whose window is open, or a file a program has open. */
static void in_use(cairo_t *cr, double x, double y, double size)
{
    cairo_save(cr);
    cairo_rectangle(cr, x, y, size, size);
    cairo_clip(cr);
    ui_set_color(cr, ui_scheme_now.shadow);
    double k = size >= 48 ? 2 : 1;   /* (large icons: lines twice as wide, twice as far apart) */
    cairo_set_line_width(cr, k);
    for (double d = -size; d < size; d += 4 * k) {
        cairo_move_to(cr, x + d, y + size);
        cairo_line_to(cr, x + d + size, y);
    }
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void open_folder_icon(cairo_t *cr, double x, double y, double sz)
{
    double u = sz / 32.0;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, u, u);
    cairo_set_line_width(cr, 1.2);
    /* the back, then the front flap opened downwards */
    cairo_move_to(cr, 2, 8); cairo_line_to(cr, 12, 8); cairo_line_to(cr, 15, 11); cairo_line_to(cr, 28, 11);
    cairo_line_to(cr, 28, 27); cairo_line_to(cr, 2, 27); cairo_close_path(cr);
    cairo_set_source_rgb(cr, 0.80, 0.64, 0.20); cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.45, 0.33, 0.05); cairo_stroke(cr);
    cairo_move_to(cr, 6, 15); cairo_line_to(cr, 31, 15); cairo_line_to(cr, 27, 27); cairo_line_to(cr, 2, 27); cairo_close_path(cr);
    cairo_set_source_rgb(cr, 0.97, 0.86, 0.45); cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.45, 0.33, 0.05); cairo_stroke(cr);
    cairo_restore(cr);
}

/* Rendered once per kind, size and scale, then painted as images. */
static struct { ui_kind kind; int size, scale; cairo_surface_t *img; } icon_cache[32];

static void draw_icon(cairo_t *cr, ui_kind k, double x, double y, double sz)
{
    double sx, sy;
    cairo_surface_get_device_scale(cairo_get_target(cr), &sx, &sy);
    int scale = (int)sx, size = (int)sz;
    cairo_surface_t *img = NULL;
    for (size_t i = 0; i < sizeof icon_cache / sizeof icon_cache[0] && !img; i++) {
        if (icon_cache[i].img && icon_cache[i].kind == k && icon_cache[i].size == size && icon_cache[i].scale == scale)
            img = icon_cache[i].img;
        else if (!icon_cache[i].img) {
            img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size * scale, size * scale);
            cairo_surface_set_device_scale(img, scale, scale);
            cairo_t *ic = cairo_create(img);
            draw_icon_paths(ic, k, 0, 0, sz);
            cairo_destroy(ic);
            icon_cache[i].kind = k;
            icon_cache[i].size = size;
            icon_cache[i].scale = scale;
            icon_cache[i].img = img;
        }
    }
    if (!img) { draw_icon_paths(cr, k, x, y, sz); return; }
    cairo_set_source_surface(cr, img, x, y);
    cairo_paint(cr);
}

static void draw_icon_paths(cairo_t *cr, ui_kind k, double x, double y, double sz)
{
    double u = sz / 32.0;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, u, u);
    cairo_set_line_width(cr, 1.2);
    switch (k) {
    case UI_KIND_FOLDER:
        cairo_move_to(cr, 2, 8); cairo_line_to(cr, 12, 8); cairo_line_to(cr, 15, 11); cairo_line_to(cr, 30, 11);
        cairo_line_to(cr, 30, 27); cairo_line_to(cr, 2, 27); cairo_close_path(cr);
        cairo_set_source_rgb(cr, 0.93, 0.78, 0.30); cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.45, 0.33, 0.05); cairo_stroke(cr);
        cairo_move_to(cr, 2, 14); cairo_line_to(cr, 30, 14);
        cairo_stroke(cr);
        break;
    case UI_KIND_PROGRAM:
        cairo_rectangle(cr, 3, 6, 26, 21);
        cairo_set_source_rgb(cr, 0.95, 0.95, 0.95); cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.2, 0.2, 0.2); cairo_stroke(cr);
        cairo_rectangle(cr, 3, 6, 26, 5);
        cairo_set_source_rgb(cr, 0.1, 0.2, 0.55); cairo_fill(cr);
        break;
    default:
        cairo_move_to(cr, 7, 3); cairo_line_to(cr, 20, 3); cairo_line_to(cr, 26, 9);
        cairo_line_to(cr, 26, 29); cairo_line_to(cr, 7, 29); cairo_close_path(cr);
        cairo_set_source_rgb(cr, 1, 1, 1); cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.3, 0.3, 0.3); cairo_stroke(cr);
        cairo_move_to(cr, 20, 3); cairo_line_to(cr, 20, 9); cairo_line_to(cr, 26, 9);
        cairo_stroke(cr);
        for (int l = 0; l < 4; l++) { cairo_move_to(cr, 10, 14 + l * 4); cairo_line_to(cr, 23, 14 + l * 4); }
        cairo_set_source_rgb(cr, 0.6, 0.6, 0.6); cairo_stroke(cr);
        break;
    }
    cairo_restore(cr);
}

/* ----------------------------------------------------------------- rename */

static void damage_rename(ui_container *c)
{
    if (c->rename) damage_content(c, rename_crect(c, c->rename_i));
}

static void end_rename(ui_container *c, bool apply)
{
    if (!c->rename) return;
    damage_rename(c);
    damage_item(c, c->rename_i);
    char *name = apply ? strdup(ui_entry_text(c->rename)) : NULL;
    if (name) {   /* ↵ back to a line break */
        char *w = name;
        for (const char *r = name; *r;) {
            if (!strncmp(r, "\xe2\x86\xb5", 3)) { *w++ = '\n'; r += 3; }
            else *w++ = *r++;
        }
        *w = 0;
    }
    size_t i = c->rename_i;
    ui_entry_free(c->rename);
    c->rename = NULL;
    if (name && *name && c->src->rename) c->src->rename(c->ctx, i, name);
    free(name);
}

static ui_rect rename_rect(ui_container *c);

void ui_container_begin_rename(ui_container *c, size_t i)
{
    if (i >= c->count || !c->src->rename) return;
    end_rename(c, true);
    ui_item it = { 0 };
    c->src->item(c->ctx, i, &it);
    if (!it.loaded) return;
    /* a line break in the title shows as ↵ while it is edited (Shift+Enter makes one) */
    char shown[1024];
    size_t o = 0;
    for (const char *p = it.title ? it.title : it.name; p && *p && o + 4 < sizeof shown; p++) {
        if (*p == '\n') { memcpy(shown + o, "\xe2\x86\xb5", 3); o += 3; }
        else shown[o++] = *p;
    }
    shown[o] = 0;
    c->rename = ui_entry_new(shown);
    ui_entry_set_font(c->rename, UI_FONT_REGULAR);   /* (in the icons' place, their row's size) */
    if (it.kind == UI_KIND_FOLDER) ui_entry_select_all(c->rename);
    else ui_entry_select_stem(c->rename);
    c->rename_i = i;
    ensure_visible(c, i);
    damage_rename(c);
    ui_text_input_focus(c->s, c->rename, rename_rect(c));   /* an input method can type the name */
}

bool ui_container_renaming(ui_container *c) { return c->rename != NULL; }
size_t ui_container_rename_item(ui_container *c) { return c->rename ? c->rename_i : SIZE_MAX; }

void ui_container_rename_moved(ui_container *c, size_t i)
{
    if (!c->rename) return;
    if (i >= c->count) { end_rename(c, false); return; }
    c->rename_i = i;
    damage_rename(c);
}

/* The entry's rectangle in surface coordinates, for pointer events. */
static ui_rect rename_rect(ui_container *c)
{
    ui_rect r = rename_crect(c, c->rename_i);
    r.y += list_rect(c).y - c->scroll;
    return r;
}

/* ---------------------------------------------------------------- drawing */

static const char *heads[] = { "", "Title", "Real name", "Type", "Size", "Last write" };

void ui_container_set_name_head(ui_container *c, const char *title) { c->name_head = title; }

/* The details view's column edges: x[0] the icon, x[i] where column i
 * starts (1 title, 2 real name, 3 type, 4 size, 5 last write), x[6] the
 * end; a column not shown has no width. Title and real name share what
 * the others leave (55/45), unless dragged. */
static void columns(ui_container *c, double *x)
{
    ui_rect l = list_rect(c);
    static const double def[6] = { 0, 0, 0, 80, 90, 130 };
    double w[6] = { 0 };
    bool shown[6] = { true, true, (c->col_shown & 1) != 0, (c->col_shown & 2) != 0, (c->col_shown & 4) != 0, (c->col_shown & 8) != 0 };
    double fixed = 0;
    for (int i = 3; i <= 5; i++) if (shown[i]) { w[i] = c->col_w[i] > 0 ? c->col_w[i] : def[i]; fixed += w[i]; }
    double ic = row_icon(c) + 10;   /* the icon's column */
    double left = fmax(120, l.w - ic - fixed);
    if (shown[2]) {
        bool tw = c->col_w[1] > 0, nw = c->col_w[2] > 0;
        w[1] = tw ? c->col_w[1] : nw ? fmax(60, left - c->col_w[2]) : left * 0.55;
        w[2] = nw ? c->col_w[2] : fmax(60, left - w[1]);
    } else {
        w[1] = c->col_w[1] > 0 ? c->col_w[1] : left;
    }
    x[0] = l.x + 4;
    x[1] = l.x + ic;
    for (int i = 1; i <= 5; i++) x[i + 1] = x[i] + (shown[i] ? w[i] : 0);
    if (!c->col_w[5] && shown[5]) x[6] = fmax(x[6], l.x + l.w);   /* (the last one to the edge) */
}


/* An item's icon: in use, it has the hatching behind it, and a folder is
 * drawn open (OS/2). */
static void item_icon(cairo_t *cr, const ui_item *it, double x, double y, double sz);

/* An object's icon anywhere (the Launcher, drawers): as in a folder. */
void ui_draw_item_icon(cairo_t *cr, const ui_item *it, double x, double y, double size)
{
    item_icon(cr, it, x, y, size);
    if (it->shadow) shadow_mark(cr, x, y, size);
}

/* A file-system link's mark: a green corner, bottom left. */
static void link_mark(cairo_t *cr, double x, double y, double sz)
{
    double u = sz / 32.0;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, u, u);
    cairo_move_to(cr, 1, 31); cairo_line_to(cr, 1, 21); cairo_line_to(cr, 11, 31); cairo_close_path(cr);
    cairo_set_source_rgb(cr, 0.1, 0.5, 0.1); cairo_fill(cr);
    cairo_restore(cr);
}

/* A template (OS/2): the object's icon on a pad of paper. */
static void template_pad(cairo_t *cr, double x, double y, double sz)
{
    double u = sz / 32.0;
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, u, u);
    cairo_set_line_width(cr, 1);
    for (int k = 2; k >= 0; k--) {   /* the sheets below, then the top one */
        cairo_rectangle(cr, 3.5 + k, 4.5 + k, 24, 24);
        cairo_set_source_rgb(cr, k ? 0.85 : 0.98, k ? 0.85 : 0.98, k ? 0.82 : 0.94);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.35, 0.35, 0.35);
        cairo_stroke(cr);
    }
    /* the binding at the top */
    cairo_rectangle(cr, 3, 2, 25, 4);
    cairo_set_source_rgb(cr, 0.45, 0.25, 0.1);
    cairo_fill(cr);
    cairo_restore(cr);
}

static void item_icon(cairo_t *cr, const ui_item *it, double x, double y, double sz)
{
    if (it->is_template) {
        template_pad(cr, x, y, sz);
        /* the object it makes, smaller, on the top sheet */
        ui_item in = *it;
        in.is_template = false;
        item_icon(cr, &in, x + sz * 0.2, y + sz * 0.25, sz * 0.6);
        return;
    }
    if (it->in_use && (!it->open_icon || it->hatch_open)) in_use(cr, x, y, sz);
    if (it->image && cairo_surface_status(it->image) == CAIRO_STATUS_SUCCESS) {
        double iw = cairo_image_surface_get_width(it->image), ih = cairo_image_surface_get_height(it->image);
        double k = sz / (iw > ih ? iw : ih);
        cairo_save(cr);
        cairo_translate(cr, x + (sz - iw * k) / 2, y + (sz - ih * k) / 2);
        cairo_scale(cr, k, k);
        cairo_set_source_surface(cr, it->image, 0, 0);
        cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
        cairo_paint(cr);
        cairo_restore(cr);
    } else if (it->in_use && it->kind == UI_KIND_FOLDER) open_folder_icon(cr, x, y, sz);
    else draw_icon(cr, it->kind == UI_KIND_LINK ? UI_KIND_FILE : it->kind, x, y, sz);
    if (it->link || it->kind == UI_KIND_LINK) link_mark(cr, x, y, sz);
}

static void draw_details_row(ui_container *c, cairo_t *cr, size_t i, ui_rect r, double *x)
{
    const ui_scheme *k = &ui_scheme_now;
    bool sel = sel_get(c, i);
    ui_fill(cr, r, sel ? k->selection : (i % 2 ? k->alt_row : k->client_bg));
    ui_item it = { 0 };
    c->src->item(c->ctx, i, &it);
    double base = r.y + (ROW_H + ui_font_ascent(c->font)) / 2 - 1;
    if (!it.loaded) {
        ui_fill(cr, (ui_rect){ x[1], r.y + 6, 140, 8 }, k->placeholder);
    } else {
        double is = row_icon(c), iy = r.y + floor((ROW_H - is) / 2);
        item_icon(cr, &it, x[0], iy, is);
        if (it.shadow) shadow_mark(cr, x[0], iy, is);
        ui_set_color(cr, sel ? k->selection_text : it.shadow ? k->shadow_text : k->text);
        char one[512];   /* a title's line breaks: spaces on one line */
        snprintf(one, sizeof one, "%s", it.title ? it.title : "");
        for (char *q = one; *q; q++) if (*q == '\n') *q = ' ';
        ui_text_draw(cr, c->font, x[1], base, one, x[2] - x[1] - 6);
        ui_set_color(cr, sel ? k->selection_text : k->text);
        const char *nm = it.name ? it.name : "";
        if (x[3] - x[2] > 4 && nm[0] != '\x01') ui_text_draw(cr, c->font, x[2], base, nm, x[3] - x[2] - 6);
        if (x[4] - x[3] > 4) {   /* its type: Folder, Program, or its file's extension */
            char ty[40];
            const char *dot = strrchr(nm, '.');
            if (it.shadow) snprintf(ty, sizeof ty, "Shadow");
            else if (it.kind == UI_KIND_FOLDER) snprintf(ty, sizeof ty, "Folder");
            else if (it.kind == UI_KIND_PROGRAM) snprintf(ty, sizeof ty, "Program");
            else if (nm[0] == '\x01') snprintf(ty, sizeof ty, "Object");
            else if (dot && dot != nm && dot[1]) {
                snprintf(ty, sizeof ty, "%s", dot + 1);
                for (char *q = ty; *q; q++) if (*q >= 'a' && *q <= 'z') *q = (char)(*q - 32);
            } else snprintf(ty, sizeof ty, "File");
            ui_text_draw(cr, c->font, x[3], base, ty, x[4] - x[3] - 6);
        }
        if (it.detailed) {
            char sz[32], dt[32];
            if (it.kind == UI_KIND_FOLDER || it.shadow) sz[0] = 0;
            else snprintf(sz, sizeof sz, "%lld", (long long)it.size);
            time_t t = (time_t)it.mtime;
            struct tm tm;
            localtime_r(&t, &tm);
            if (it.mtime) strftime(dt, sizeof dt, "%Y-%m-%d %H:%M", &tm);
            else dt[0] = 0;   /* (none known: an object with no file) */
            double w = ui_text_width(c->font, sz);
            if (x[5] - x[4] > 4) ui_text_draw(cr, c->font, x[5] - 10 - w, base, sz, 0);   /* sizes align right */
            if (x[6] - x[5] > 4) ui_text_draw(cr, c->font, x[5], base, dt, x[6] - x[5] - 4);
        } else {
            if (x[5] - x[4] > 4) ui_fill(cr, (ui_rect){ x[5] - 60, r.y + 6, 50, 8 }, k->placeholder);
            if (x[6] - x[5] > 4) ui_fill(cr, (ui_rect){ x[5], r.y + 6, 100, 8 }, k->placeholder);
        }
    }
    if (c->focused && c->has_cursor && c->cursor == i) {
        ui_set_color(cr, sel ? k->selection_text : k->cursor);
        cairo_set_line_width(cr, 1);
        double dash = 1;
        cairo_set_dash(cr, &dash, 1, 0);
        cairo_rectangle(cr, r.x + 1.5, r.y + 0.5, r.w - 3, r.h - 1);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
}

/* A tree row: joining lines, the expander (+/-), a small icon, the title. */
static void draw_tree_row(ui_container *c, cairo_t *cr, size_t i, ui_rect r)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_item it = { 0 };
    c->src->item(c->ctx, i, &it);
    bool sel = sel_get(c, i);
    double x0 = r.x + 4, cy = floor(r.y + ROW_H / 2) + 0.5;
    if (!it.loaded) {
        ui_fill(cr, (ui_rect){ x0 + 30, r.y + 6, 120, 8 }, k->placeholder);
        return;
    }
    /* Lines: a vertical for each open ancestor level, then this item's
     * branch (dotted, as in OS/2). */
    ui_set_color(cr, k->shadow);
    double dash = 1;
    cairo_set_dash(cr, &dash, 1, 0);
    cairo_set_line_width(cr, 1);
    for (int d = 0; d < it.depth; d++) {
        double lx = floor(x0 + d * INDENT + INDENT / 2) + 0.5;
        if (d == it.depth - 1) {
            cairo_move_to(cr, lx, r.y);
            cairo_line_to(cr, lx, it.last_child ? cy : r.y + r.h);
            cairo_move_to(cr, lx, cy);
            cairo_line_to(cr, lx + INDENT / 2 + 2, cy);
        } else if (it.open_levels & (1u << (d + 1))) {
            cairo_move_to(cr, lx, r.y);
            cairo_line_to(cr, lx, r.y + r.h);
        }
    }
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    double ex = x0 + it.depth * INDENT;
    if (it.expandable) {
        ui_rect b = { floor(ex + INDENT / 2 - 5), floor(cy - 5), 10, 10 };
        ui_fill(cr, b, k->client_bg);
        ui_set_color(cr, k->shadow);
        cairo_rectangle(cr, b.x + 0.5, b.y + 0.5, b.w - 1, b.h - 1);
        cairo_stroke(cr);
        ui_set_color(cr, k->text);
        cairo_move_to(cr, b.x + 2, cy);
        cairo_line_to(cr, b.x + b.w - 2, cy);
        if (!it.expanded) {
            cairo_move_to(cr, b.x + b.w / 2, b.y + 2);
            cairo_line_to(cr, b.x + b.w / 2, b.y + b.h - 2);
        }
        cairo_stroke(cr);
    }
    double ix = ex + INDENT;
    double is = row_icon(c);
    item_icon(cr, &it, ix, r.y + floor((ROW_H - is) / 2), is);
    const char *t = it.title ? it.title : "";
    double tx = ix + is + 4, tw = ui_text_width(c->font, t), maxw = r.x + r.w - tx - 4;
    if (tw > maxw) tw = maxw;
    if (sel) ui_fill(cr, (ui_rect){ tx - 2, r.y + 1, tw + 4, ROW_H - 2 }, k->selection);
    ui_set_color(cr, sel ? k->selection_text : c->has_title_color ? c->title_color : k->text);
    ui_text_draw(cr, c->font, tx, r.y + (ROW_H + ui_font_ascent(c->font)) / 2 - 1, t, maxw);
    if (c->focused && c->has_cursor && c->cursor == i) {
        ui_set_color(cr, sel ? k->selection_text : k->cursor);
        cairo_set_dash(cr, &dash, 1, 0);
        cairo_rectangle(cr, tx - 2.5, r.y + 1.5, tw + 5, ROW_H - 3);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
}

/* A List view's row (a Column view's column): the icon, the title, and
 * for a folder an arrow at the right (it opens in the next column). The
 * selection fills the row (the column's choice). */
static void draw_list_row(ui_container *c, cairo_t *cr, size_t i, ui_rect r)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_item it = { 0 };
    c->src->item(c->ctx, i, &it);
    bool sel = sel_get(c, i);
    if (!it.loaded) {
        ui_fill(cr, (ui_rect){ r.x + 30, r.y + 6, 120, 8 }, k->placeholder);
        return;
    }
    if (sel) ui_fill(cr, (ui_rect){ r.x + 1, r.y + 1, r.w - 2, ROW_H - 2 }, c->focused ? k->selection : k->shadow);
    double is = row_icon(c), ix = r.x + 4;
    item_icon(cr, &it, ix, r.y + floor((ROW_H - is) / 2), is);
    const char *t = it.title ? it.title : "";
    bool folder = it.kind == UI_KIND_FOLDER;
    double tx = ix + is + 4, maxw = r.x + r.w - tx - (folder ? 18 : 4);
    ui_set_color(cr, sel ? k->selection_text : c->has_title_color ? c->title_color : k->text);
    ui_text_draw(cr, c->font, tx, r.y + (ROW_H + ui_font_ascent(c->font)) / 2 - 1, t, maxw);
    if (folder) {   /* the arrow: it opens in the next column */
        double ax = r.x + r.w - 10, ay = r.y + ROW_H / 2;
        cairo_move_to(cr, ax - 3, ay - 4);
        cairo_line_to(cr, ax + 2, ay);
        cairo_line_to(cr, ax - 3, ay + 4);
        cairo_close_path(cr);
        cairo_fill(cr);
    }
    if (c->focused && c->has_cursor && c->cursor == i) {
        double dash = 1;
        ui_set_color(cr, sel ? k->selection_text : k->cursor);
        cairo_set_dash(cr, &dash, 1, 0);
        cairo_rectangle(cr, r.x + 1.5, r.y + 1.5, r.w - 3, ROW_H - 3);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
}

/* Where item i's expander is (surface coordinates), for clicks. */
static bool on_expander(ui_container *c, size_t i, double x)
{
    if (c->view != UI_VIEW_TREE) return false;
    ui_item it = { 0 };
    c->src->item(c->ctx, i, &it);
    if (!it.expandable) return false;
    double ex = list_rect(c).x + 4 + it.depth * INDENT;
    return x >= ex && x < ex + INDENT;
}

/* The mark on a shadow's icon: a small arrow in the corner. */
static void shadow_mark(cairo_t *cr, double x, double y, double size)
{
    double u = size / 32.0;
    cairo_save(cr);
    cairo_translate(cr, x, y + size - 12 * u);
    cairo_scale(cr, u, u);
    cairo_rectangle(cr, 0, 0, 12, 12);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.3, 0.3, 0.3);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    cairo_move_to(cr, 3, 9);
    cairo_line_to(cr, 9, 3);
    cairo_move_to(cr, 5, 3);
    cairo_line_to(cr, 9, 3);
    cairo_line_to(cr, 9, 7);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);
    cairo_restore(cr);
}

/* An icon's title in lines of at most maxw: broken at line breaks (a
 * title may have them, as on OS/2), between words, and within a word too
 * long for a line. At most maxl lines; past them the rest goes on the last
 * (drawn cut, with an ellipsis). Returns the number of lines; *all: the
 * whole title fit. */
static int wrap_title(ui_font font, const char *t, double maxw, char out[][256], int maxl, bool *all)
{
    int n = 0;
    *all = true;
    const char *p = t;
    while (*p && n < maxl) {
        while (*p == ' ') p++;   /* a line starts at a word */
        char line[256];
        size_t ll = 0;
        line[0] = 0;
        /* words while they fit */
        while (*p && *p != '\n') {
            const char *w = p;
            while (*w == ' ') w++;
            const char *we = w;
            while (*we && *we != ' ' && *we != '\n') we++;
            char trial[256];
            snprintf(trial, sizeof trial, "%s%.*s", line, (int)(we - p), p);
            if (ui_text_width(font, trial) <= maxw) {
                snprintf(line, sizeof line, "%s", trial);
                ll = strlen(line);
                p = we;
                continue;
            }
            if (ll) break;   /* the word starts the next line */
            /* a word longer than a line: as many characters as fit */
            const char *q = p;
            while (q < we) {
                size_t cl = 1;
                while ((q[cl] & 0xc0) == 0x80) cl++;
                char t2[256];
                snprintf(t2, sizeof t2, "%.*s", (int)(q + cl - p), p);
                if (q > p && ui_text_width(font, t2) > maxw) break;
                q += cl;
            }
            snprintf(line, sizeof line, "%.*s", (int)(q - p), p);
            ll = strlen(line);
            p = q;
            break;
        }
        if (n == maxl - 1 && *p && !(*p == '\n' && !p[1])) {
            /* the last line allowed: the rest with it (cut when drawn) */
            *all = false;
            char rest[256];
            snprintf(rest, sizeof rest, "%s%s", line, p);
            for (char *x = rest; *x; x++) if (*x == '\n') *x = ' ';
            snprintf(out[n++], 256, "%s", rest);
            return n;
        }
        snprintf(out[n++], 256, "%s", line);
        if (*p == '\n') p++;
    }
    if (*p) *all = false;
    return n ? n : (snprintf(out[0], 256, "%s", ""), 1);
}

/* Whether item i shows its whole title over its neighbours (selected,
 * and longer than two lines). */
static bool label_expanded(ui_container *c, size_t i, const ui_item *it)
{
    if (c->view != UI_VIEW_ICON || !it->loaded || !it->title) return false;
    if (c->whole_titles && free_icons(c)) return false;   /* (all drawn whole) */
    if (!sel_get(c, i)) return false;
    char lines[2][256];
    bool all;
    wrap_title(c->font, it->title, cell_w(c, i) - ui_icon_gap(iset(c)), lines, 2, &all);
    return !all;
}

static void draw_label(ui_container *c, cairo_t *cr, size_t i, const ui_item *it, ui_rect r, bool full)
{
    const ui_scheme *k = &ui_scheme_now;
    char lines[LABEL_MAX][256];
    bool all;
    double maxw = r.w - ui_icon_gap(iset(c));
    int n = wrap_title(c->font, it->title ? it->title : "", maxw, lines, full ? LABEL_MAX : 2, &all);
    double tw = 0;
    for (int l = 0; l < n; l++) tw = fmax(tw, fmin(maxw, ui_text_width(c->font, lines[l])));
    double ty = r.y + ICON + 8, h = n * LABEL_H + 4;
    double bx = r.x + (r.w - tw) / 2 - 2;
    bool sel = sel_get(c, i);
    if (sel) ui_fill(cr, (ui_rect){ bx, ty, tw + 4, h }, k->selection);
    else if (full && !(c->whole_titles && free_icons(c))) {   /* over its neighbours: on a ground of its own */
        if (c->backdrop || c->bg_picture) { cairo_set_source_rgba(cr, 0, 0, 0, 0.55); cairo_rectangle(cr, bx, ty, tw + 4, h); cairo_fill(cr); }
        else ui_fill(cr, (ui_rect){ bx, ty, tw + 4, h }, k->client_bg);
    }
    for (int l = 0; l < n; l++) {
        double lw = fmin(maxw, ui_text_width(c->font, lines[l]));
        double tx = r.x + (r.w - lw) / 2, by = ty + 2 + l * LABEL_H + (LABEL_H + ui_font_ascent(c->font)) / 2 - 2;
        if ((c->backdrop || c->bg_picture) && !sel) {
            /* on a picture: light text with a dark shadow reads on anything */
            cairo_set_source_rgba(cr, 0, 0, 0, 0.75);
            ui_text_draw(cr, c->font, tx + 1, by + 1, lines[l], maxw);
            ui_set_color(cr, it->shadow ? k->desktop_shadow_title : c->has_title_color ? c->title_color : k->desktop_title);
        } else {
            ui_set_color(cr, sel ? k->selection_text : it->shadow ? k->shadow_text : c->has_title_color ? c->title_color : k->text);
        }
        ui_text_draw(cr, c->font, tx, by, lines[l], maxw);
    }
    if (c->focused && c->has_cursor && c->cursor == i) {
        ui_set_color(cr, sel ? k->selection_text : k->cursor);
        double dash = 1;
        cairo_set_dash(cr, &dash, 1, 0);
        cairo_set_line_width(cr, 1);
        cairo_rectangle(cr, bx - 0.5, ty + 0.5, tw + 5, h - 1);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
}

static void draw_icon_cell(ui_container *c, cairo_t *cr, size_t i, ui_rect r)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_item it = { 0 };
    c->src->item(c->ctx, i, &it);
    double ix = r.x + (r.w - ICON) / 2, iy = r.y + 4;
    if (!it.loaded) {
        ui_fill(cr, (ui_rect){ ix + 4, iy + 4, ICON - 8, ICON - 8 }, k->placeholder);
        ui_fill(cr, (ui_rect){ r.x + 20, r.y + ICON + 12, r.w - 40, 8 }, k->placeholder);
        return;
    }
    item_icon(cr, &it, ix, iy, ICON);
    if (it.shadow) shadow_mark(cr, ix, iy, ICON);
    /* the whole title of a selected one is drawn last, over the others */
    if (!label_expanded(c, i, &it)) draw_label(c, cr, i, &it, r, c->whole_titles && free_icons(c));
}

double ui_icon_cell_height_set(ui_font font, const ui_icon_set *set, const char *title)
{
    return ui_icon_cell_height_w(font, set, title, set->cell_w);
}

double ui_icon_cell_width(ui_font font, const ui_icon_set *set, const char *title)
{
    /* as wide as its widest line and the gap, between one and a half icons
     * and four icons and the gap (at least half an icon between two items,
     * their titles too: the owner's, 2026-11-26) */
    double g = ui_icon_gap(set), lo = fmax(set->large + 16, ceil(set->large + g)), hi = 4.0 * set->large + g, w = 0;
    const char *p = title ? title : "";
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char line[512];
        snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line ? n : sizeof line - 1), p);
        w = fmax(w, ui_text_width(font, line));
        p += n;
        if (*p == '\n') p++;
    }
    return fmin(hi, fmax(lo, ceil(w) + 4 + g));
}

double ui_icon_cell_height_w(ui_font font, const ui_icon_set *set, const char *title, double width)
{
    char lines[LABEL_MAX][256];
    bool all;
    int n = wrap_title(font, title ? title : "", width - ui_icon_gap(set), lines, LABEL_MAX, &all);
    double lh = ui_font_is_interface(font) ? 16 : fmax(16, ceil(ui_font_line_h(font)));
    double h = set->large + 8 + n * lh + fmax(8, ui_icon_gap(set) / 2);   /* (down: a quarter icon below its title) */
    return h > set->cell_h ? h : set->cell_h;
}

/* (0.12) In the free layout: as tall as the title's lines need (maxl of
 * them at most), a one-line title's cell a line shorter than a cell of the
 * grid, which keeps room for two. */
double ui_icon_cell_height_free(ui_font font, const ui_icon_set *set, const char *title, double width, int maxl)
{
    char lines[LABEL_MAX][256];
    bool all;
    int n = wrap_title(font, title ? title : "", width - ui_icon_gap(set), lines, maxl < 1 ? 1 : maxl > LABEL_MAX ? LABEL_MAX : maxl, &all);
    double lh = ui_font_is_interface(font) ? 16 : fmax(16, ceil(ui_font_line_h(font)));
    return set->large + 8 + (n < 1 ? 1 : n) * lh + fmax(8, ui_icon_gap(set) / 2);
}

double ui_icon_cell_height_font(ui_font font, const char *title) { return ui_icon_cell_height_set(font, ui_icons(), title); }
double ui_icon_cell_height(const char *title) { return ui_icon_cell_height_font(UI_FONT_REGULAR, title); }

void ui_container_set_icon_set(ui_container *c, const ui_icon_set *set)
{
    bool own = set != NULL;
    if (own == c->own_set && (!own || !memcmp(set, &c->set, sizeof *set))) return;
    c->own_set = own;
    if (own) c->set = *set;
    ui_container_layout_changed(c);
}

const ui_icon_set *ui_container_icon_set(ui_container *c) { return iset(c); }

/* The sets (the owner's, v0.4-design 3); a cell holds the icon, two
 * lines of title below and room round them. */
/* The space kept between two items side by side (icons with their
 * titles: Programs' long ones stood too close): half an icon (the
 * owner's, 2026-11-26), at least 8; a title wraps in its cell less this.
 * Down, below a title, half of it. */
double ui_icon_gap(const ui_icon_set *set) { return fmax(8, ceil(set->large / 2.0)); }

ui_icon_set ui_icon_set_of(ui_icon_size which)
{
    static const int sz[3][3] = { { 32, 16, 16 }, { 64, 32, 16 }, { 96, 48, 24 } };
    int w = which >= UI_ICONS_SMALL && which <= UI_ICONS_LARGE ? (int)which : UI_ICONS_DEFAULT;
    int l = sz[w][0];
    double g = fmax(8, ceil(l / 2.0));   /* (ui_icon_gap) */
    return (ui_icon_set){ l, sz[w][1], sz[w][2], fmax(100, ceil(1.75 * l)), l + 40 + fmax(8, g / 2) };
}

ui_icon_size ui_icon_size_named(const char *name)
{
    if (name && !strcasecmp(name, "Small")) return UI_ICONS_SMALL;
    if (name && !strcasecmp(name, "Large")) return UI_ICONS_LARGE;
    return UI_ICONS_DEFAULT;
}

static ui_icon_set icons_now;
static bool icons_set_once;

const ui_icon_set *ui_icons(void)
{
    if (!icons_set_once) { icons_now = ui_icon_set_of(UI_ICONS_DEFAULT); icons_set_once = true; }
    return &icons_now;
}

void ui_set_icons(ui_icon_size which)
{
    icons_now = ui_icon_set_of(which);
    icons_set_once = true;
}

void ui_container_set_font(ui_container *c, ui_font f)
{
    if (c->font == f) return;
    c->font = f;
    damage_list(c);
}

void ui_container_set_title_color(ui_container *c, const ui_color *col)
{
    bool on = col != NULL;
    if (on == c->has_title_color && (!on || !memcmp(col, &c->title_color, sizeof *col))) return;
    c->has_title_color = on;
    if (on) c->title_color = *col;
    damage_list(c);
}

void ui_container_set_whole_titles(ui_container *c, bool on)
{
    if (c->whole_titles == on) return;
    c->whole_titles = on;
    damage_list(c);
}

/* After the cells: the whole titles of those selected (or the
 * keyboard's) that do not fit in two lines, over their neighbours. */
static void draw_expanded_labels(ui_container *c, cairo_t *cr, const size_t *items, size_t n, ui_rect clip)
{
    for (size_t k = 0; k < n; k++) {
        size_t i = items[k];
        if (i >= c->count) continue;
        ui_item it = { 0 };
        c->src->item(c->ctx, i, &it);
        if (!label_expanded(c, i, &it)) continue;
        ui_rect r = item_crect(c, i);
        if (!ui_rect_meets((ui_rect){ r.x, r.y, r.w, r.h + LABEL_MAX * LABEL_H }, clip)) continue;
        draw_label(c, cr, i, &it, r, true);
    }
}

static void draw_scrollbar(ui_container *c, cairo_t *cr)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_rect sb = sb_rect(c);
    ui_fill(cr, sb, k->shadow);
    ui_fill(cr, (ui_rect){ sb.x + 1, sb.y + 1, sb.w - 2, sb.h - 2 }, (ui_color){ k->face.r * 0.85, k->face.g * 0.85, k->face.b * 0.85, 1 });
    for (int a = 0; a < 2; a++) {
        ui_rect b = { sb.x, a ? sb.y + sb.h - SB_W : sb.y, SB_W, SB_W };
        bool down = c->arrow_down == (a ? 1 : -1);
        ui_fill(cr, b, k->face);
        ui_bevel(cr, b, !down);
        ui_set_color(cr, k->text);
        double cx = b.x + SB_W / 2 + (down ? 1 : 0), cy = b.y + SB_W / 2 + (down ? 1 : 0);
        if (a) { cairo_move_to(cr, cx - 4, cy - 2); cairo_line_to(cr, cx + 4, cy - 2); cairo_line_to(cr, cx, cy + 2); }
        else { cairo_move_to(cr, cx - 4, cy + 2); cairo_line_to(cr, cx + 4, cy + 2); cairo_line_to(cr, cx, cy - 2); }
        cairo_close_path(cr);
        cairo_fill(cr);
    }
    double ty, th;
    thumb(c, &ty, &th);
    ui_rect t = { sb.x, ty, SB_W, th };
    ui_fill(cr, t, k->face);
    ui_bevel(cr, t, true);
}

/* Rows, band and cursor that meet `clip`, in content coordinates. */
/* Dotted, black and white by turns: it shows on any scheme or picture. */
/* A menu's source (0.9 step 6, the owner's B): the selection colour's edge, lightly filled. */
static void emph_rect(cairo_t *cr, ui_rect r) { ui_draw_marquee(cr, r, 0.12); }

static void draw_content(ui_container *c, cairo_t *cr, ui_rect clip)
{
    const ui_scheme *k = &ui_scheme_now;
    double x[7];
    columns(c, x);
    if (c->backdrop) c->backdrop(c->backdrop_ctx, cr, clip);
    else if (c->background) c->background(c->background_ctx, cr, clip);
    else ui_fill(cr, clip, k->client_bg);
    double lh = line_h(c), off = c->view == UI_VIEW_ICON ? 4 : 0;
    double r0 = floor((clip.y - off) / lh), r1 = floor((clip.y + clip.h - off) / lh);
    size_t kcols = cols(c);
    if (free_icons(c)) {
        ui_rect l = list_rect(c);
        /* (grown upward: a whole title reaches down from an icon above) */
        ui_rect q = { clip.x - l.x - 4 + c->hscroll, clip.y - 4 - LABEL_MAX * LABEL_H, clip.w, clip.h + LABEL_MAX * LABEL_H };
        size_t found[8192], n = c->src->items_in(c->ctx, q, found, 8192);
        /* In index order, so overlapping icons stack the same way each time. */
        for (size_t a = 1; a < n; a++)
            for (size_t b = a; b > 0 && found[b - 1] > found[b]; b--) { size_t t = found[b]; found[b] = found[b - 1]; found[b - 1] = t; }
        for (size_t k = 0; k < n; k++)
            if (found[k] < c->count && ui_rect_meets(item_crect(c, found[k]), clip)) draw_icon_cell(c, cr, found[k], item_crect(c, found[k]));
        /* (titles reaching down from items above the clip are in found:
         * items_in is asked with the clip grown upward) */
        draw_expanded_labels(c, cr, found, n, clip);
        r0 = 1;
        r1 = 0;   /* nothing for the grid loop below */
    }
    size_t shown[1024], nshown = 0;
    /* titles from rows above (whole rows: a fraction would stop the loop
     * a row short, leaving the strip's last row undrawn) */
    if (c->view == UI_VIEW_ICON && r0 <= r1) r0 = floor(r0 - LABEL_MAX * LABEL_H / lh - 1);
    for (double row = r0 < 0 ? 0 : r0; row <= r1; row++) {
        for (size_t col = 0; col < kcols; col++) {
            size_t i = (size_t)row * kcols + col;
            if (i >= c->count) break;
            ui_rect r = item_crect(c, i);
            if (!ui_rect_meets(r, clip)) continue;
            if (c->view == UI_VIEW_ICON && nshown < 1024) shown[nshown++] = i;
            if (!ui_rect_meets(r, clip)) continue;
            if (c->view == UI_VIEW_DETAILS) draw_details_row(c, cr, i, r, x);
            else if (c->view == UI_VIEW_TREE) draw_tree_row(c, cr, i, r);
            else if (c->view == UI_VIEW_LIST) draw_list_row(c, cr, i, r);
            else draw_icon_cell(c, cr, i, r);
        }
    }
    if (nshown) draw_expanded_labels(c, cr, shown, nshown, clip);
    if (c->rename && c->rename_i < c->count) {
        ui_rect er = rename_crect(c, c->rename_i);
        if (ui_rect_meets(er, clip)) ui_entry_draw(c->rename, cr, er, true);
    }
    if (c->drop_i < c->count) {
        ui_rect r = item_crect(c, c->drop_i);
        if (ui_rect_meets(r, clip)) {
            ui_set_color(cr, k->text);
            cairo_set_line_width(cr, 2);
            cairo_rectangle(cr, r.x + 2, r.y + 1, r.w - 4, r.h - 2);
            cairo_stroke(cr);
        }
    }
    if (c->over.w > 0 && c->over_draw) {
        ui_rect o = over_crect(c, c->scroll);
        if (ui_rect_meets(o, clip)) {
            cairo_save(cr);
            ui_rect l = list_rect(c);
            cairo_translate(cr, 0, c->scroll - l.y);   /* (it draws in window coordinates) */
            c->over_draw(c->over_ctx, cr, c->over);
            cairo_restore(cr);
        }
    }
    if (c->emph == 2) {
        ui_rect w = window_crect(c);
        ui_draw_marquee(cr, (ui_rect){ w.x + 2, w.y + 2, w.w - 4, w.h - 4 }, 0);   /* (the whole view: its edge only) */
    } else if (c->emph == 1 && c->emph_i < c->count) {
        /* the icon clicked, and the selection when it is part of it (the
         * menu is for all of them) */
        bool all = sel_get(c, c->emph_i);
        for (size_t i = 0; i < c->count; i++) {
            if (i != c->emph_i && !(all && sel_get(c, i))) continue;
            ui_rect r = item_crect(c, i);
            if (ui_rect_meets(r, clip)) emph_rect(cr, (ui_rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 });
            if (!all) break;
        }
    }
    if (c->band) {
        double bx = fmin(c->bx0, c->bx1), by = fmin(c->by0, c->by1);
        double bw = fabs(c->bx1 - c->bx0), bh = fabs(c->by1 - c->by0);
        ui_draw_marquee(cr, (ui_rect){ bx, by, bw + 1, bh + 1 }, 0.18);   /* (0.9 step 6, the owner's B) */
    }
}

static void layer_draw(void *ctx, cairo_t *cr, ui_rect clip) { draw_content(ctx, cr, clip); }

void ui_container_draw(ui_container *c, cairo_t *cr, ui_rect clip)
{
    const ui_scheme *k = &ui_scheme_now;
    double x[7];
    columns(c, x);
    ui_rect h = head_rect(c);
    if (h.h && ui_rect_meets(clip, h)) {
        ui_fill(cr, h, k->face);
        for (int i = 1; i <= 5; i++) {
            if (x[i + 1] - x[i] <= 4) continue;   /* not shown */
            ui_rect cell = { x[i] - 4, h.y, x[i + 1] - x[i], h.h };
            bool down = c->head_down == i;
            ui_bevel(cr, cell, !down);
            ui_set_color(cr, k->text);
            ui_text_draw(cr, c->sort_col == i ? UI_FONT_BOLD : UI_FONT_REGULAR, x[i] + down, h.y + (h.h + ui_text_ascent()) / 2 - 1 + down,
                         i == 2 && c->name_head ? c->name_head : heads[i], cell.w - 22);
            if (c->sort_col == i) {   /* the sort: an arrow, up ascending, down descending */
                double ax = cell.x + cell.w - 12, ay = h.y + h.h / 2;
                if (c->sort_desc) { cairo_move_to(cr, ax - 4, ay - 2); cairo_line_to(cr, ax + 4, ay - 2); cairo_line_to(cr, ax, ay + 3); }
                else { cairo_move_to(cr, ax - 4, ay + 2); cairo_line_to(cr, ax + 4, ay + 2); cairo_line_to(cr, ax, ay - 3); }
                cairo_close_path(cr);
                cairo_fill(cr);
            }
        }
    }
    ui_rect l = list_rect(c);
    if (!c->layer && ui_rect_meets(clip, l)) {
        /* No layer (the compositor lacks it): rows drawn on the surface. */
        cairo_save(cr);
        cairo_rectangle(cr, l.x, l.y, l.w, l.h);
        cairo_clip(cr);
        cairo_translate(cr, 0, l.y - c->scroll);
        double top = fmax(clip.y, l.y), bot = fmin(clip.y + clip.h, l.y + l.h);
        draw_content(c, cr, (ui_rect){ l.x, top - l.y + c->scroll, l.w, bot - top });
        cairo_restore(cr);
    }
    if (ui_rect_meets(clip, sb_rect(c))) draw_scrollbar(c, cr);
    if (has_hsb(c) && ui_rect_meets(clip, hsb_rect(c))) {
        ui_rect h = hsb_rect(c);
        ui_fill(cr, h, (ui_color){ k->face.r * 0.85, k->face.g * 0.85, k->face.b * 0.85, 1 });
        double cw = content_w(c), vw = list_rect(c).w, m = max_hscroll(c);
        double tw = fmax(20, h.w * vw / cw), tx = h.x + (m > 0 ? (h.w - tw) * c->hscroll / m : 0);
        ui_fill(cr, (ui_rect){ tx, h.y, tw, h.h }, k->face);
        ui_bevel(cr, (ui_rect){ tx, h.y, tw, h.h }, true);
    }
}

/* ------------------------------------------------------------------ input */

/* For screen readers: the item with the cursor, while the container has
 * the keyboard: its title, then what it is. */
static void a11y_cursor(ui_container *c)
{
    if (!c->focused || !c->has_cursor || c->cursor >= c->count) return;
    ui_item it = { 0 };
    c->src->item(c->ctx, c->cursor, &it);
    static const char *const kinds[] = { "file", "folder", "program", "link", "object" };
    char desc[64];
    snprintf(desc, sizeof desc, "%s%s%s", it.shadow ? "shadow of a " : "", kinds[it.kind <= UI_KIND_OTHER ? it.kind : 4],
             it.is_template ? ", template" : it.in_use ? ", in use" : "");
    ui_a11y_info info = { .role = c->view == UI_VIEW_TREE ? UI_ROLE_TREE_ITEM : UI_ROLE_LIST_ITEM,
                          .name = it.title ? it.title : it.name, .description = desc,
                          .selected = sel_get(c, c->cursor), .expandable = it.expandable, .expanded = it.expanded,
                          .index = (int)c->cursor, .count = (int)c->count, .at = item_rect(c, c->cursor) };
    ui_a11y_focus(c->s, &info);
}

static void move_cursor(ui_container *c, size_t to, unsigned mods)
{
    if (!c->count) return;
    if (to >= c->count) to = c->count - 1;
    size_t old = c->cursor;
    bool had = c->has_cursor;
    c->cursor = to;
    c->has_cursor = true;
    if (mods & UI_MOD_SHIFT) {
        sel_clear(c);
        sel_range(c, c->anchor, to, true);
    } else if (!(mods & UI_MOD_CTRL)) {
        sel_clear(c);
        sel_set(c, to, true);
        c->anchor = to;
    }
    if (had) damage_item(c, old);
    damage_item(c, to);
    ensure_visible(c, to);
    a11y_cursor(c);
}

static void band_update(ui_container *c)
{
    ui_rect l = list_rect(c);
    double x0 = fmin(c->bx0, c->bx1) - l.x - 4, x1 = fmax(c->bx0, c->bx1) - l.x - 4;
    double y0 = fmin(c->by0, c->by1) - 4, y1 = fmax(c->by0, c->by1) - 4;
    sel_clear(c);
    if (free_icons(c)) {
        static size_t found[65536];
        size_t n = c->src->items_in(c->ctx, (ui_rect){ x0 + c->hscroll, y0, x1 - x0, y1 - y0 }, found, 65536);
        for (size_t i = 0; i < n; i++) sel_set(c, found[i], true);
        damage_list(c);
        return;
    }
    size_t k = cols(c);
    if (x1 < 0 || y1 < 0) { damage_list(c); return; }
    size_t c0 = (size_t)fmax(0, x0 / CELL_W), c1 = (size_t)(x1 / CELL_W);
    size_t r0 = (size_t)fmax(0, y0 / CELL_H), r1 = (size_t)(y1 / CELL_H);
    if (c1 >= k) c1 = k - 1;
    for (size_t r = r0; r <= r1; r++)
        for (size_t col = c0; col <= c1; col++) {
            size_t i = r * k + col;
            if (i < c->count) sel_set(c, i, true);
        }
    damage_list(c);
}

/* The column whose right edge is at x (the headings' sizing grip), or -1. */
static int col_edge_at(ui_container *c, double px)
{
    double x[7];
    columns(c, x);
    for (int i = 1; i < 5; i++)
        if (x[i + 1] - x[i] > 4 && fabs(px - (x[i + 1] - 4)) <= 4) return i;
    return -1;
}

bool ui_container_pointer(ui_container *c, const ui_pointer_event *e)
{
    ui_rect sb = sb_rect(c), l = list_rect(c);
    if (c->rename) {
        ui_rect er = rename_rect(c);
        if (e->kind == UI_PRESS && ui_rect_has(er, e->x, e->y)) {
            if (ui_entry_pointer(c->rename, e, er) != UI_ENTRY_NONE) damage_rename(c);
            return true;
        }
        if (e->kind == UI_MOTION || e->kind == UI_RELEASE) {
            if (ui_entry_pointer(c->rename, e, er) != UI_ENTRY_NONE) damage_rename(c);
        } else if (e->kind == UI_PRESS) {
            end_rename(c, true);   /* a click elsewhere applies it, as in OS/2 */
        }
    }
    /* the details view's headings: a click sorts, an edge dragged sizes;
     * over an edge, the pointer says so */
    if (e->kind == UI_MOTION && c->col_drag < 0) {
        int edge = c->view == UI_VIEW_DETAILS && ui_rect_has(head_rect(c), e->x, e->y) ? col_edge_at(c, e->x) : -1;
        const char *want = edge >= 0 ? "col-resize" : NULL;
        if (want != c->s->client_cursor) {
            c->s->client_cursor = want;
            ui_set_cursor(c->s->app, want ? want : "default");
        }
    }
    if (c->view == UI_VIEW_DETAILS && (c->col_drag >= 0 || c->head_down >= 0 || ui_rect_has(head_rect(c), e->x, e->y))) {
        double x[7];
        columns(c, x);
        ui_rect h = head_rect(c);
        if (e->kind == UI_MOTION && c->col_drag >= 0) {
            c->col_w[c->col_drag] = fmax(30, c->col_drag_w0 + e->x - c->col_drag_x0);
            ui_container_layout_changed(c);
            return true;
        }
        if (e->kind == UI_RELEASE && c->col_drag >= 0) {
            c->col_drag = -1;
            if (c->cols_resized) c->cols_resized(c->head_ctx, c->col_w);
            return true;
        }
        if (e->kind == UI_PRESS && e->button == ui_mouse_button(UI_ACT_SELECT)) {
            for (int i = 1; i <= 5; i++) {
                if (x[i + 1] - x[i] <= 4) continue;
                if (col_edge_at(c, e->x) == i) {   /* its right edge */
                    c->col_drag = i;
                    c->col_drag_x0 = e->x;
                    c->col_drag_w0 = x[i + 1] - x[i];
                    for (int k2 = 1; k2 <= 5; k2++) if (!c->col_w[k2] && x[k2 + 1] - x[k2] > 4 && k2 < 5) c->col_w[k2] = x[k2 + 1] - x[k2];
                    return true;
                }
                if (e->x >= x[i] - 4 && e->x < x[i + 1] - 4) { c->head_down = i; ui_surface_damage(c->s, h); return true; }
            }
            return true;
        }
        if (e->kind == UI_RELEASE && c->head_down >= 0) {
            int i = c->head_down;
            c->head_down = -1;
            ui_surface_damage(c->s, h);
            if (ui_rect_has(h, e->x, e->y) && e->x >= x[i] - 4 && e->x < x[i + 1] - 4 && c->head_clicked) c->head_clicked(c->head_ctx, i);
            return true;
        }
        if (e->kind != UI_WHEEL) return true;
    }
    if (e->kind == UI_WHEEL) {
        if ((e->mods & UI_MOD_SHIFT) && has_hsb(c)) hscroll_to(c, c->hscroll + e->wheel);
        else ui_container_scroll_by(c, e->wheel);
        return true;
    }
    if (e->kind == UI_MOTION && c->hthumb_drag) {
        ui_rect h = hsb_rect(c);
        double cw = content_w(c), vw = list_rect(c).w, tw = fmax(20, h.w * vw / cw);
        if (h.w - tw > 0) hscroll_to(c, (e->x - h.x - tw / 2) / (h.w - tw) * max_hscroll(c));
        return true;
    }
    if (e->kind == UI_RELEASE && c->hthumb_drag) { c->hthumb_drag = false; return true; }
    if (e->kind == UI_PRESS && has_hsb(c) && ui_rect_has(hsb_rect(c), e->x, e->y)) {
        c->hthumb_drag = e->button == ui_mouse_button(UI_ACT_SELECT);
        if (c->hthumb_drag) {
            ui_rect h = hsb_rect(c);
            double cw = content_w(c), vw = list_rect(c).w, tw = fmax(20, h.w * vw / cw);
            if (h.w - tw > 0) hscroll_to(c, (e->x - h.x - tw / 2) / (h.w - tw) * max_hscroll(c));
        }
        return true;
    }
    if (e->kind == UI_MOTION) {
        if (c->drag_i != SIZE_MAX && (fabs(e->x - c->drag_x) > 5 || fabs(e->y - c->drag_y) > 5)) {
            size_t i = c->drag_i;
            c->drag_i = SIZE_MAX;
            c->b2_down = false;   /* a drag, not a click: no menu */
            if (c->src->drag) c->src->drag(c->ctx, i, c->drag_serial);
            return true;
        }
        if (c->trough_down) { c->trough_y = e->y; return true; }
        if (c->thumb_drag) {
            double ty, th;
            thumb(c, &ty, &th);
            double range = sb.h - 2 * SB_W - th;
            if (range > 0) scroll_to(c, (e->y - c->thumb_off - (sb.y + SB_W)) / range * max_scroll(c));
            return true;
        }
        if (c->band) {
            c->bx1 = e->x;
            c->by1 = e->y - l.y + c->scroll;
            band_update(c);
            return true;
        }
        return ui_rect_has(c->r, e->x, e->y);
    }
    if (e->kind == UI_RELEASE) {
        if (e->button == ui_mouse_button(UI_ACT_DRAG)) c->drag_i = SIZE_MAX;
        bool was = c->thumb_drag || c->band || c->arrow_down || c->trough_down;
        if (c->arrow_down || c->trough_down) rep_stop(c);
        c->thumb_drag = false;
        if (c->arrow_down) { c->arrow_down = 0; damage_sb(c); }
        if (c->band) { c->band = false; damage_list(c); }
        if (e->button == ui_mouse_button(UI_ACT_POPUP) && c->b2_down) {
            c->b2_down = false;
            if (fabs(e->x - c->b2x) < 5 && fabs(e->y - c->b2y) < 5 && c->src->menu) {
                size_t i = item_at(c, e->x, e->y);
                if (i != SIZE_MAX && !sel_get(c, i)) move_cursor(c, i, 0);
                open_menu(c, i, e->x, e->y, c->b2_serial);
            }
            return true;
        }
        return was;
    }
    if (e->kind != UI_PRESS || !ui_rect_has(c->r, e->x, e->y)) return false;
    if (c->emph && !ui_menu_is_open()) set_emph(c, 0, SIZE_MAX);   /* (its menu never came) */
    if (ui_rect_has(sb, e->x, e->y)) {
        if (e->button != ui_mouse_button(UI_ACT_SELECT)) return true;
        double ty, th;
        thumb(c, &ty, &th);
        if (e->y < sb.y + SB_W) { c->arrow_down = -1; ui_container_scroll_by(c, -line_h(c)); damage_sb(c); rep_start(c); }
        else if (e->y >= sb.y + sb.h - SB_W) { c->arrow_down = 1; ui_container_scroll_by(c, line_h(c)); damage_sb(c); rep_start(c); }
        else if (e->y < ty || e->y >= ty + th) {
            c->trough_down = e->y < ty ? -1 : 1;
            c->trough_y = e->y;
            trough_step(c);
            rep_start(c);
        } else { c->thumb_drag = true; c->thumb_off = e->y - ty; }
        return true;
    }
    if (!ui_rect_has(l, e->x, e->y)) return true;
    size_t i = item_at(c, e->x, e->y);
    /* (Alt too: a drag with Alt held asks what to do at the drop, as on
     * OS/2; ui_mouse_is already keeps an Alt-action on the drag's button,
     * such as Edit title mapped there, from starting one) */
    if (i != SIZE_MAX && ui_mouse_is(UI_ACT_DRAG, e)) {
        c->drag_i = i;
        c->drag_x = e->x;
        c->drag_y = e->y;
        c->drag_serial = e->serial;
    }
    if (i != SIZE_MAX && on_expander(c, i, e->x) && ui_mouse_is(UI_ACT_SELECT, e)) {
        ui_item it = { 0 };
        c->src->item(c->ctx, i, &it);
        move_cursor(c, i, 0);
        if (c->src->expand) c->src->expand(c->ctx, i, !it.expanded);
        return true;
    }
    /* The mapped actions, most specific first (edit title before select,
     * open before select). */
    if (i != SIZE_MAX && ui_mouse_is(UI_ACT_EDIT_TITLE, e)) {
        move_cursor(c, i, 0);
        ui_container_begin_rename(c, i);
        return true;
    }
    if (i != SIZE_MAX && e->clicks == 2 && ui_mouse_is(UI_ACT_OPEN, e)) {
        move_cursor(c, i, 0);
        if (c->src->activate) c->src->activate(c->ctx, i);
        return true;
    }
    if (e->button == ui_mouse_button(UI_ACT_POPUP) && !ui_mouse_is(UI_ACT_SELECT, e)) {
        c->b2_down = true;   /* a click (press and release in place) opens the menu */
        c->b2x = e->x;
        c->b2y = e->y;
        c->b2_serial = e->serial;
        return true;
    }
    if (!ui_mouse_is(UI_ACT_SELECT, e)) return true;
    if (i == SIZE_MAX) {
        if (!(e->mods & UI_MOD_CTRL)) sel_clear(c);
        if (c->view == UI_VIEW_ICON) {
            c->band = true;
            c->bx0 = c->bx1 = e->x;
            c->by0 = c->by1 = e->y - l.y + c->scroll;
        }
        return true;
    }
    if (e->mods & UI_MOD_CTRL) {
        sel_set(c, i, !sel_get(c, i));
        size_t old = c->cursor;
        c->cursor = i;
        c->anchor = i;
        c->has_cursor = true;
        damage_item(c, old);
        damage_item(c, i);
    } else {
        move_cursor(c, i, e->mods & UI_MOD_SHIFT);
    }
    return true;
}

static bool starts_with(const char *s, const char *p)
{
    if (!s) return false;
    for (; *p; s++, p++) {
        unsigned char a = (unsigned char)*s, b = (unsigned char)*p;
        if (!a) return false;
        if (a < 128 && b < 128 ? tolower(a) != tolower(b) : a != b) return false;
    }
    return true;
}

/* Type-ahead: a printable key goes to the next item whose title starts
 * with it (OS/2); keys typed within a second of each other spell the
 * start of a title. The same letter again goes on to the next one. */
static bool type_ahead(ui_container *c, const ui_key_event *e)
{
    unsigned char ch = (unsigned char)e->utf8[0];
    if (ch < 0x20 || ch == 0x7f || (e->mods & (UI_MOD_CTRL | UI_MOD_ALT))) return false;
    if (ch == ' ' && !c->ta[0]) return false;   /* Space selects, unless in the middle of a name */
    double now = ui_now_ms();
    if (now - c->ta_ms > 1000) c->ta[0] = 0;
    c->ta_ms = now;
    size_t l = strlen(c->ta), add = strlen(e->utf8);
    if (l + add < sizeof c->ta) memcpy(c->ta + l, e->utf8, add + 1);
    /* "aaa": the next title starting with "a", each time */
    bool same = true;
    for (size_t i = add; c->ta[i] && same; i++) same = c->ta[i] == c->ta[i % add];
    const char *want = c->ta;
    char one[8];
    if (same && strlen(c->ta) > add) { snprintf(one, sizeof one, "%s", e->utf8); want = one; }
    size_t start = c->has_cursor ? c->cursor + (want == one || !l ? 1 : 0) : 0;
    for (size_t k = 0; k < c->count; k++) {
        size_t i = (start + k) % c->count;
        ui_item it = { 0 };
        c->src->item(c->ctx, i, &it);
        if (!it.loaded) continue;
        if (starts_with(it.title ? it.title : it.name, want)) { move_cursor(c, i, 0); return true; }
    }
    return true;   /* no match: the key is still the type-ahead's */
}

void ui_container_typeahead_reset(ui_container *c) { c->ta[0] = 0; }
bool ui_container_typing(ui_container *c) { return c->ta[0] && ui_now_ms() - c->ta_ms <= 1000; }

bool ui_container_key(ui_container *c, const ui_key_event *e)
{
    if (c->rename) {
        ui_key_event lb;
        if ((e->sym == XKB_KEY_Return || e->sym == XKB_KEY_KP_Enter) && (e->mods & UI_MOD_SHIFT)) {
            lb = (ui_key_event){ 0 };   /* Shift+Enter: a line break in the title */
            memcpy(lb.utf8, "\xe2\x86\xb5", 4);
            e = &lb;
        }
        switch (ui_entry_key(c->rename, e)) {
        case UI_ENTRY_COMMIT: end_rename(c, true); break;
        case UI_ENTRY_CANCEL: end_rename(c, false); break;
        case UI_ENTRY_NONE: break;
        default: damage_rename(c); break;
        }
        return true;
    }
    if (!c->count) return false;
    if (e->sym == XKB_KEY_F2) {
        if (c->has_cursor) ui_container_begin_rename(c, c->cursor);
        return true;
    }
    if (c->view == UI_VIEW_TREE && c->has_cursor && c->src->expand) {
        ui_item it = { 0 };
        c->src->item(c->ctx, c->cursor, &it);
        bool right = e->sym == XKB_KEY_Right || e->sym == XKB_KEY_plus || e->sym == XKB_KEY_KP_Add;
        bool left = e->sym == XKB_KEY_Left || e->sym == XKB_KEY_minus || e->sym == XKB_KEY_KP_Subtract;
        if (right) {
            if (it.expandable && !it.expanded) c->src->expand(c->ctx, c->cursor, true);
            else if (it.expanded && e->sym == XKB_KEY_Right) move_cursor(c, c->cursor + 1, 0);   /* first child */
            return true;
        }
        if (left) {
            if (it.expanded) { c->src->expand(c->ctx, c->cursor, false); return true; }
            if (e->sym == XKB_KEY_Left && it.depth > 0)   /* to the parent */
                for (size_t k = c->cursor; k-- > 0;) {
                    ui_item p = { 0 };
                    c->src->item(c->ctx, k, &p);
                    if (p.depth < it.depth) { move_cursor(c, k, 0); break; }
                }
            return true;
        }
    }
    size_t cur = c->has_cursor ? c->cursor : 0, k = cols(c);
    size_t page = (size_t)(list_rect(c).h / line_h(c)) * k;
    if (page < k) page = k;
    switch (e->sym) {
    case XKB_KEY_Down: case XKB_KEY_Up: case XKB_KEY_Left: case XKB_KEY_Right:
        if (free_icons(c) && c->has_cursor) {
            int dx = e->sym == XKB_KEY_Right ? 1 : e->sym == XKB_KEY_Left ? -1 : 0;
            int dy = e->sym == XKB_KEY_Down ? 1 : e->sym == XKB_KEY_Up ? -1 : 0;
            double x0, y0;
            c->src->item_pos(c->ctx, cur, &x0, &y0);
            size_t best = SIZE_MAX;
            double bestd = 1e18;
            for (double reach = 2; reach <= 64 && best == SIZE_MAX; reach *= 2) {
                ui_rect q = { x0 - reach * CELL_W, y0 - reach * CELL_H, 2 * reach * CELL_W + CELL_W, 2 * reach * CELL_H + CELL_H };
                size_t found[4096], n = c->src->items_in(c->ctx, q, found, 4096);
                for (size_t a = 0; a < n; a++) {
                    if (found[a] == cur) continue;
                    double x, y;
                    c->src->item_pos(c->ctx, found[a], &x, &y);
                    double ax = (x - x0) * dx + (y - y0) * dy;            /* along the arrow */
                    double off = fabs((x - x0) * dy) + fabs((y - y0) * dx);   /* to the side */
                    if (ax <= 0) continue;
                    double d = ax + 2 * off;
                    if (d < bestd) { bestd = d; best = found[a]; }
                }
            }
            if (best != SIZE_MAX) move_cursor(c, best, e->mods);
            return true;
        }
        if (e->sym == XKB_KEY_Down) { move_cursor(c, c->has_cursor ? cur + k : 0, e->mods); return true; }
        if (e->sym == XKB_KEY_Up) { move_cursor(c, cur >= k ? cur - k : 0, e->mods); return true; }
        if (c->view != UI_VIEW_ICON) return false;
        move_cursor(c, e->sym == XKB_KEY_Right ? cur + 1 : cur ? cur - 1 : 0, e->mods);
        return true;
    case XKB_KEY_Page_Down: move_cursor(c, cur + page, e->mods); return true;
    case XKB_KEY_Page_Up: move_cursor(c, cur >= page ? cur - page : 0, e->mods); return true;
    case XKB_KEY_Home: move_cursor(c, 0, e->mods); return true;
    case XKB_KEY_End: move_cursor(c, c->count - 1, e->mods); return true;
    case XKB_KEY_space:
        if (c->ta[0] && ui_now_ms() - c->ta_ms <= 1000) return type_ahead(c, e);   /* a name with a space */
        if (c->has_cursor) { sel_set(c, cur, !sel_get(c, cur)); damage_item(c, cur); }
        return true;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter:
        if (c->has_cursor && c->src->activate) c->src->activate(c->ctx, cur);
        return true;
    case XKB_KEY_slash: case XKB_KEY_a:   /* Ctrl+/ (OS/2) and Ctrl+A select all */
        if (!(e->mods & UI_MOD_CTRL)) return type_ahead(c, e);
        sel_range(c, 0, c->count - 1, true);
        return true;
    case XKB_KEY_backslash:               /* Ctrl+\ deselects all (OS/2) */
        if (!(e->mods & UI_MOD_CTRL)) return type_ahead(c, e);
        sel_clear(c);
        return true;
    case XKB_KEY_Menu: case XKB_KEY_F10:
        if (e->sym == XKB_KEY_F10 && !(e->mods & UI_MOD_SHIFT)) return false;
        if (c->src->menu) {
            ui_rect r = c->has_cursor ? item_rect(c, cur) : list_rect(c);
            open_menu(c, c->has_cursor ? cur : SIZE_MAX, r.x + 20, r.y + r.h / 2, c->s->app->last_serial);
        }
        return true;
    default:
        return type_ahead(c, e);
    }
}

/* ------------------------------------------------------------------ model */

void ui_container_count_changed(ui_container *c)
{
    size_t old = c->count, now = c->src->count(c->ctx);
    if (now == old) return;
    c->count = now;
    if (c->has_cursor && c->cursor >= now) c->has_cursor = false;
    if (c->scroll > max_scroll(c)) scroll_to(c, max_scroll(c));
    /* Newly existing items on screen, and the scroll bar. */
    size_t from = old < now ? old : now;
    ui_rect r = item_crect(c, from - from % cols(c)), w = window_crect(c);
    if (r.y < w.y + w.h) {
        double y0 = fmax(r.y, w.y);
        damage_content(c, (ui_rect){ w.x, y0, w.w, w.y + w.h - y0 });
    }
    damage_sb(c);
    c->vis_first = c->vis_last = SIZE_MAX;
    report_visible(c);
}

void ui_container_changed(ui_container *c, size_t first, size_t last)
{
    if (free_icons(c)) {
        /* An item's index says nothing about where it is: look at each. */
        if (last >= c->count) last = c->count ? c->count - 1 : 0;
        if (last - first > 512) { damage_list(c); return; }
        for (size_t i = first; i <= last && i < c->count; i++) damage_item(c, i);
        return;
    }
    size_t f, l;
    visible_range(c, &f, &l);
    if (last < f || first > l) return;
    if (first < f) first = f;
    if (last > l) last = l;
    if (c->view != UI_VIEW_ICON) {
        ui_rect a = item_crect(c, first), b = item_crect(c, last), w = window_crect(c);
        double y0 = fmax(a.y, w.y), y1 = fmin(b.y + b.h, w.y + w.h);
        if (y1 > y0) damage_content(c, (ui_rect){ w.x, y0, w.w, y1 - y0 });
    } else {
        for (size_t i = first; i <= last; i++) damage_item(c, i);
    }
}

void ui_container_layout(ui_container *c, ui_rect r)
{
    r.x = floor(r.x);
    r.y = floor(r.y);
    r.w = floor(r.w);
    r.h = floor(r.h);
    c->r = r;
    c->count = c->src->count(c->ctx);
    if (c->scroll > max_scroll(c)) c->scroll = max_scroll(c);
    c->vis_first = c->vis_last = SIZE_MAX;
    ui_surface_damage(c->s, r);
    if (c->layer) {
        ui_layer_set_area(c->layer, list_rect(c));
        ui_layer_set_offset(c->layer, c->scroll);
        ui_layer_damage_all(c->layer);
    }
    report_visible(c);
}

void ui_container_set_view(ui_container *c, ui_view v)
{
    if (v == c->view) return;
    /* Keep the same items at the top. */
    size_t top = (size_t)(c->scroll / line_h(c)) * cols(c);
    c->view = v;
    c->scroll = 0;
    c->scroll = fmin(max_scroll(c), floor((double)(top / cols(c)) * line_h(c)));
    ui_container_layout(c, c->r);
}

ui_view ui_container_view(ui_container *c) { return c->view; }

void ui_container_set_focused(ui_container *c, bool on)
{
    if (c->focused == on) return;
    c->focused = on;
    damage_list(c);
    a11y_cursor(c);
}

/* Whose pop-up menu is open (OS/2's source emphasis): a dotted outline
 * round the icons it is for, or inside the folder's area for the folder's
 * own; gone when the menu closes. One menu at a time: one holder. */
static ui_container *emph_c;

static void set_emph(ui_container *c, int mode, size_t i)
{
    if (emph_c && emph_c != c) { emph_c->emph = 0; damage_list(emph_c); }
    emph_c = mode ? c : NULL;
    if (c->emph == mode && c->emph_i == i) return;
    c->emph = mode;
    c->emph_i = i;
    damage_list(c);
}

void ui_container_set_overlay(ui_container *c, ui_rect r, ui_layer_draw_fn draw, void *ctx)
{
    if (c->over.w > 0) damage_content(c, over_crect(c, c->scroll));
    c->over = draw ? r : (ui_rect){ 0, 0, 0, 0 };
    c->over_draw = draw;
    c->over_ctx = ctx;
    if (c->over.w > 0) damage_content(c, over_crect(c, c->scroll));
}

/* Rows on a layer of their own (scrolled by the compositor), or drawn on
 * the window (several lists side by side: a Column view's). */
void ui_container_set_layered(ui_container *c, bool on)
{
    if (!on && c->layer) {
        ui_layer_free(c->layer);
        c->layer = NULL;
    } else if (on && !c->layer && !c->backdrop && !getenv("OSD_UI_NO_LAYER")) {
        c->layer = ui_layer_new(c->s, layer_draw, c);
        if (c->layer) {
            ui_layer_set_area(c->layer, list_rect(c));
            ui_layer_set_offset(c->layer, c->scroll);
            ui_layer_damage_all(c->layer);
        }
    }
    ui_surface_damage(c->s, c->r);
}

void ui_container_overlay_damage(ui_container *c)
{
    if (c->over.w > 0) damage_content(c, over_crect(c, c->scroll));
}

void ui_container_menu_closed(void)
{
    if (emph_c) set_emph(emph_c, 0, SIZE_MAX);
}

static void open_menu(ui_container *c, size_t i, double x, double y, uint32_t serial)
{
    set_emph(c, i == SIZE_MAX ? 2 : 1, i);
    c->src->menu(c->ctx, i, x, y, serial);
}

ui_container *ui_container_new(ui_surface *s, const ui_container_src *src, void *ctx, ui_view view)
{
    ui_container *c = calloc(1, sizeof *c);
    c->s = s;
    c->src = src;
    c->ctx = ctx;
    c->view = view;
    c->focused = true;
    c->vis_first = c->vis_last = SIZE_MAX;
    c->drag_i = c->drop_i = SIZE_MAX;
    c->rep_fd = -1;
    c->col_shown = 15;
    c->sort_col = c->head_down = c->col_drag = -1;
    if (!getenv("OSD_UI_NO_LAYER")) c->layer = ui_layer_new(s, layer_draw, c);
    return c;
}

void ui_container_free(ui_container *c)
{
    if (!c) return;
    if (emph_c == c) emph_c = NULL;
    ui_entry_free(c->rename);
    if (c->rep_fd >= 0) { ui_app_unwatch_fd(ui_surface_app(c->s), c->rep_fd); close(c->rep_fd); }
    ui_layer_free(c->layer);
    free(c->sel);
    free(c);
}

void ui_container_select_none(ui_container *c) { sel_clear(c); }

void ui_container_set_backdrop(ui_container *c, ui_layer_draw_fn fn, void *ctx)
{
    c->no_scrollbars = fn != NULL;   /* a picture behind: a desktop, which does not scroll */
    if (fn && c->layer) {
        /* No scroll layer either: it would cover the whole window, and the
         * compositor (Mutter) holds the frame callbacks of a surface its
         * subsurface hides entirely, which stops all drawing. */
        ui_layer_free(c->layer);
        c->layer = NULL;
    }
    c->backdrop = fn;
    c->backdrop_ctx = ctx;
    if (c->layer) ui_layer_damage_all(c->layer);
    ui_surface_damage_all(c->s);
}

void ui_container_set_background(ui_container *c, ui_layer_draw_fn fn, void *ctx, bool picture)
{
    c->background = fn;
    c->background_ctx = ctx;
    c->bg_picture = fn && picture;
    if (c->layer) ui_layer_damage_all(c->layer);
    ui_surface_damage_all(c->s);
}

ui_rect ui_container_list_rect(ui_container *c) { return list_rect(c); }

void ui_container_set_columns(ui_container *c, unsigned shown, const double *widths)
{
    c->col_shown = shown;
    for (int i = 0; i < 6; i++) c->col_w[i] = widths ? widths[i] : 0;
    ui_container_layout_changed(c);
    ui_surface_damage(c->s, head_rect(c));
}

void ui_container_set_sort_mark(ui_container *c, int col, bool desc)
{
    c->sort_col = col;
    c->sort_desc = desc;
    ui_surface_damage(c->s, head_rect(c));
}

void ui_container_set_head_fns(ui_container *c, void (*clicked)(void *ctx, int col), void (*resized)(void *ctx, const double *widths),
                               void *ctx)
{
    c->head_clicked = clicked;
    c->cols_resized = resized;
    c->head_ctx = ctx;
}

void ui_container_select(ui_container *c, size_t i)
{
    if (i >= c->count) return;
    sel_set(c, i, true);
    damage_item(c, i);
}

size_t ui_container_cursor(ui_container *c) { return c->has_cursor ? c->cursor : SIZE_MAX; }

void ui_container_set_cursor(ui_container *c, size_t i)
{
    if (i >= c->count) { c->has_cursor = false; return; }
    c->cursor = c->anchor = i;
    c->has_cursor = true;
    damage_item(c, i);
}

void ui_container_reset(ui_container *c)
{
    c->count = c->src->count(c->ctx);
    if (c->scroll > max_scroll(c)) scroll_to(c, max_scroll(c));
    if (c->has_cursor && c->cursor >= c->count) c->has_cursor = false;
    damage_list(c);
    damage_sb(c);
    c->vis_first = c->vis_last = SIZE_MAX;
    report_visible(c);
}

size_t ui_container_item_at(ui_container *c, double x, double y) { return item_at(c, x, y); }

void ui_container_set_drop_target(ui_container *c, size_t i)
{
    if (i == c->drop_i) return;
    if (c->drop_i < c->count) damage_item(c, c->drop_i);
    c->drop_i = i;
    if (i < c->count) damage_item(c, i);
}

void ui_draw_kind_icon(cairo_t *cr, ui_kind k, double x, double y, double size) { draw_icon(cr, k, x, y, size); }

void ui_container_to_list(ui_container *c, double x, double y, double *lx, double *ly)
{
    ui_rect l = list_rect(c);
    *lx = x - l.x - 4 + c->hscroll;
    *ly = y - l.y - 4 + c->scroll;
}

void ui_container_drag_origin(ui_container *c, double *x, double *y)
{
    *x = c->drag_x;
    *y = c->drag_y;
}

void ui_container_layout_changed(ui_container *c)
{
    if (c->hscroll > max_hscroll(c)) c->hscroll = max_hscroll(c);
    if (c->scroll > max_scroll(c)) scroll_to(c, max_scroll(c));
    ui_surface_damage(c->s, c->r);
    if (c->layer) {
        ui_layer_set_area(c->layer, list_rect(c));   /* a horizontal bar may have come or gone */
        ui_layer_damage_all(c->layer);
    }
    report_visible(c);
}

double ui_container_list_width(ui_container *c) { return list_rect(c).w - 8; }
