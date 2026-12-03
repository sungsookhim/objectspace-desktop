/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Text Editor's text (gui/textedit/textedit_core.h, 0.9 step 9): edits
 * and their lines, undo and redo (typing run together, groups), find and
 * replace, files read and saved byte for byte (BOM, CRLF), Latin-1 read
 * as read-only, the mode and a link kept. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "check.h"
#include "textedit_core.h"

static char dir[256];

static void put(const char *name, const char *bytes, size_t n, char *path, size_t pn)
{
    snprintf(path, pn, "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    fwrite(bytes, 1, n, f);
    fclose(f);
}

static char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { *n = 0; return NULL; }
    char *b = malloc(1 << 16);
    *n = fread(b, 1, 1 << 16, f);
    fclose(f);
    return b;
}

static void type(te_doc *d, size_t *at, const char *s)
{
    for (const char *p = s; *p;) {   /* (a character at a time, as typed) */
        size_t k = 1;
        while (((unsigned char)p[k] & 0xC0) == 0x80) k++;
        *at = te_replace(d, *at, *at, p, k, true);
        p += k;
    }
}

TEST(edits_and_lines)
{
    te_doc d;
    te_init(&d);
    CHECK(d.nl == 1 && d.len == 0);
    te_replace(&d, 0, 0, "one\ntwo\nthree", 13, false);
    CHECK(d.nl == 3 && te_line_start(&d, 1) == 4 && te_line_end(&d, 1) == 7 && te_line_end(&d, 2) == 13);
    CHECK(te_line_of(&d, 0) == 0 && te_line_of(&d, 4) == 1 && te_line_of(&d, 7) == 1 && te_line_of(&d, 8) == 2);
    te_replace(&d, 3, 8, " ", 1, false);   /* "one three": two lines joined */
    CHECK(!strcmp(d.s, "one three") && d.nl == 1);
    te_replace(&d, 3, 4, "\n2\n", 3, false);
    CHECK(!strcmp(d.s, "one\n2\nthree") && d.nl == 3 && te_line_start(&d, 2) == 6);
    te_free(&d);
}

TEST(typing_undone_at_once)
{
    te_doc d;
    te_init(&d);
    size_t at = 0;
    type(&d, &at, "hello 한글");
    CHECK(!strcmp(d.s, "hello 한글") && te_modified(&d));
    at = te_replace(&d, te_prev(&d, at), at, "", 0, true);   /* Backspace: 글 */
    at = te_replace(&d, te_prev(&d, at), at, "", 0, true);   /* 한 */
    CHECK(!strcmp(d.s, "hello "));
    size_t a, b;
    CHECK(te_undo(&d, &a, &b) && !strcmp(d.s, "hello 한글") && a == 6 && b == strlen(d.s));   /* the Backspaces together */
    CHECK(te_undo(&d, &a, &b) && !strcmp(d.s, "") && !te_modified(&d));                        /* the typing together */
    CHECK(!te_undo(&d, &a, &b));
    CHECK(te_redo(&d, &a, &b) && !strcmp(d.s, "hello 한글"));
    CHECK(te_redo(&d, &a, &b) && !strcmp(d.s, "hello "));
    CHECK(!te_redo(&d, &a, &b));
    /* a new line ends a run; an edit after undo drops the redo */
    at = d.len;
    type(&d, &at, "a\nb");
    te_undo(&d, &a, &b);
    CHECK(!strcmp(d.s, "hello a"));
    te_replace(&d, 0, 5, "HELLO", 5, false);
    CHECK(!te_can_redo(&d) && !strcmp(d.s, "HELLO a"));
    te_free(&d);
}

TEST(groups_and_saved_state)
{
    char p[512], err[256] = "";
    put("g.txt", "x", 1, p, sizeof p);
    te_doc d;
    te_info in;
    te_init(&d);
    CHECK(te_load(&d, p, &in, err, sizeof err) && !te_modified(&d));
    te_replace(&d, 1, 1, "1", 1, false);   /* (a step before the group: not joined to it) */
    te_group_begin(&d);
    te_replace(&d, 0, 0, "<", 1, false);
    te_replace(&d, d.len, d.len, ">", 1, false);
    te_group_end(&d);
    CHECK(!strcmp(d.s, "<x1>"));
    size_t a, b;
    CHECK(te_undo(&d, &a, &b) && !strcmp(d.s, "x1"));
    CHECK(te_undo(&d, &a, &b) && !strcmp(d.s, "x") && !te_modified(&d));
    te_redo(&d, &a, &b);
    CHECK(te_save(&d, p, &in, err, sizeof err) && !te_modified(&d));
    te_undo(&d, &a, &b);
    CHECK(te_modified(&d));
    te_redo(&d, &a, &b);
    CHECK(!te_modified(&d));
    te_undo(&d, &a, &b);
    te_replace(&d, 0, 0, "z", 1, false);   /* (the saved state now out of reach) */
    te_undo(&d, &a, &b);
    CHECK(te_modified(&d));
    te_free(&d);
}

