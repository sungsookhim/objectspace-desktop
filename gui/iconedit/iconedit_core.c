/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Icon Editor's pictures (0.9 step 8): see iconedit_core.h. */
#define _GNU_SOURCE
#include "iconedit_core.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <librsvg/rsvg.h>

#include "osdicon.h"

const int ie_sizes[IE_NSIZES] = { 256, 128, 96, 64, 48, 32, 24, 16 };

int ie_index(int px)
{
    for (int i = 0; i < IE_NSIZES; i++) if (ie_sizes[i] == px) return i;
    return -1;
}

static cairo_surface_t *blank(int px)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
    cairo_t *cr = cairo_create(s);   /* (cleared: transparent) */
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    return s;
}

void ie_init(ie_doc *d)
{
    for (int i = 0; i < IE_NSIZES; i++) { d->img[i] = blank(ie_sizes[i]); d->have[i] = false; }
}

void ie_free(ie_doc *d)
{
    for (int i = 0; i < IE_NSIZES; i++) {
        if (d->img[i]) cairo_surface_destroy(d->img[i]);
        d->img[i] = NULL;
        d->have[i] = false;
    }
}

void ie_copy(ie_doc *dst, const ie_doc *src)
{
    ie_free(dst);
    for (int i = 0; i < IE_NSIZES; i++) {
        int px = ie_sizes[i];
        dst->img[i] = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
        cairo_surface_flush(src->img[i]);
        memcpy(cairo_image_surface_get_data(dst->img[i]), cairo_image_surface_get_data(src->img[i]),
               (size_t)cairo_image_surface_get_stride(src->img[i]) * px);
        cairo_surface_mark_dirty(dst->img[i]);
        dst->have[i] = src->have[i];
    }
}

/* ------------------------------------------------------------ pixels */

static uint32_t *row(const ie_doc *d, int i, int y)
{
    return (uint32_t *)(cairo_image_surface_get_data(d->img[i]) + (size_t)y * cairo_image_surface_get_stride(d->img[i]));
}

uint32_t ie_get(const ie_doc *d, int i, int x, int y)
{
    int px = ie_sizes[i];
    if (x < 0 || y < 0 || x >= px || y >= px) return 0;
    uint32_t p = row(d, i, y)[x];
    unsigned a = p >> 24;
    if (!a) return 0;
    unsigned r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
    if (a < 255) { r = (r * 255 + a / 2) / a; g = (g * 255 + a / 2) / a; b = (b * 255 + a / 2) / a; }
    return (uint32_t)a << 24 | (r > 255 ? 255 : r) << 16 | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b);
}

static uint32_t premul(uint32_t c)
{
    unsigned a = c >> 24;
    if (a == 255) return c;
    if (!a) return 0;
    unsigned r = ((c >> 16) & 255) * a / 255, g = ((c >> 8) & 255) * a / 255, b = (c & 255) * a / 255;
    return (uint32_t)a << 24 | r << 16 | g << 8 | b;
}

void ie_set(ie_doc *d, int i, int x, int y, uint32_t c)
{
    int px = ie_sizes[i];
    if (x < 0 || y < 0 || x >= px || y >= px) return;
    cairo_surface_flush(d->img[i]);
    row(d, i, y)[x] = premul(c);
    cairo_surface_mark_dirty(d->img[i]);
    d->have[i] = true;
}

