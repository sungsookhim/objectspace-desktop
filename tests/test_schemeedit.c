/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Scheme Editor's model (gui/schemeedit/schemeedit_core.h, 0.11 step 3):
 * its properties the OsdScheme class's (classes/OsdScheme.osdi: every one,
 * the same labels and kinds), values checked as they are set, read and
 * written as the service gives them, what changed, contrast (WCAG). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "schemeedit_core.h"

/* The class's declarations: "property KEY : KIND ... label "LABEL"". */
TEST(same_as_the_class)
{
    FILE *f = fopen("classes/OsdScheme.osdi", "r");
    CHECK(f != NULL);
    if (!f) return;
    char line[512];
    size_t seen = 0;
    while (fgets(line, sizeof line, f)) {
        char key[64], kind[32];
        if (sscanf(line, "property %63s : %31s", key, kind) != 2) continue;
        seen++;
        const se_prop *p = se_prop_of(key);
        CHECK(p != NULL);
        if (!p) { printf("  not in the editor: %s\n", key); continue; }
        const char *l = strstr(line, "label \"");
        char label[200] = "";
        if (l) sscanf(l + 7, "%199[^\"]", label);
        CHECK_STR(p->label, label);
        bool color = !strcmp(kind, "color"), number = !strcmp(kind, "number"), choice = !strcmp(kind, "choice");
        bool has_default = strstr(line, " = \"") != NULL;
        if (color) CHECK(p->kind == (has_default ? SE_COLOR : SE_COLOR_OPT));
        if (number) CHECK(p->kind == SE_NUMBER);
        if (choice) {
            CHECK(p->kind == SE_CHOICE);
            char ch[200] = "";
            sscanf(strstr(line, "choice \"") + 8, "%199[^\"]", ch);
            CHECK_STR(p->choices, ch);
        }
        if (!strcmp(kind, "text")) CHECK(p->kind == SE_TEXT);
    }
    fclose(f);
    CHECK(seen == se_nprops);   /* (and none of the editor's not the class's) */
    for (size_t i = 0; i < se_nprops; i++) {
        bool grouped = false;
        for (size_t g = 0; g < se_ngroups; g++) grouped |= !strcmp(se_props[i].group, se_groups[g]);
        CHECK(grouped);
    }
}

TEST(values_checked)
{
    se_values s = { 0 };
    se_values_read(&s, "face=#CCCCCC;font_px=13;frame_style=Pipe;bogus=1;text=red;bar=;");
    CHECK_STR(se_get(&s, "face"), "#cccccc");   /* lower-cased */
    CHECK_STR(se_get(&s, "frame_style"), "pipe");
    CHECK_STR(se_get(&s, "text"), "");          /* a bad one passed over */
    CHECK_STR(se_get(&s, "bar"), "");
    CHECK(!se_set(&s, "face", "#12345"));
    CHECK(!se_set(&s, "face", ""));             /* a colour that must be one */
    CHECK(se_set(&s, "bar", ""));               /* TheBar's may be empty */
    CHECK(se_set(&s, "bar", "#102030"));
    CHECK(!se_set(&s, "font_px", "99"));        /* out of range */
    CHECK(!se_set(&s, "font_px", "12px"));
    CHECK(se_set(&s, "font_px", "16"));
    CHECK(!se_set(&s, "title_buttons", "round"));
    CHECK(se_set(&s, "title_buttons", "thin lines"));
    CHECK(!se_set(&s, "font_dialogs", "a;b"));  /* would break key=value; */
    CHECK(se_set(&s, "font_dialogs", "10.Sans"));
    CHECK(!se_set(&s, "nope", "1"));
    se_values_free(&s);
}

TEST(read_written_changed)
{
    se_values a = { 0 }, b = { 0 };
    se_values_read(&a, "face=#cccccc;title_active=#000080;font_px=13;title_buttons=warp 4;");
    char *d = se_values_describe(&a);
    CHECK(strstr(d, "face=#cccccc;") && strstr(d, "title_buttons=warp 4;") && strstr(d, "bar=;"));
    se_values_read(&b, d);
    CHECK(se_values_equal(&a, &b));
    free(d);
    se_set(&b, "title_active", "#1f6f8b");
    se_set(&b, "bar", "#202020");
    CHECK(!se_values_equal(&a, &b));
    char *c = se_values_changed(&b, &a);
    CHECK_STR(c, "title_active=#1f6f8b;bar=#202020;");
    free(c);
    se_values_copy(&a, &b);
    CHECK(se_values_equal(&a, &b));
    se_values_free(&a);
    se_values_free(&b);
}

