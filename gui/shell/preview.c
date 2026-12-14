/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
#define _GNU_SOURCE
#include "preview.h"

#include <limits.h>
#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "mime.h"
#include "osd_previews.h"
#include "preview_proc.h"
#include "shell.h"

#define MAX_PV 6

/* one per window showing a file big */
struct pvs {
    struct folder *f;
    char path[PATH_MAX];
    int64_t mtime;
    bool takes;              /* a plug-in takes its type (else: as before) */
    bool started;
    pvproc p;
    int watched;             /* its fd, watched (-1: not) */
    cairo_surface_t *img;    /* its last picture */
    ui_rect pic, bar, btn, track;   /* where drawn last (pic.w 0: not yet) */
    ui_rect prev, next;             /* (0.12) a document's page bar: the page before, the next (w 0: none) */
    bool drag;
    int64_t drag_pos;
    double last_seek;
};

static struct pvs pv[MAX_PV];

static struct pvs *of(struct folder *f)
{
    for (int i = 0; i < MAX_PV; i++) if (pv[i].f == f) return &pv[i];
    return NULL;
}

static void damage(struct pvs *s)
{
    if (!s->f || !s->f->win) return;
    if (s->pic.w <= 0) { ui_surface_damage_all(s->f->win); return; }
    double x0 = fmin(s->pic.x, s->bar.x), y0 = s->pic.y;
    double x1 = fmax(s->pic.x + s->pic.w, s->bar.x + s->bar.w), y1 = fmax(s->pic.y + s->pic.h, s->bar.y + s->bar.h);
    ui_surface_damage(s->f->win, (ui_rect){ x0 - 2, y0 - 2, x1 - x0 + 4, y1 - y0 + 4 });
}

static void stop(struct pvs *s)
{
    if (s->watched >= 0) { ui_app_unwatch_fd(app, s->watched); s->watched = -1; }
    if (s->started) pvproc_stop(&s->p);
    if (s->img) cairo_surface_destroy(s->img);
    memset(s, 0, sizeof *s);
    s->watched = -1;
}

/* its picture copied (the plug-in's memory is its own again: acked); true:
 * of another size than the last (or the first) */
static bool take_frame(struct pvs *s)
{
    pvproc *p = &s->p;
    bool resized = !s->img || cairo_image_surface_get_width(s->img) != p->w || cairo_image_surface_get_height(s->img) != p->h;
    if (!s->img || cairo_image_surface_get_width(s->img) != p->w || cairo_image_surface_get_height(s->img) != p->h) {
        if (s->img) cairo_surface_destroy(s->img);
        s->img = cairo_image_surface_create(CAIRO_FORMAT_RGB24, p->w, p->h);
    }
    cairo_surface_flush(s->img);
    unsigned char *d = cairo_image_surface_get_data(s->img);
    int ds = cairo_image_surface_get_stride(s->img);
    for (int y = 0; d && y < p->h; y++) memcpy(d + (size_t)y * (size_t)ds, p->shm + (size_t)y * (size_t)p->stride, (size_t)p->w * 4);
    cairo_surface_mark_dirty(s->img);
    pvproc_ack(p);
    return resized;
}

static void readable(void *arg, int fd, short rev)
{
    struct pvs *s = arg;
    (void)rev;
    int got = pvproc_read(&s->p);
    if (s->p.fd < 0) { ui_app_unwatch_fd(app, fd); s->watched = -1; }
    /* (0.12) a first picture, or one of another size, moves the lines
     * beneath it: the whole window drawn again, not its own place alone
     * (a picture that came after its facts left the old lines standing) */
    bool resized = (got & PV_FRAME) && take_frame(s);
    if (got & PV_FAILED) fprintf(stderr, "osd-shell: preview of %s: %s\n", s->path, s->p.why);
    if ((got & PV_INFO) || resized) ui_surface_damage_all(s->f->win);   /* (its length among the details) */
    else if (got) damage(s);
}

static void data_dir(const char *id, char *out, size_t n)
{
    const char *sd = getenv("OSD_STATE_DIR"), *xs = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
    if (sd && *sd) snprintf(out, n, "%s/plugins/preview-%s", sd, id);
    else if (xs && *xs) snprintf(out, n, "%s/objectspace/plugins/preview-%s", xs, id);
    else snprintf(out, n, "%s/.local/state/objectspace/plugins/preview-%s", home ? home : "", id);
}

