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

int main(void)
{
    RUN(same_as_the_class);
    RUN(values_checked);
    RUN(read_written_changed);
    RUN(contrast);
    return CHECK_SUMMARY();
}