TEST(contrast)
{
    double r = se_contrast("#000000", "#ffffff");
    CHECK(r > 20.99 && r < 21.01);
    CHECK(se_contrast("#777777", "#777777") == 1);
    r = se_contrast("#ffffff", "#000080");   /* Classic's selection */
    CHECK(r > 16 && r < 16.1);
    CHECK(se_contrast("#ffffff", "nope") == 0);
}

TEST(warnings)
{
    se_values s = { 0 };
    se_values_read(&s, "face=#cccccc;text=#000000;client_bg=#ffffff;alt_row=#f2f2f7;selection=#000080;selection_text=#ffffff;"
                       "shadow_text=#005aaa;title_active=#000080;title_text=#ffffff;title_inactive=#969696;title_text_inactive=#dcdcdc;"
                       "menu_bg=#cccccc;menu_text=#000000;menu_hilite=#000080;menu_hilite_text=#ffffff;tooltip_bg=#ffffe0;"
                       "tooltip_text=#000000;urgent_bg=#ffedd9;urgent_text=#b30000;desktop=#008080;desktop_title=#ffffff;"
                       "desktop_shadow_title=#bfd9ff;cursor=#000000;bar=;bar_text=;");
    se_warning w[16];
    size_t n = se_warnings(&s, w, 16);
    /* Classic's own: its inactive title (2.2:1) and the shadows' titles on
     * the desktop (3.3:1) under their marks, neither a strong warning */
    CHECK(n == 2 && se_warning_of(w, n, "title_text_inactive") >= 0 && se_warning_of(w, n, "desktop_shadow_title") >= 0);
    CHECK(n == 2 && !w[0].bad && !w[1].bad);
    for (size_t i = 0; i < se_npairs; i++) {   /* every pair's keys are the scheme's */
        CHECK(se_prop_of(se_pairs[i].text) != NULL);
        CHECK(se_prop_of(se_pairs[i].bg) != NULL);
    }
    se_set(&s, "selection_text", "#2a2a90");   /* near the selection: strong */
    se_set(&s, "tooltip_text", "#8a8a7a");      /* a weak one */
    n = se_warnings(&s, w, 16);
    CHECK(n == 4);
    CHECK(!strcmp(se_pairs[w[0].pair].text, "selection_text") && w[0].bad);   /* the worst first */
    int k = se_warning_of(w, n, "selection");
    CHECK(k == 0);
    k = se_warning_of(w, n, "tooltip_bg");
    CHECK(k >= 0 && !w[k].bad && w[k].ratio < 4.5 && w[k].ratio >= 3);
    CHECK(se_warning_of(w, n, "urgent_bg") < 0);
    se_set(&s, "face", "#303030");   /* TheBar empty: the face's and the text's (black on dark) */
    n = se_warnings(&s, w, 16);
    CHECK(se_warning_of(w, n, "bar") >= 0);
    se_values_free(&s);
}

/* The quick start: for faces and accents light, dark and saturated,
 * every text pair at least its mark; the edges in order; the style's
 * sizes kept. */
TEST(quick_start)
{
    static const char *const faces[] = { "#cccccc", "#e4dccb", "#d4d8de", "#f0f0f0", "#eeeeee", "#808080", "#6a6a6a",
                                         "#3c3e42", "#2e2433", "#24302a", "#000000", "#ffffff", "#ff0000", "#0000ff" };
    static const char *const accents[] = { "#000080", "#a33b20", "#1f6f8b", "#ff9900", "#3d7bd9", "#c2408f", "#9ccc3c",
                                           "#ffd60a", "#000000", "#ffffff", "#808080", "#00ff00" };
    static const char *const desks[] = { "#008080", "#556b2f", "#20344a", "#3a6ea5", "#1b1d22", "#ffffff", "#808080", "#ffd60a" };
    se_values style = { 0 }, s = { 0 };
    se_values_read(&style, "font_px=15;title_h=26;frame_style=pipe;title_buttons=thin lines;font_dialogs=11.Sans;");
    int bad = 0, total = 0;
    for (size_t f = 0; f < sizeof faces / sizeof *faces; f++)
        for (size_t a = 0; a < sizeof accents / sizeof *accents; a++)
            for (size_t d = 0; d < sizeof desks / sizeof *desks; d++) {
                CHECK(se_derive(&s, faces[f], accents[a], desks[d], &style));
                se_warning w[24];
                size_t n = se_warnings(&s, w, 24);
                total++;
                if (n) {
                    if (bad++ < 5)
                        printf("  %s %s %s: %s %.2f\n", faces[f], accents[a], desks[d], se_pairs[w[0].pair].what, w[0].ratio);
                }
                double l[4][3];
                const char *e[4] = { "light", "face", "shadow", "dark" };
                for (int i = 0; i < 4; i++) se_color(se_get(&s, e[i]), l[i]);
                bool ordered = se_luminance(l[0]) >= se_luminance(l[1]) && se_luminance(l[1]) >= se_luminance(l[2]) &&
                               se_luminance(l[2]) >= se_luminance(l[3]);
                if (!ordered) bad++;
            }
    printf("  %d schemes worked out, %d with a warning or edges out of order\n", total, bad);
    CHECK(bad == 0);
    se_derive(&s, "#d4d8de", "#1f6f8b", "#20344a", &style);
    CHECK_STR(se_get(&s, "title_active"), "#1f6f8b");
    CHECK_STR(se_get(&s, "selection"), "#1f6f8b");
    CHECK_STR(se_get(&s, "desktop"), "#20344a");
    CHECK_STR(se_get(&s, "frame_style"), "pipe");
    CHECK_STR(se_get(&s, "title_h"), "26");
    CHECK_STR(se_get(&s, "font_dialogs"), "11.Sans");
    CHECK_STR(se_get(&s, "bar"), "");
    se_derive(&s, "#cccccc", "#000080", "#008080", NULL);   /* no style: Classic's sizes */
    CHECK_STR(se_get(&s, "frame_style"), "raised");
    CHECK_STR(se_get(&s, "title_h"), "22");
    CHECK(!se_derive(&s, "grey", "#000080", "#008080", NULL));
    se_values_free(&s);
    se_values_free(&style);
}

