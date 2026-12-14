/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Fonts (0.12 step 5): Objectspace's preview plug-in for font files
 * (sdk/osd_preview.h), through FreeType and HarfBuzz, drawn with cairo. One
 * page, black on white, as wide as the room (narrower in a low one, so
 * that the lines fit): the font's name in itself, a sample line at three
 * sizes, a line in the user's language where the font has its letters
 * (LANG: Korean, Japanese, Chinese, Cyrillic, Greek), then the capitals,
 * the small letters and the digits. A font without Latin letters (symbols):
 * its first glyphs in rows instead. Its info: "font" (family and style),
 * "glyphs" (how many), "scripts" (those it has letters of).
 */
#include <cairo-ft.h>
#include <cairo.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb-ft.h>
#include <hb.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "osd_preview.h"

struct fv { FT_Library lib; FT_Face face; hb_font_t *hb; cairo_font_face_t *cf; };

/* The next character of UTF-8 text (0 at its end). */
static unsigned next_char(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    unsigned c = *p;
    if (!c) return 0;
    int n = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
    if (n) c &= 0x3f >> n;
    p++;
    while (n-- > 0 && (*p & 0xc0) == 0x80) c = c << 6 | (*p++ & 0x3f);
    *s = (const char *)p;
    return c;
}

/* The font has every letter of the text (spaces aside). */
static bool has_all(FT_Face face, const char *text)
{
    for (unsigned c; (c = next_char(&text));)
        if (c != ' ' && !FT_Get_Char_Index(face, c)) return false;
    return true;
}

static bool set_px(struct fv *v, double px)
{
    FT_Face f = v->face;
    if (FT_IS_SCALABLE(f)) {
        if (FT_Set_Char_Size(f, (FT_F26Dot6)(px * 64), 0, 72, 72)) return false;
    } else {   /* a bitmap font: its size nearest */
        if (f->num_fixed_sizes <= 0) return false;
        int best = 0;
        for (int i = 1; i < f->num_fixed_sizes; i++)
            if (abs(f->available_sizes[i].height - (int)px) < abs(f->available_sizes[best].height - (int)px)) best = i;
        if (FT_Select_Size(f, best)) return false;
    }
    hb_ft_font_changed(v->hb);
    return true;
}

/* A line of text shaped at px: its glyphs (freed by the caller) and width. */
static cairo_glyph_t *shape(struct fv *v, const char *text, double px, int *n, double *width)
{
    *n = 0;
    *width = 0;
    if (!set_px(v, px)) return NULL;
    hb_buffer_t *b = hb_buffer_create();
    hb_buffer_add_utf8(b, text, -1, 0, -1);
    hb_buffer_guess_segment_properties(b);
    hb_shape(v->hb, b, NULL, 0);
    unsigned cnt = 0;
    hb_glyph_info_t *gi = hb_buffer_get_glyph_infos(b, &cnt);
    hb_glyph_position_t *gp = hb_buffer_get_glyph_positions(b, &cnt);
    cairo_glyph_t *g = calloc(cnt ? cnt : 1, sizeof *g);
    double x = 0;
    for (unsigned i = 0; i < cnt; i++) {
        g[i].index = gi[i].codepoint;
        g[i].x = x + gp[i].x_offset / 64.0;
        g[i].y = -gp[i].y_offset / 64.0;
        x += gp[i].x_advance / 64.0;
    }
    hb_buffer_destroy(b);
    *n = (int)cnt;
    *width = x;
    return g;
}

/* A line drawn at (x, *y), at px or smaller to fit w; *y moved below it.
 * Not drawn (and *y kept) when it would pass bottom. */
