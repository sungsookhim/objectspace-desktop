/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * The Icon Editor's pictures (0.9 step 8), without its window: an icon's
 * sizes (256, 128, 96, 64, 48, 32, 24, 16; each there or not), drawn on
 * pixel by pixel, made from one another, imported from a PNG or an SVG
 * (drawn at each size), read from and saved to an icon package
 * (.osdicon, gui/shell/osdicon.h: the standard sizes missing made from
 * the largest when saved). Colours are 0xAARRGGBB, not premultiplied.
 */
#ifndef OSD_ICONEDIT_CORE_H
#define OSD_ICONEDIT_CORE_H

#include <cairo.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IE_NSIZES 8
extern const int ie_sizes[IE_NSIZES];   /* largest first */

typedef struct {
    cairo_surface_t *img[IE_NSIZES];    /* ARGB32, px x px */
    bool have[IE_NSIZES];
} ie_doc;

/* The index of a size, or -1. */
int ie_index(int px);

void ie_init(ie_doc *d);                /* every size empty, none there */
void ie_free(ie_doc *d);
void ie_copy(ie_doc *dst, const ie_doc *src);   /* (undo: a whole copy; dst freed first if it had any) */

/* A package or a PNG read in: its sizes that are ours exactly; a PNG of
 * another size (or a package with none of ours) made into all the
 * standard ones. False, with the reason, when it cannot be read. */
bool ie_load(ie_doc *d, const char *path, char *err, size_t errn);
/* Saved as a package (the sizes there; the standard ones missing made
 * from the largest). False, with the reason. */
bool ie_save(const ie_doc *d, const char *path, char *err, size_t errn);
/* A PNG or an SVG made into every size (an SVG drawn at each; a PNG
 * scaled), all of them there after. False, with the reason. */
bool ie_import(ie_doc *d, const char *path, char *err, size_t errn);
/* One size as a PNG. */
bool ie_export_png(const ie_doc *d, int i, const char *path, char *err, size_t errn);

uint32_t ie_get(const ie_doc *d, int i, int x, int y);   /* 0 outside */
void ie_set(ie_doc *d, int i, int x, int y, uint32_t c);   /* (outside: nothing) */
/* The shapes, one pixel wide, as they are drawn at small sizes: no
 * smoothing. */
void ie_line(ie_doc *d, int i, int x0, int y0, int x1, int y1, uint32_t c);
void ie_rect(ie_doc *d, int i, int x0, int y0, int x1, int y1, uint32_t c);
void ie_ellipse(ie_doc *d, int i, int x0, int y0, int x1, int y1, uint32_t c);
/* The area of (x, y)'s colour around it (four ways) in c. */
void ie_fill(ie_doc *d, int i, int x, int y, uint32_t c);
/* Size dst made from size src (scaled smoothly; a whole multiple averaged). */
void ie_make_from(ie_doc *d, int dst, int src);
void ie_clear(ie_doc *d, int i);   /* transparent, and not there */

/* Pixels moved: the rectangle (x0, y0)-(x1, y1) (inclusive) lifted out
 * (transparent where it was) and put down dx, dy away. */
void ie_move(ie_doc *d, int i, int x0, int y0, int x1, int y1, int dx, int dy);

/* "#RRGGBB" (or "#AARRGGBB" when not opaque) of a colour. */
void ie_color_text(uint32_t c, char *out, size_t n);

#endif
