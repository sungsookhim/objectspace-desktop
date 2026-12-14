/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Documents' pages (0.12 step 6): Objectspace's preview plug-in for PDF
 * files (sdk/osd_preview.h), through Poppler. It shows pages (its "pages"
 * info): the first at open, the others as seek() asks (the page's number,
 * from 0), each as large as the room given, on white. Its "length": how
 * many pages ("12 pages"); its "title", where the document has one. A
 * document that needs a password, or is none: it cannot be shown.
 */
#include <cairo.h>
#include <math.h>
#include <poppler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "osd_preview.h"

struct dv { osd_preview_host *host; PopplerDocument *doc; int n, mw, mh; };

static void show(struct dv *d, int page)
{
    if (page < 0) page = 0;
    if (page >= d->n) page = d->n - 1;
    PopplerPage *pg = poppler_document_get_page(d->doc, page);
    if (!pg) { osd_preview_failed(d->host, "a page of it cannot be read"); return; }
    double pw = 0, ph = 0;
    poppler_page_get_size(pg, &pw, &ph);
    if (pw < 1 || ph < 1) { pw = 595; ph = 842; }
    double s = fmin(d->mw / pw, d->mh / ph);
    int w = (int)(pw * s), h = (int)(ph * s);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    cairo_t *cr = cairo_create(sf);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    cairo_scale(cr, s, s);
    poppler_page_render(pg, cr);
    cairo_destroy(cr);
    cairo_surface_flush(sf);
    osd_preview_frame(d->host, w, h, cairo_image_surface_get_stride(sf), cairo_image_surface_get_data(sf));
    osd_preview_state(d->host, 0, page, d->n);
    cairo_surface_destroy(sf);
    g_object_unref(pg);
}

static void *dv_open(osd_preview_host *host, const char *path, int max_w, int max_h)
{
    GError *e = NULL;
    char *uri = g_filename_to_uri(path, NULL, NULL);
    PopplerDocument *doc = uri ? poppler_document_new_from_file(uri, NULL, &e) : NULL;
    g_free(uri);
    int n = doc ? poppler_document_get_n_pages(doc) : 0;
    if (!doc || n < 1) {
        char why[300];
        if (e && g_error_matches(e, POPPLER_ERROR, POPPLER_ERROR_ENCRYPTED)) snprintf(why, sizeof why, "it needs a password");
        else if (doc) snprintf(why, sizeof why, "it has no pages");
        else snprintf(why, sizeof why, "it is not a document that can be read");
        osd_preview_info(host, "pages", "1");   /* (not shown, rather than not played) */
        osd_preview_failed(host, why);
        if (e) g_error_free(e);
        if (doc) g_object_unref(doc);
        return NULL;
    }
    struct dv *d = calloc(1, sizeof *d);
    d->host = host;
    d->doc = doc;
    d->n = n;
    d->mw = max_w < 16 ? 16 : max_w;
    d->mh = max_h < 16 ? 16 : max_h;
    char v[64];
    snprintf(v, sizeof v, "%d", n);
    osd_preview_info(host, "pages", v);
    snprintf(v, sizeof v, n == 1 ? "1 page" : "%d pages", n);
    osd_preview_info(host, "length", v);
    char *title = poppler_document_get_title(doc);
    if (title && *title) osd_preview_info(host, "title", title);
    g_free(title);
    show(d, 0);
    return d;
}

static void dv_none(void *self) { (void)self; }
static void dv_seek(void *self, int64_t page) { show(self, (int)page); }

static void dv_close(void *self)
{
    struct dv *d = self;
    g_object_unref(d->doc);
    free(d);
}

const osd_preview_plugin osd_preview_v1 = { OSD_PREVIEW_ABI, dv_open, dv_none, dv_none, dv_seek, dv_close };