static void line(struct fv *v, cairo_t *cr, const char *text, double px, double x, double w, double *y, double bottom)
{
    int n;
    double tw;
    cairo_glyph_t *g = shape(v, text, px, &n, &tw);
    if (g && tw > w && FT_IS_SCALABLE(v->face)) {   /* too wide: smaller */
        free(g);
        px = px * w / tw;
        if (px < 5) return;
        g = shape(v, text, px, &n, &tw);
    }
    if (!g) return;
    double lh = FT_IS_SCALABLE(v->face) ? px * 1.3 : v->face->size->metrics.height / 64.0;
    double asc = v->face->size->metrics.ascender / 64.0;
    if (asc <= 0 || asc > lh) asc = lh * 0.78;
    if (*y + lh <= bottom) {
        for (int i = 0; i < n; i++) { g[i].x += x; g[i].y += *y + asc; }
        cairo_set_font_size(cr, FT_IS_SCALABLE(v->face) ? px : v->face->size->metrics.y_ppem);
        cairo_save(cr);
        cairo_rectangle(cr, x, *y - lh, w, lh * 3);
        cairo_clip(cr);
        cairo_show_glyphs(cr, g, n);
        cairo_restore(cr);
        *y += lh;
    }
    free(g);
}

/* A font without Latin letters: its glyphs from the first, in rows. */
static void glyph_rows(struct fv *v, cairo_t *cr, double px, double x, double w, double *y, double bottom)
{
    if (!set_px(v, px)) return;
    double cell = px * 1.5, asc = px * 1.1;
    cairo_set_font_size(cr, FT_IS_SCALABLE(v->face) ? px : v->face->size->metrics.y_ppem);
    long gid = 1;   /* (0: the missing glyph's box) */
    while (*y + cell <= bottom && gid < v->face->num_glyphs) {
        for (double cx = x; cx + cell <= x + w && gid < v->face->num_glyphs; cx += cell, gid++) {
            cairo_glyph_t g = { (unsigned long)gid, cx, *y + asc };
            cairo_show_glyphs(cr, &g, 1);
        }
        *y += cell;
    }
}

static const struct { const char *lang, *text; } own_lines[] = {
    { "ko", "다람쥐 헌 쳇바퀴에 타고파" },
    { "ja", "いろはにほへと ちりぬるを" },
    { "zh", "天地玄黄 宇宙洪荒 日月盈昃" },
    { "ru", "Съешь же ещё этих мягких французских булок" },
    { "uk", "Чуєш їх, доцю, га? Кумедна ж ти, прощайся без ґольфів" },
    { "bg", "Жълтата дюля беше щастлива, че пухът, който цъфна, замръзна" },
    { "el", "Ξεσκεπάζω την ψυχοφθόρα βδελυγμία" },
};

static const struct { const char *name; unsigned letter; } scripts[] = {
    { "Latin", 'A' }, { "Greek", 0x3b1 }, { "Cyrillic", 0x431 }, { "Armenian", 0x561 }, { "Hebrew", 0x5d0 },
    { "Arabic", 0x628 }, { "Devanagari", 0x915 }, { "Thai", 0xe01 }, { "Georgian", 0x10d0 }, { "Hangul", 0xac00 },
    { "Kana", 0x3042 }, { "Han", 0x4e2d }, { "Symbols", 0x2192 },
};

static void close_font(struct fv *v)
{
    if (v->cf) cairo_font_face_destroy(v->cf);
    if (v->hb) hb_font_destroy(v->hb);
    if (v->face) FT_Done_Face(v->face);
    if (v->lib) FT_Done_FreeType(v->lib);
    free(v);
}