bool preview_begin(struct folder *f, const char *path, int64_t mtime, int maxw, int maxh)
{
    struct pvs *s = of(f);
    if (s && !strcmp(s->path, path) && s->mtime == mtime) return s->takes;
    if (s) stop(s);
    else {   /* a free one, else the first (an old window's) */
        for (int i = 0; i < MAX_PV && !s; i++) if (!pv[i].f) s = &pv[i];
        if (!s) { s = &pv[0]; stop(s); }
    }
    s->f = f;
    s->watched = -1;
    snprintf(s->path, sizeof s->path, "%s", path);
    s->mtime = mtime;
    osd_preview_kind k;
    const char *mime = path[0] == '/' ? mime_of_file(path) : NULL;
    s->takes = mime && osd_preview_for(mime, &k);
    if (!s->takes) return false;
    char host[PATH_MAX], data[PATH_MAX];
    pvproc_host_path(host, sizeof host);
    data_dir(k.id, data, sizeof data);
    s->started = true;
    if (pvproc_start(&s->p, host, k.so, path, data, maxw < 64 ? 64 : maxw, maxh < 64 ? 64 : maxh)) {
        s->watched = s->p.fd;
        ui_app_watch_fd(app, s->p.fd, POLLIN, readable, s);
    }
    return true;
}

const char *preview_length(struct folder *f)
{
    struct pvs *s = of(f);
    return s && s->takes && s->p.length[0] ? s->p.length : NULL;
}

bool preview_has_bar(struct folder *f)
{
    struct pvs *s = of(f);
    return s && s->takes && (s->p.failed || s->p.pages != 1);
}

int preview_facts(struct folder *f, const char *keys[], const char *values[], int max)
{
    struct pvs *s = of(f);
    int n = 0;
    if (!s || !s->takes || s->p.failed) return 0;
    for (int i = 0; i < s->p.nfacts && n < max; i++) {
        if (!strcmp(s->p.facts[i][0], "probe") || !s->p.facts[i][1][0]) continue;   /* (the tests' plug-in's own) */
        keys[n] = s->p.facts[i][0];
        values[n++] = s->p.facts[i][1];
    }
    return n;
}

bool preview_picture(struct folder *f, cairo_t *cr, ui_rect pic, ui_rect *drawn)
{
    struct pvs *s = of(f);
    if (!s || !s->takes) return false;
    s->pic = pic;
    if (!s->img || s->p.failed) return false;
    double iw = cairo_image_surface_get_width(s->img), ih = cairo_image_surface_get_height(s->img);
    double sc = fmin(pic.w / iw, pic.h / ih);
    if (sc > 2.5) sc = 2.5;
    double w = iw * sc, h = ih * sc, x = floor(pic.x + (pic.w - w) / 2);   /* (on whole pixels: a page's letters sharp) */
    cairo_save(cr);
    cairo_translate(cr, x, floor(pic.y));
    cairo_scale(cr, sc, sc);
    cairo_set_source_surface(cr, s->img, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_restore(cr);
    const ui_scheme *k = &ui_scheme_now;
    ui_set_color(cr, k->shadow);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, floor(x) - 0.5, floor(pic.y) - 0.5, ceil(w) + 1, ceil(h) + 1);
    cairo_stroke(cr);
    if (!s->p.playing && !s->p.pages) {   /* not playing: the play mark on it (pages: none) */
        double r = fmin(28, fmin(w, h) / 4), cx = x + w / 2, cy = pic.y + h / 2;
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.45);
        cairo_fill_preserve(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.9);
        cairo_set_line_width(cr, fmax(2, r / 9));
        cairo_stroke(cr);
        cairo_move_to(cr, cx - r * 0.35, cy - r * 0.5);
        cairo_line_to(cr, cx - r * 0.35, cy + r * 0.5);
        cairo_line_to(cr, cx + r * 0.55, cy);
        cairo_close_path(cr);
        cairo_fill(cr);
    }
    s->pic = (ui_rect){ x, pic.y, w, h };
    *drawn = s->pic;
    return true;
}

static void fmt_time(char *out, size_t n, int64_t ms)
{
    if (ms < 0) { snprintf(out, n, "-:--"); return; }
    int t = (int)(ms / 1000);
    if (t >= 3600) snprintf(out, n, "%d:%02d:%02d", t / 3600, t / 60 % 60, t % 60);
    else snprintf(out, n, "%d:%02d", t / 60, t % 60);
}

