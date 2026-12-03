/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Icon Editor's pictures (gui/iconedit/iconedit_core.h, 0.9 step 8):
 * drawing (pixels, shapes, fill, moving), a size made from another, an
 * SVG drawn at each size, a package saved and read back (pixels), undo's
 * copies. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "check.h"
#include "iconedit_core.h"
#include "osdicon.h"

static char dir[256];
#define RED 0xFFD23A30u
#define INK 0xFF282830u
#define HALF 0x80FF0000u   /* red, half transparent */

TEST(pixels_and_shapes)
{
    ie_doc d;
    ie_init(&d);
    int i = ie_index(32);
    CHECK(i >= 0 && !d.have[i]);
    ie_set(&d, i, 3, 4, RED);
    CHECK(ie_get(&d, i, 3, 4) == RED && d.have[i]);
    ie_set(&d, i, 5, 5, HALF);
    uint32_t h = ie_get(&d, i, 5, 5);
    CHECK((h >> 24) == 0x80 && ((h >> 16) & 255) >= 0xFD);   /* (kept, not premultiplied, give or take rounding) */
    CHECK(ie_get(&d, i, -1, 0) == 0 && ie_get(&d, i, 32, 0) == 0);
    ie_line(&d, i, 0, 10, 31, 10, INK);
    int n = 0;
    for (int x = 0; x < 32; x++) n += ie_get(&d, i, x, 10) == INK;
    CHECK(n == 32);
    ie_rect(&d, i, 2, 12, 9, 20, INK);
    CHECK(ie_get(&d, i, 2, 12) == INK && ie_get(&d, i, 9, 20) == INK && ie_get(&d, i, 5, 16) == 0);
    ie_ellipse(&d, i, 12, 12, 28, 28, INK);
    CHECK(ie_get(&d, i, 20, 12) == INK && ie_get(&d, i, 12, 20) == INK && ie_get(&d, i, 20, 20) == 0);
    /* fill: inside the ellipse, not past it */
    ie_fill(&d, i, 20, 20, RED);
    CHECK(ie_get(&d, i, 20, 20) == RED && ie_get(&d, i, 16, 16) == RED);
    CHECK(ie_get(&d, i, 30, 30) == 0 && ie_get(&d, i, 13, 13) == 0);   /* (not past the ellipse: no gaps) */
    ie_fill(&d, i, 30, 30, INK);   /* the outside, round it */
    CHECK(ie_get(&d, i, 30, 30) == INK && ie_get(&d, i, 0, 31) == INK && ie_get(&d, i, 20, 20) == RED);
    ie_free(&d);
}

TEST(move_and_undo_copies)
{
    ie_doc d, u = { 0 };
    ie_init(&d);
    int i = ie_index(16);
    ie_rect(&d, i, 0, 0, 3, 3, RED);
    ie_copy(&u, &d);   /* (what undo keeps) */
    ie_move(&d, i, 0, 0, 3, 3, 5, 6);
    CHECK(ie_get(&d, i, 0, 0) == 0 && ie_get(&d, i, 5, 6) == RED && ie_get(&d, i, 8, 9) == RED && ie_get(&d, i, 6, 7) == 0);
    CHECK(ie_get(&u, i, 0, 0) == RED && ie_get(&u, i, 5, 6) == 0);   /* the copy as it was */
    ie_copy(&d, &u);
    CHECK(ie_get(&d, i, 0, 0) == RED && d.have[i]);
    ie_clear(&d, i);
    CHECK(!d.have[i] && ie_get(&d, i, 0, 0) == 0);
    ie_free(&d);
    ie_free(&u);
}

TEST(made_from_another)
{
    ie_doc d;
    ie_init(&d);
    int a = ie_index(32), b = ie_index(16), c = ie_index(64);
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) ie_set(&d, a, x, y, x < 16 ? RED : INK);
    ie_make_from(&d, b, a);
    CHECK(d.have[b] && ie_get(&d, b, 2, 8) == RED && ie_get(&d, b, 13, 8) == INK);
    ie_make_from(&d, c, a);   /* (twice as big: each pixel 2 x 2, sharp) */
    CHECK(d.have[c] && ie_get(&d, c, 31, 3) == RED && ie_get(&d, c, 32, 3) == INK);
    ie_free(&d);
}