static const char *test_base(const char *b)
{
    if (!strcmp(b, "classic")) return "face=#cccccc;text=#000000;desktop=#008080;title_active=#000080;font_px=13;frame_style=raised;";
    if (!strcmp(b, "dark")) return "face=#3c3e42;text=#e6e6e6;desktop=#1b1d22;title_active=#28468c;font_px=13;frame_style=raised;";
    return NULL;
}

/* .osdscheme: a round trip the same; a hand-written file forgiving. */
TEST(files)
{
    se_values a = { 0 }, b = { 0 };
    se_derive(&a, "#2b3440", "#1f6f8b", "#20344a", NULL);
    se_set(&a, "frame_style", "pipe");
    se_set(&a, "title_buttons", "thin lines");
    se_set(&a, "bar", "");
    se_set(&a, "font_dialogs", "11.Noto Sans");
    char *t = se_file_write(&a, "Sea at night", se_base_for(&a));
    const char *head = SE_FILE_HEAD "\ntitle=Sea at night\nbase=dark\n";
    CHECK(!strncmp(t, head, strlen(head)));
    char title[128], sk[512];
    CHECK(se_file_read(t, test_base, &b, title, sizeof title, sk, sizeof sk));
    CHECK(se_values_equal(&a, &b));
    CHECK_STR(title, "Sea at night");
    CHECK_STR(sk, "");
    free(t);
    /* by hand: three lines, a bad value, an unknown key, spaces, CRLF */
    CHECK(se_file_read("# mine\r\ntitle = Rust \r\n\nface=#B7410E\nTEXT=#ffffff\nfont_px=99\nsparkle=yes\nhello\n", test_base, &b, title,
                       sizeof title, sk, sizeof sk));
    CHECK_STR(title, "Rust");
    CHECK_STR(se_get(&b, "face"), "#b7410e");
    CHECK_STR(se_get(&b, "text"), "#ffffff");
    CHECK_STR(se_get(&b, "font_px"), "13");            /* the bad one: the base's */
    CHECK_STR(se_get(&b, "desktop"), "#008080");       /* not given: the base's (classic) */
    CHECK_STR(sk, "font_px (99), sparkle, hello");
    CHECK(se_file_read("base=Dark\nface=#101010\n", test_base, &b, title, sizeof title, sk, sizeof sk));
    CHECK_STR(se_get(&b, "desktop"), "#1b1d22");
    CHECK_STR(title, "");
    CHECK(se_file_read("base=sunset\nface=#101010\n", test_base, &b, title, sizeof title, sk, sizeof sk));
    CHECK(strstr(sk, "base") != NULL);
    CHECK_STR(se_get(&b, "desktop"), "#008080");
    CHECK(!se_file_read("hello world\n# nothing\n", test_base, &b, title, sizeof title, sk, sizeof sk));
    CHECK(strstr(sk, "not a scheme") != NULL);
    se_values_free(&a);
    se_values_free(&b);
}

int main(void)
{
    RUN(same_as_the_class);
    RUN(values_checked);
    RUN(read_written_changed);
    RUN(contrast);
    RUN(warnings);
    RUN(quick_start);
    RUN(files);
    return CHECK_SUMMARY();
}