static void *fv_open(osd_preview_host *host, const char *path, int max_w, int max_h)
{
    struct fv *v = calloc(1, sizeof *v);
    osd_preview_info(host, "pages", "1");   /* (a still: no play mark, no bar; not shown rather than not played) */
    if (FT_Init_FreeType(&v->lib) || FT_New_Face(v->lib, path, 0, &v->face)) {
        osd_preview_failed(host, "it is not a font that can be read");
        close_font(v);
        return NULL;
    }
    FT_Face f = v->face;
    v->hb = hb_ft_font_create_referenced(f);
    v->cf = cairo_ft_font_face_create_for_ft_face(f, 0);
    if (!set_px(v, 16)) {
        osd_preview_failed(host, "the font has no size that can be shown");
        close_font(v);
        return NULL;
    }
    /* what it is */
    char name[256], num[64], sc[256] = "";
    const char *fam = f->family_name && f->family_name[0] ? f->family_name : "(no name)";
    const char *sty = f->style_name && strcmp(f->style_name, "Regular") ? f->style_name : "";
    snprintf(name, sizeof name, "%s%s%s", fam, *sty ? " " : "", sty);
    osd_preview_info(host, "font", name);
    snprintf(num, sizeof num, "%ld", (long)f->num_glyphs);
    osd_preview_info(host, "glyphs", num);
    for (size_t i = 0; i < sizeof scripts / sizeof *scripts; i++)
        if (FT_Get_Char_Index(f, scripts[i].letter) && strlen(sc) + strlen(scripts[i].name) + 3 < sizeof sc) {
            if (sc[0]) strcat(sc, ", ");
            strcat(sc, scripts[i].name);
        }
    if (sc[0]) osd_preview_info(host, "scripts", sc);

    /* the page: as wide as the room, as tall as its lines (the room's at most) */
    int w = max_w < 64 ? 64 : max_w, hmax = max_h < 64 ? 64 : max_h;
    if (w > hmax * 420 / 250) w = hmax * 420 / 250;   /* (a wide, low room: narrower, so that its lines all fit) */
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, hmax);
    cairo_t *cr = cairo_create(s);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_set_font_face(cr, v->cf);
    double u = w / 420.0, m = 12 * u, tw = w - 2 * m, y = m, bottom = hmax - m / 2;
    bool latin = has_all(f, "The quick brown fox jumps over the lazy dog");
    if (latin && has_all(f, name)) {
        line(v, cr, name, 30 * u, m, tw, &y, bottom);
        y += 6 * u;
        cairo_set_source_rgb(cr, 0.6, 0.6, 0.6);
        cairo_rectangle(cr, (int)m, (int)y, (int)tw, u < 1.5 ? 1 : (int)(u + 0.5));   /* (whole pixels: a sharp rule) */
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        y += 8 * u;
    }
    const char *lang = getenv("LC_ALL");
    if (!lang || !*lang) lang = getenv("LC_CTYPE");
    if (!lang || !*lang) lang = getenv("LANG");
    const char *own = NULL;
    for (size_t i = 0; lang && i < sizeof own_lines / sizeof *own_lines; i++)
        if (!strncmp(lang, own_lines[i].lang, 2) && has_all(f, own_lines[i].text)) own = own_lines[i].text;
    if (own) { line(v, cr, own, 22 * u, m, tw, &y, bottom); y += 4 * u; }
    if (latin) {
        static const double sizes[] = { 12, 18, 26 };
        for (int i = 0; i < 3; i++) line(v, cr, "The quick brown fox jumps over the lazy dog", sizes[i] * u, m, tw, &y, bottom);
        y += 6 * u;
        line(v, cr, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", 20 * u, m, tw, &y, bottom);
        line(v, cr, "abcdefghijklmnopqrstuvwxyz", 20 * u, m, tw, &y, bottom);
        if (has_all(f, "0123456789")) line(v, cr, "0123456789 .,:;!?()&@", 20 * u, m, tw, &y, bottom);
    } else glyph_rows(v, cr, 24 * u, m, tw, &y, bottom);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    int h = (int)(y + m);
    if (h > hmax) h = hmax;
    if (h < 16) h = 16;
    osd_preview_frame(host, w, h, cairo_image_surface_get_stride(s), cairo_image_surface_get_data(s));
    osd_preview_state(host, 0, 0, 1);
    cairo_surface_destroy(s);
    return v;
}

static void fv_none(void *self) { (void)self; }
static void fv_seek(void *self, int64_t page) { (void)self; (void)page; }
static void fv_close(void *self) { close_font(self); }

const osd_preview_plugin osd_preview_v1 = { OSD_PREVIEW_ABI, fv_open, fv_none, fv_none, fv_seek, fv_close };