TEST(svg_at_each_size)
{
    char svg[512];
    snprintf(svg, sizeof svg, "%s/sq.svg", dir);
    FILE *f = fopen(svg, "w");
    fputs("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'>"
          "<rect x='0' y='0' width='8' height='16' fill='#d23a30'/></svg>", f);
    fclose(f);
    ie_doc d;
    ie_init(&d);
    char err[256] = "";
    CHECK(ie_import(&d, svg, err, sizeof err));
    for (int i = 0; i < IE_NSIZES; i++) {
        int px = ie_sizes[i];
        /* each drawn at its size: the left half red to its edge, the right empty */
        CHECK(d.have[i] && ie_get(&d, i, 0, 0) == RED && ie_get(&d, i, px / 2 - 1, px - 1) == RED && ie_get(&d, i, px / 2, 0) == 0);
    }
    CHECK(!ie_import(&d, "/nonexistent.svg", err, sizeof err) && *err);
    ie_free(&d);
}

TEST(saved_and_read_back)
{
    ie_doc d;
    ie_init(&d);
    int a = ie_index(32), b = ie_index(48);
    ie_set(&d, a, 1, 2, RED);
    ie_set(&d, a, 31, 31, HALF);
    ie_set(&d, b, 47, 0, INK);
    char p[512], err[256] = "";
    snprintf(p, sizeof p, "%s/drawn.osdicon", dir);
    CHECK(ie_save(&d, p, err, sizeof err));
    /* the package: its sizes, the standard ones made */
    osdicon *w = osdicon_open(p);
    CHECK(w != NULL);
    int sz[16];
    size_t n = w ? osdicon_sizes(w, sz, 16) : 0;
    bool s256 = false, s48 = false, s24 = false;
    for (size_t k = 0; k < n; k++) { s256 |= sz[k] == 256; s48 |= sz[k] == 48; s24 |= sz[k] == 24; }
    CHECK(s256 && s48 && !s24);
    osdicon_free(w);
    ie_doc r;
    ie_init(&r);
    CHECK(ie_load(&r, p, err, sizeof err));
    CHECK(r.have[a] && ie_get(&r, a, 1, 2) == RED && ie_get(&r, a, 0, 0) == 0);
    uint32_t h = ie_get(&r, a, 31, 31);
    CHECK((h >> 24) == 0x80 && ((h >> 16) & 255) >= 0xFD);
    CHECK(r.have[b] && ie_get(&r, b, 47, 0) == INK);
    CHECK(!r.have[ie_index(24)] && r.have[ie_index(256)]);
    /* nothing drawn: refused, in words */
    ie_doc e;
    ie_init(&e);
    CHECK(!ie_save(&e, p, err, sizeof err) && strstr(err, "nothing"));
    CHECK(!ie_load(&e, "/nonexistent.osdicon", err, sizeof err) && *err);
    ie_free(&e);
    ie_free(&r);
    ie_free(&d);
}

int main(void)
{
    snprintf(dir, sizeof dir, "/tmp/osd-test-iconedit-%d", (int)getpid());
    mkdir(dir, 0755);
    RUN(pixels_and_shapes);
    RUN(move_and_undo_copies);
    RUN(made_from_another);
    RUN(svg_at_each_size);
    RUN(saved_and_read_back);
    const char *made[] = { "sq.svg", "drawn.osdicon" };   /* (the files it made, then its folder) */
    for (size_t k = 0; k < sizeof made / sizeof *made; k++) {
        char p[512];
        snprintf(p, sizeof p, "%s/%s", dir, made[k]);
        unlink(p);
    }
    rmdir(dir);
    return CHECK_SUMMARY();
}