void ie_line(ie_doc *d, int i, int x0, int y0, int x1, int y1, uint32_t c)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (;;) {   /* (Bresenham's) */
        ie_set(d, i, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

void ie_rect(ie_doc *d, int i, int x0, int y0, int x1, int y1, uint32_t c)
{
    ie_line(d, i, x0, y0, x1, y0, c);
    ie_line(d, i, x1, y0, x1, y1, c);
    ie_line(d, i, x1, y1, x0, y1, c);
    ie_line(d, i, x0, y1, x0, y0, c);
}

void ie_ellipse(ie_doc *d, int i, int x0, int y0, int x1, int y1, uint32_t c)
{
    /* (Zingl's: an ellipse in a rectangle, any size, no gaps) */
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    long a = x1 - x0, b = y1 - y0, b1 = b & 1;
    double dx = 4 * (1.0 - a) * b * b, dy = 4.0 * (b1 + 1) * a * a, err = dx + dy + b1 * a * a, e2;
    y0 += (int)((b + 1) / 2);
    y1 = y0 - (int)b1;
    a = 8 * a * a;
    b1 = 8 * b * b;
    do {
        ie_set(d, i, x1, y0, c);
        ie_set(d, i, x0, y0, c);
        ie_set(d, i, x0, y1, c);
        ie_set(d, i, x1, y1, c);
        e2 = 2 * err;
        if (e2 <= dy) { y0++; y1--; err += dy += a; }
        if (e2 >= dx || 2 * err > dy) { x0++; x1--; err += dx += b1; }
    } while (x0 <= x1);
    while (y0 - y1 <= b) {   /* (a flat one's tips) */
        ie_set(d, i, x0 - 1, y0, c);
        ie_set(d, i, x1 + 1, y0++, c);
        ie_set(d, i, x0 - 1, y1, c);
        ie_set(d, i, x1 + 1, y1--, c);
    }
}

void ie_fill(ie_doc *d, int i, int x, int y, uint32_t c)
{
    int px = ie_sizes[i];
    if (x < 0 || y < 0 || x >= px || y >= px) return;
    uint32_t was = ie_get(d, i, x, y);
    if (was == c) return;
    int *stack = malloc(sizeof(int) * 2 * px * px * 4 + 2 * sizeof(int)), n = 0;
    if (!stack) return;
    stack[n++] = x;
    stack[n++] = y;
    while (n) {
        int py = stack[--n], qx = stack[--n];
        if (qx < 0 || py < 0 || qx >= px || py >= px || ie_get(d, i, qx, py) != was) continue;
        ie_set(d, i, qx, py, c);
        int nb[4][2] = { { qx + 1, py }, { qx - 1, py }, { qx, py + 1 }, { qx, py - 1 } };
        for (int k = 0; k < 4; k++) { stack[n++] = nb[k][0]; stack[n++] = nb[k][1]; }
    }
    free(stack);
}

void ie_clear(ie_doc *d, int i)
{
    cairo_surface_destroy(d->img[i]);
    d->img[i] = blank(ie_sizes[i]);
    d->have[i] = false;
}

void ie_move(ie_doc *d, int i, int x0, int y0, int x1, int y1, int dx, int dy)
{
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    uint32_t *buf = malloc(sizeof(uint32_t) * w * h);
    if (!buf) return;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) { buf[y * w + x] = ie_get(d, i, x0 + x, y0 + y); ie_set(d, i, x0 + x, y0 + y, 0); }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (buf[y * w + x]) ie_set(d, i, x0 + x + dx, y0 + y + dy, buf[y * w + x]);
    free(buf);
    d->have[i] = true;
}

/* src scaled into a new px x px picture: a whole multiple averaged n x n
 * (as osdicon's rule 3), else smoothly */
static cairo_surface_t *scaled(cairo_surface_t *src, int px)
{
    int sp = cairo_image_surface_get_width(src);
    cairo_surface_t *o = blank(px);
    cairo_t *cr = cairo_create(o);
    cairo_scale(cr, (double)px / sp, (double)px / sp);
    cairo_set_source_surface(cr, src, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), sp > px ? CAIRO_FILTER_BEST : (sp * 2 <= px && px % sp == 0 ? CAIRO_FILTER_NEAREST : CAIRO_FILTER_GOOD));
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_flush(o);
    return o;
}

void ie_make_from(ie_doc *d, int dst, int src)
{
    if (dst == src) return;
    cairo_surface_flush(d->img[src]);
    cairo_surface_t *o = scaled(d->img[src], ie_sizes[dst]);
    cairo_surface_destroy(d->img[dst]);
    d->img[dst] = o;
    d->have[dst] = true;
}

void ie_color_text(uint32_t c, char *out, size_t n)
{
    if ((c >> 24) == 255) snprintf(out, n, "#%06X", c & 0xFFFFFF);
    else snprintf(out, n, "#%08X", c);
}

/* ------------------------------------------------------------ files */

static bool ends(const char *s, const char *suffix)
{
    size_t l = strlen(s), k = strlen(suffix);
    return l >= k && !strcasecmp(s + l - k, suffix);
}

bool ie_load(ie_doc *d, const char *path, char *err, size_t errn)
{
    osdicon *w = osdicon_open(path);
    if (!w) { snprintf(err, errn, "%s is not an icon package or a PNG that can be read", path); return false; }
    int sz[64];
    size_t n = osdicon_sizes(w, sz, 64);
    ie_doc nd;
    ie_init(&nd);
    bool any = false;
    for (size_t k = 0; k < n; k++) {
        int i = ie_index(sz[k]), how = 0;
        if (i < 0) continue;
        cairo_surface_t *s = osdicon_render(w, sz[k], &how);
        if (!s) continue;
        cairo_surface_destroy(nd.img[i]);
        nd.img[i] = s;
        nd.have[i] = true;
        any = true;
    }
    if (!any) {   /* (none of ours: each standard size made from what it has) */
        for (int k = 0; k < 5; k++) {
            int i = ie_index(osdicon_standard[k]), how = 0;
            cairo_surface_t *s = osdicon_render(w, osdicon_standard[k], &how);
            if (i < 0 || !s) { if (s) cairo_surface_destroy(s); continue; }
            cairo_surface_destroy(nd.img[i]);
            nd.img[i] = s;
            nd.have[i] = any = true;
        }
    }
    osdicon_free(w);
    if (!any) { ie_free(&nd); snprintf(err, errn, "%s has no pictures", path); return false; }
    ie_free(d);
    *d = nd;
    return true;
}