TEST(find_and_replace)
{
    te_doc d;
    te_init(&d);
    const char *t = "Cat cat catalog 고양이 cat";
    te_replace(&d, 0, 0, t, strlen(t), false);
    size_t a, b;
    CHECK(te_find(&d, "cat", 0, true, false, false, &a, &b) && a == 4);
    CHECK(te_find(&d, "cat", 0, false, false, false, &a, &b) && a == 0);
    CHECK(te_find(&d, "cat", 5, true, true, false, &a, &b) && a == strlen(t) - 3);   /* (catalog skipped: whole words) */
    CHECK(te_find(&d, "cat", 3, true, false, true, &a, &b) && a == strlen(t) - 3);   /* backwards, round the start */
    CHECK(te_find(&d, "고양이", 0, true, true, false, &a, &b) && a == 16);
    CHECK(!te_find(&d, "dog", 0, false, false, false, &a, &b));
    CHECK(te_count(&d, "cat", false, false) == 4 && te_count(&d, "cat", true, true) == 2);
    CHECK(te_replace_all(&d, "cat", "dog", false, true) == 3);
    CHECK(!strcmp(d.s, "dog dog catalog 고양이 dog"));
    CHECK(te_undo(&d, &a, &b) && !strcmp(d.s, t));   /* one step */
    te_free(&d);
}

TEST(files_byte_for_byte)
{
    char p[512], err[256] = "";
    const char crlf[] = "\xEF\xBB\xBFline 1\r\n두 번째\r\nend";
    put("crlf.txt", crlf, sizeof crlf - 1, p, sizeof p);
    chmod(p, 0640);
    te_doc d;
    te_info in;
    te_init(&d);
    CHECK(te_load(&d, p, &in, err, sizeof err));
    CHECK(in.bom && in.crlf && in.enc == TE_UTF8 && !in.readonly);
    CHECK(!strcmp(d.s, "line 1\n두 번째\nend") && d.nl == 3);
    CHECK(te_save(&d, p, &in, err, sizeof err));
    size_t n;
    char *b = slurp(p, &n);
    CHECK(n == sizeof crlf - 1 && b && !memcmp(b, crlf, n));   /* unchanged: the same bytes */
    free(b);
    struct stat st;
    CHECK(stat(p, &st) == 0 && (st.st_mode & 0777) == 0640);
    /* edited, saved: CRLF kept */
    te_replace(&d, d.len, d.len, "\nmore", 5, false);
    CHECK(te_save(&d, p, &in, err, sizeof err));
    b = slurp(p, &n);
    CHECK(b && n == sizeof crlf - 1 + 6 && !memcmp(b + n - 9, "end\r\nmore", 9));
    free(b);
    /* through a link: the file written, the link kept */
    char lk[512];
    snprintf(lk, sizeof lk, "%s/link.txt", dir);
    CHECK(symlink("crlf.txt", lk) == 0);
    te_replace(&d, 0, 0, "#", 1, false);
    CHECK(te_save(&d, lk, &in, err, sizeof err));
    CHECK(lstat(lk, &st) == 0 && S_ISLNK(st.st_mode));
    b = slurp(p, &n);
    CHECK(b && n > 4 && !memcmp(b, "\xEF\xBB\xBF#", 4));
    free(b);
    unlink(lk);
    te_free(&d);
}

TEST(latin1_read_only)
{
    char p[512], err[256] = "";
    const char lat[] = "Caf\xE9 cr\xE8me\n";
    put("latin1.txt", lat, sizeof lat - 1, p, sizeof p);
    te_doc d;
    te_info in;
    te_init(&d);
    CHECK(te_load(&d, p, &in, err, sizeof err));
    CHECK(in.enc == TE_LATIN1 && in.readonly && !strcmp(d.s, "Café crème\n"));
    /* a NUL: not text */
    put("bin.dat", "a\0b", 3, p, sizeof p);
    CHECK(!te_load(&d, p, &in, err, sizeof err) && strstr(err, "NUL"));
    CHECK(!te_load(&d, "/nonexistent/x.txt", &in, err, sizeof err) && *err);
    te_free(&d);
}

TEST(pasted_text_cleaned)
{
    size_t n;
    char *c = te_clean("a\r\nb\rc\0d\xFF", 9, &n);
    CHECK(n == 9 && !memcmp(c, "a\nb\ncd\xEF\xBF\xBD", 9));
    free(c);
    te_doc d;
    te_init(&d);
    te_replace(&d, 0, 0, "foo_bar, 한글 x", strlen("foo_bar, 한글 x"), false);
    CHECK(te_word_right(&d, 0) == 7 && te_word_left(&d, 7) == 0);
    size_t a, b;
    te_word_at(&d, 10, &a, &b);
    CHECK(a == 9 && b == 15);   /* 한글 */
    CHECK(te_next(&d, 9) == 12 && te_prev(&d, 12) == 9);
    te_free(&d);
}

int main(void)
{
    snprintf(dir, sizeof dir, "/tmp/osd-test-textedit-%d", (int)getpid());
    mkdir(dir, 0755);
    RUN(edits_and_lines);
    RUN(typing_undone_at_once);
    RUN(groups_and_saved_state);
    RUN(find_and_replace);
    RUN(files_byte_for_byte);
    RUN(latin1_read_only);
    RUN(pasted_text_cleaned);
    const char *made[] = { "g.txt", "crlf.txt", "latin1.txt", "bin.dat" };
    for (size_t k = 0; k < sizeof made / sizeof *made; k++) {
        char p[512];
        snprintf(p, sizeof p, "%s/%s", dir, made[k]);
        unlink(p);
    }
    rmdir(dir);
    return CHECK_SUMMARY();
}