void preview_bar(struct folder *f, cairo_t *cr, ui_rect bar)
{
    struct pvs *s = of(f);
    if (!s || !s->takes) return;
    const ui_scheme *k = &ui_scheme_now;
    s->bar = bar;
    if (s->pic.w <= 0) s->pic = (ui_rect){ bar.x, bar.y, bar.w, 0 };
    if (s->p.failed) {
        char m[300];
        snprintf(m, sizeof m, "%s: %s.", s->p.pages ? "Not shown" : "Not played", s->p.why[0] ? s->p.why : "the preview plug-in stopped");
        ui_set_color(cr, k->shadow);
        double tw = ui_text_width(UI_FONT_REGULAR, m);
        ui_text_draw(cr, UI_FONT_REGULAR, bar.x + fmax(0, (bar.w - tw) / 2), bar.y + (bar.h - ui_font_line_h(UI_FONT_REGULAR)) / 2 + ui_text_ascent(), m, bar.w);
        s->btn = s->track = (ui_rect){ 0 };
        return;
    }
    s->prev = s->next = (ui_rect){ 0 };
    if (s->p.pages) {   /* (0.12) pages: the page before, "3 of 12", the next; one page: no bar */
        s->btn = s->track = (ui_rect){ 0 };
        if (s->p.pages < 2) return;
        int page = (int)(s->p.pos < 0 ? 0 : s->p.pos >= s->p.pages ? s->p.pages - 1 : s->p.pos);
        char t[48], widest[48];
        snprintf(t, sizeof t, "%d of %d", page + 1, s->p.pages);
        snprintf(widest, sizeof widest, "%d of %d", s->p.pages, s->p.pages);   /* (the buttons stay where they are) */
        double bh = bar.h - 4, bw = bh + 6, tw = ui_text_width(UI_FONT_REGULAR, widest) + 20;
        double x0 = floor(bar.x + (bar.w - (2 * bw + tw)) / 2), cy = bar.y + 2 + bh / 2, g = bh * 0.28;
        s->prev = (ui_rect){ x0, bar.y + 2, bw, bh };
        s->next = (ui_rect){ x0 + bw + tw, bar.y + 2, bw, bh };
        ui_draw_button(cr, s->prev, false, false);
        ui_draw_button(cr, s->next, false, false);
        ui_set_color(cr, page > 0 ? k->text : k->shadow);   /* (none before the first: greyed) */
        double cx = s->prev.x + bw / 2;
        cairo_move_to(cr, cx + g * 0.6, cy - g);
        cairo_line_to(cr, cx + g * 0.6, cy + g);
        cairo_line_to(cr, cx - g * 0.9, cy);
        cairo_close_path(cr);
        cairo_fill(cr);
        ui_set_color(cr, page < s->p.pages - 1 ? k->text : k->shadow);
        cx = s->next.x + bw / 2;
        cairo_move_to(cr, cx - g * 0.6, cy - g);
        cairo_line_to(cr, cx - g * 0.6, cy + g);
        cairo_line_to(cr, cx + g * 0.9, cy);
        cairo_close_path(cr);
        cairo_fill(cr);
        ui_set_color(cr, k->text);
        double w = ui_text_width(UI_FONT_REGULAR, t);
        ui_text_draw(cr, UI_FONT_REGULAR, x0 + bw + (tw - w) / 2, bar.y + (bar.h - ui_font_line_h(UI_FONT_REGULAR)) / 2 + ui_text_ascent(), t, w + 1);
        return;
    }
    /* play or pause */
    double bh = bar.h - 4, bw = bh + 6;
    s->btn = (ui_rect){ bar.x, bar.y + 2, bw, bh };
    ui_draw_button(cr, s->btn, false, false);
    ui_set_color(cr, k->text);
    double cx = s->btn.x + bw / 2, cy = s->btn.y + bh / 2, g = bh * 0.28;
    if (s->p.playing) {
        cairo_rectangle(cr, cx - g * 0.8, cy - g, g * 0.55, 2 * g);
        cairo_rectangle(cr, cx + g * 0.25, cy - g, g * 0.55, 2 * g);
    } else {
        cairo_move_to(cr, cx - g * 0.6, cy - g);
        cairo_line_to(cr, cx - g * 0.6, cy + g);
        cairo_line_to(cr, cx + g * 0.9, cy);
        cairo_close_path(cr);
    }
    cairo_fill(cr);
    /* the time */
    int64_t pos = s->drag ? s->drag_pos : s->p.pos;
    char a[24], b[24], t[56];
    fmt_time(a, sizeof a, pos);
    fmt_time(b, sizeof b, s->p.len);
    snprintf(t, sizeof t, "%s / %s", a, b);
    double tw = ui_text_width(UI_FONT_REGULAR, t);
    ui_set_color(cr, k->text);
    ui_text_draw(cr, UI_FONT_REGULAR, bar.x + bar.w - tw, bar.y + (bar.h - ui_font_line_h(UI_FONT_REGULAR)) / 2 + ui_text_ascent(), t, tw + 1);
    /* the position: a groove, the part played, the thumb */
    double tx0 = s->btn.x + bw + 10, tx1 = bar.x + bar.w - tw - 12;
    if (tx1 - tx0 < 20) { s->track = (ui_rect){ 0 }; return; }
    s->track = (ui_rect){ tx0, bar.y, tx1 - tx0, bar.h };
    ui_rect groove = { tx0, cy - 3, tx1 - tx0, 6 };
    ui_fill(cr, groove, k->client_bg);
    ui_draw_sunken(cr, groove);
    double fr = s->p.len > 0 ? fmin(1, fmax(0, (double)pos / (double)s->p.len)) : 0;
    double fx = tx0 + 2 + (tx1 - tx0 - 4) * fr;
    if (fx > tx0 + 2) ui_fill(cr, (ui_rect){ tx0 + 2, cy - 1, fx - tx0 - 2, 2 }, k->selection);
    ui_rect th = { fx - 5, cy - bh / 2 + 2, 10, bh - 4 };
    ui_draw_button(cr, th, false, false);
}