bool ie_save(const ie_doc *d, const char *path, char *err, size_t errn)
{
    const char *tmp = getenv("TMPDIR");
    char tdir[PATH_MAX];
    snprintf(tdir, sizeof tdir, "%s/osd-iconedit-XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(tdir)) { snprintf(err, errn, "no room for the pictures: %s", strerror(errno)); return false; }
    char files[IE_NSIZES][PATH_MAX];
    const char *in[IE_NSIZES];
    size_t n = 0;
    bool ok = true;
    for (int i = 0; i < IE_NSIZES && ok; i++) {
        if (!d->have[i]) continue;
        snprintf(files[n], PATH_MAX, "%s/%d.png", tdir, ie_sizes[i]);
        cairo_surface_flush(d->img[i]);
        ok = cairo_surface_write_to_png(d->img[i], files[n]) == CAIRO_STATUS_SUCCESS;
        in[n] = files[n];
        n++;
    }
    if (!n) { rmdir(tdir); snprintf(err, errn, "nothing is drawn: no size to save"); return false; }
    char tmpout[PATH_MAX + 8];
    snprintf(tmpout, sizeof tmpout, "%s.part", path);
    if (ok && osdicon_pack(in, n, tmpout, err, errn) != 0) ok = false;
    else if (!ok) snprintf(err, errn, "a picture could not be written");
    if (ok && rename(tmpout, path) != 0) { snprintf(err, errn, "%s: %s", path, strerror(errno)); ok = false; }
    if (!ok) unlink(tmpout);
    for (size_t k = 0; k < n; k++) unlink(files[k]);
    rmdir(tdir);
    return ok;
}

bool ie_import(ie_doc *d, const char *path, char *err, size_t errn)
{
    if (ends(path, ".svg")) {
        GError *ge = NULL;
        RsvgHandle *h = rsvg_handle_new_from_file(path, &ge);
        if (!h) {
            snprintf(err, errn, "%s cannot be read: %s", path, ge ? ge->message : "not an SVG");
            if (ge) g_error_free(ge);
            return false;
        }
        for (int i = 0; i < IE_NSIZES; i++) {   /* drawn at each size: sharp at every one */
            int px = ie_sizes[i];
            cairo_surface_t *s = blank(px);
            cairo_t *cr = cairo_create(s);
            RsvgRectangle vp = { 0, 0, px, px };
            rsvg_handle_render_document(h, cr, &vp, NULL);
            cairo_destroy(cr);
            cairo_surface_flush(s);
            cairo_surface_destroy(d->img[i]);
            d->img[i] = s;
            d->have[i] = true;
        }
        g_object_unref(h);
        return true;
    }
    cairo_surface_t *in = cairo_image_surface_create_from_png(path);
    if (cairo_surface_status(in) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(in);
        snprintf(err, errn, "%s is not a PNG or an SVG that can be read", path);
        return false;
    }
    int w = cairo_image_surface_get_width(in), h = cairo_image_surface_get_height(in), side = w > h ? w : h;
    cairo_surface_t *sq = blank(side);   /* (not square: centred on a square) */
    cairo_t *cr = cairo_create(sq);
    cairo_set_source_surface(cr, in, (side - w) / 2.0, (side - h) / 2.0);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(in);
    for (int i = 0; i < IE_NSIZES; i++) {
        cairo_surface_t *s = scaled(sq, ie_sizes[i]);
        cairo_surface_destroy(d->img[i]);
        d->img[i] = s;
        d->have[i] = true;
    }
    cairo_surface_destroy(sq);
    return true;
}

bool ie_export_png(const ie_doc *d, int i, const char *path, char *err, size_t errn)
{
    cairo_surface_flush(d->img[i]);
    if (cairo_surface_write_to_png(d->img[i], path) != CAIRO_STATUS_SUCCESS) {
        snprintf(err, errn, "%s cannot be written", path);
        return false;
    }
    return true;
}