static int64_t pos_at(struct pvs *s, double x)
{
    if (s->p.len <= 0 || s->track.w <= 4) return 0;
    double fr = (x - s->track.x - 2) / (s->track.w - 4);
    fr = fmin(1, fmax(0, fr));
    return (int64_t)(fr * (double)s->p.len);
}

static void toggle(struct pvs *s)
{
    if (s->p.failed || s->p.fd < 0 || s->p.pages) return;
    bool play = !s->p.playing;
    if (play)   /* one playing at a time */
        for (int i = 0; i < MAX_PV; i++)
            if (&pv[i] != s && pv[i].takes && pv[i].p.playing) { pvproc_play(&pv[i].p, false); damage(&pv[i]); }
    pvproc_play(&s->p, play);
    damage(s);
}

bool preview_pointer(struct folder *f, const ui_pointer_event *e)
{
    struct pvs *s = of(f);
    if (!s || !s->takes || s->p.failed) return false;
    if (s->drag) {
        if (e->kind == UI_MOTION || e->kind == UI_RELEASE) {
            s->drag_pos = pos_at(s, e->x);
            double now = ui_now_ms();
            if (e->kind == UI_RELEASE || now - s->last_seek >= 100) { pvproc_seek(&s->p, s->drag_pos); s->last_seek = now; }
            if (e->kind == UI_RELEASE) s->drag = false;
            damage(s);
        }
        return true;
    }
    if (e->kind != UI_PRESS || e->button != UI_BTN1) return false;
    if (s->p.pages) {   /* (0.12) a document: the page before, the next */
        bool back = s->prev.w > 0 && ui_rect_has(s->prev, e->x, e->y), on = s->next.w > 0 && ui_rect_has(s->next, e->x, e->y);
        if (!back && !on) return false;
        int64_t to = s->p.pos + (on ? 1 : -1);
        if (to >= 0 && to < s->p.pages) { pvproc_seek(&s->p, to); damage(s); }
        return true;
    }
    if (ui_rect_has(s->btn, e->x, e->y) || (s->img && ui_rect_has(s->pic, e->x, e->y))) { toggle(s); return true; }
    if (s->track.w > 0 && ui_rect_has(s->track, e->x, e->y)) {
        s->drag = true;
        s->drag_pos = pos_at(s, e->x);
        pvproc_seek(&s->p, s->drag_pos);
        s->last_seek = ui_now_ms();
        damage(s);
        return true;
    }
    return false;
}

bool preview_key(struct folder *f, const ui_key_event *e)
{
    struct pvs *s = of(f);
    if (!s || !s->takes || s->p.failed || e->sym != XKB_KEY_space || (e->mods & (UI_MOD_CTRL | UI_MOD_ALT | UI_MOD_SHIFT))) return false;
    if (ui_container_renaming(f->cont) || ui_container_typing(f->cont)) return false;
    toggle(s);
    return true;
}

void preview_end(struct folder *f)
{
    struct pvs *s = of(f);
    if (s) stop(s);
}
