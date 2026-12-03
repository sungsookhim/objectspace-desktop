/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Text Editor's text (textedit_core.h). */
#define _GNU_SOURCE
#include "textedit_core.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TE_MAX_FILE (64u << 20)   /* (bigger: not opened) */
#define TE_MAX_UNDO 2000          /* steps kept */

struct te_edit {
    te_edit *next;
    size_t at;
    char *del, *ins;
    size_t ndel, nins;
    long group;
    bool typed;
};

static void say(char *err, size_t n, const char *fmt, const char *a)
{
    if (err && n) snprintf(err, n, fmt, a);
}

/* ------------------------------------------------------------ lines */

static void lines_rebuild(te_doc *d)
{
    size_t n = 1;
    for (size_t i = 0; i < d->len; i++) n += d->s[i] == '\n';
    free(d->ls);
    d->ls = malloc(n * sizeof *d->ls);
    d->nl = 0;
    d->ls[d->nl++] = 0;
    for (size_t i = 0; i < d->len; i++)
        if (d->s[i] == '\n') d->ls[d->nl++] = i + 1;
}

size_t te_line_of(const te_doc *d, size_t pos)
{
    size_t lo = 0, hi = d->nl;   /* the last start <= pos */
    while (hi - lo > 1) {
        size_t m = (lo + hi) / 2;
        if (d->ls[m] <= pos) lo = m;
        else hi = m;
    }
    return lo;
}

size_t te_line_start(const te_doc *d, size_t line) { return line < d->nl ? d->ls[line] : d->len; }

size_t te_line_end(const te_doc *d, size_t line)
{
    if (line + 1 < d->nl) return d->ls[line + 1] - 1;
    return d->len;
}

/* ------------------------------------------------------------ the text */

void te_init(te_doc *d)
{
    memset(d, 0, sizeof *d);
    d->cap = 64;
    d->s = calloc(1, d->cap);
    lines_rebuild(d);
}

static void edits_free(te_edit *e)
{
    while (e) {
        te_edit *n = e->next;
        free(e->del);
        free(e->ins);
        free(e);
        e = n;
    }
}

void te_free(te_doc *d)
{
    free(d->s);
    free(d->ls);
    edits_free(d->undo);
    edits_free(d->redo);
    memset(d, 0, sizeof *d);
}

void te_set_text(te_doc *d, const char *s, size_t n)
{
    edits_free(d->undo);
    edits_free(d->redo);
    d->undo = d->redo = NULL;
    d->nundo = 0;
    d->depth = d->saved_at = 0;
    d->joining = false;
    if (n + 1 > d->cap) { d->cap = n + 64; d->s = realloc(d->s, d->cap); }
    memcpy(d->s, s, n);
    d->s[n] = 0;
    d->len = n;
    lines_rebuild(d);
}

bool te_modified(const te_doc *d) { return d->depth != d->saved_at; }

/* [a, b) replaced, no history; the line starts kept up to date */
static void te_splice(te_doc *d, size_t a, size_t b, const char *ins, size_t n)
{
    size_t del = b - a;
    if (d->len - del + n + 1 > d->cap) {
        d->cap = (d->len - del + n + 1) * 3 / 2 + 64;
        d->s = realloc(d->s, d->cap);
    }
    memmove(d->s + a + n, d->s + b, d->len - b + 1);
    memcpy(d->s + a, ins, n);
    d->len = d->len - del + n;
    /* the lines: those starting in (a, b] gone; ins's added; the rest shifted */
    size_t k = te_line_of(d, a) + 1, m = k;
    while (m < d->nl && d->ls[m] <= b) m++;
    size_t add = 0;
    for (size_t i = 0; i < n; i++) add += ins[i] == '\n';
    size_t nn = d->nl - (m - k) + add;
    size_t *ls = malloc(nn * sizeof *ls);
    memcpy(ls, d->ls, k * sizeof *ls);
    size_t j = k;
    for (size_t i = 0; i < n; i++)
        if (ins[i] == '\n') ls[j++] = a + i + 1;
    for (size_t i = m; i < d->nl; i++) ls[j++] = d->ls[i] - del + n;
    free(d->ls);
    d->ls = ls;
    d->nl = nn;
}

static void trim_history(te_doc *d)
{
    if (d->nundo <= TE_MAX_UNDO) return;
    te_edit *e = d->undo;   /* (the oldest steps go: whole groups from the end) */
    size_t keep = 0;
    long last = -1;
    while (e && e->next) {
        if (e->group != last) { keep++; last = e->group; }
        if (keep >= TE_MAX_UNDO && e->next->group != e->group) { edits_free(e->next); e->next = NULL; break; }
        e = e->next;
    }
    d->nundo = TE_MAX_UNDO;
    if (d->saved_at >= 0 && d->depth - d->saved_at > TE_MAX_UNDO) d->saved_at = -1;
}

size_t te_replace(te_doc *d, size_t a, size_t b, const char *ins, size_t n, bool typed)
{
    if (a > d->len) a = d->len;
    if (b > d->len) b = d->len;
    if (b < a) { size_t t = a; a = b; b = t; }
    if (a == b && !n) return a;
    edits_free(d->redo);
    d->redo = NULL;
    te_edit *last = d->undo;
    bool join = typed && d->joining && last && last->typed && !d->grouping && !memchr(ins, '\n', n);
    if (join && b == a && last->ndel == 0 && a == last->at + last->nins) {   /* typing on */
        last->ins = realloc(last->ins, last->nins + n + 1);
        memcpy(last->ins + last->nins, ins, n);
        last->nins += n;
    } else if (join && n == 0 && last->nins == 0 && b == last->at) {   /* Backspace on */
        char *dd = malloc(last->ndel + (b - a) + 1);
        memcpy(dd, d->s + a, b - a);
        memcpy(dd + (b - a), last->del, last->ndel);
        free(last->del);
        last->del = dd;
        last->ndel += b - a;
        last->at = a;
    } else if (join && n == 0 && last->nins == 0 && a == last->at) {   /* Delete on */
        last->del = realloc(last->del, last->ndel + (b - a) + 1);
        memcpy(last->del + last->ndel, d->s + a, b - a);
        last->ndel += b - a;
    } else {
        te_edit *e = calloc(1, sizeof *e);
        e->at = a;
        e->del = malloc(b - a + 1);
        memcpy(e->del, d->s + a, b - a);
        e->ndel = b - a;
        e->ins = malloc(n + 1);
        memcpy(e->ins, ins, n);
        e->nins = n;
        e->typed = typed;
        if (d->grouping && d->group_open) e->group = d->group_seq;
        else {
            d->group_open = d->grouping > 0;
            e->group = ++d->group_seq;
            if (d->saved_at > d->depth) d->saved_at = -1;   /* (undone past the save: that state is gone) */
            d->depth++;
            d->nundo++;
        }
        e->next = d->undo;
        d->undo = e;
        trim_history(d);
    }
    d->joining = typed;
    te_splice(d, a, b, ins, n);
    return a + n;
}

void te_group_begin(te_doc *d)
{
    if (!d->grouping++) d->group_open = false;   /* (its number taken by its first edit: te_replace) */
    d->joining = false;
}

void te_group_end(te_doc *d)
{
    if (d->grouping && !--d->grouping) d->group_open = false;
    d->joining = false;
}

static bool step(te_doc *d, bool back, size_t *a, size_t *b)
{
    te_edit **from = back ? &d->undo : &d->redo, **to = back ? &d->redo : &d->undo;
    if (!*from) return false;
    long g = (*from)->group;
    size_t lo = (size_t)-1, hi = 0;
    while (*from && (*from)->group == g) {
        te_edit *e = *from;
        *from = e->next;
        if (back) te_splice(d, e->at, e->at + e->nins, e->del, e->ndel);
        else te_splice(d, e->at, e->at + e->ndel, e->ins, e->nins);
        size_t end = e->at + (back ? e->ndel : e->nins);
        if (e->at < lo) lo = e->at;
        if (end > hi) hi = end;
        e->next = *to;
        *to = e;
    }
    if (back) { d->depth--; d->nundo--; }
    else { d->depth++; d->nundo++; }
    d->joining = false;
    if (lo > d->len) lo = d->len;
    if (hi > d->len) hi = d->len;
    if (hi < lo) hi = lo;
    if (a) *a = lo;
    if (b) *b = hi;
    return true;
}

bool te_undo(te_doc *d, size_t *a, size_t *b) { return step(d, true, a, b); }
bool te_redo(te_doc *d, size_t *a, size_t *b) { return step(d, false, a, b); }
bool te_can_undo(const te_doc *d) { return d->undo != NULL; }
bool te_can_redo(const te_doc *d) { return d->redo != NULL; }

/* ------------------------------------------------------------ characters */

size_t te_next(const te_doc *d, size_t pos)
{
    if (pos >= d->len) return d->len;
    pos++;
    while (pos < d->len && ((unsigned char)d->s[pos] & 0xC0) == 0x80) pos++;
    return pos;
}

size_t te_prev(const te_doc *d, size_t pos)
{
    if (pos == 0) return 0;
    if (pos > d->len) pos = d->len;
    pos--;
    while (pos > 0 && ((unsigned char)d->s[pos] & 0xC0) == 0x80) pos--;
    return pos;
}

static bool wordch(unsigned char c) { return c == '_' || c >= 0x80 || (c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z'); }

size_t te_word_right(const te_doc *d, size_t pos)
{
    while (pos < d->len && !wordch((unsigned char)d->s[pos])) pos++;
    while (pos < d->len && wordch((unsigned char)d->s[pos])) pos++;
    return pos;
}

size_t te_word_left(const te_doc *d, size_t pos)
{
    while (pos > 0 && !wordch((unsigned char)d->s[pos - 1])) pos--;
    while (pos > 0 && wordch((unsigned char)d->s[pos - 1])) pos--;
    return pos;
}

void te_word_at(const te_doc *d, size_t pos, size_t *a, size_t *b)
{
    if (pos > d->len) pos = d->len;
    size_t x = pos, y = pos;
    bool w = pos < d->len ? wordch((unsigned char)d->s[pos]) : pos > 0 && wordch((unsigned char)d->s[pos - 1]);
    if (w) {
        while (x > 0 && wordch((unsigned char)d->s[x - 1])) x--;
        while (y < d->len && wordch((unsigned char)d->s[y])) y++;
    } else if (pos < d->len && d->s[pos] != '\n') {
        y = te_next(d, pos);
    }
    *a = x;
    *b = y;
}

/* ------------------------------------------------------------ find */

static bool match_at(const te_doc *d, size_t at, const char *nd, size_t n, bool mc, bool whole)
{
    if (at + n > d->len) return false;
    if (mc) { if (memcmp(d->s + at, nd, n)) return false; }
    else
        for (size_t i = 0; i < n; i++) {
            unsigned char x = (unsigned char)d->s[at + i], y = (unsigned char)nd[i];
            if (x >= 'A' && x <= 'Z') x += 32;
            if (y >= 'A' && y <= 'Z') y += 32;
            if (x != y) return false;
        }
    if (whole) {
        if (at > 0 && wordch((unsigned char)d->s[at - 1]) && wordch((unsigned char)nd[0])) return false;
        if (at + n < d->len && wordch((unsigned char)d->s[at + n]) && wordch((unsigned char)nd[n - 1])) return false;
    }
    /* (a whole character: not inside one) */
    if (at < d->len && ((unsigned char)d->s[at] & 0xC0) == 0x80) return false;
    return true;
}

bool te_find(const te_doc *d, const char *needle, size_t pos, bool mc, bool whole, bool back, size_t *a, size_t *b)
{
    size_t n = needle ? strlen(needle) : 0;
    if (!n || n > d->len) return false;
    if (pos > d->len) pos = d->len;
    size_t last = d->len - n;
    if (!back) {
        for (size_t i = pos; i <= last; i++) if (match_at(d, i, needle, n, mc, whole)) { *a = i; *b = i + n; return true; }
        for (size_t i = 0; i < pos && i <= last; i++) if (match_at(d, i, needle, n, mc, whole)) { *a = i; *b = i + n; return true; }
    } else {
        for (size_t i = pos; i-- > 0;) if (i <= last && match_at(d, i, needle, n, mc, whole)) { *a = i; *b = i + n; return true; }
        for (size_t i = last + 1; i-- > pos;) if (match_at(d, i, needle, n, mc, whole)) { *a = i; *b = i + n; return true; }
    }
    return false;
}

size_t te_count(const te_doc *d, const char *needle, bool mc, bool whole)
{
    size_t n = needle ? strlen(needle) : 0, c = 0;
    if (!n) return 0;
    for (size_t i = 0; i + n <= d->len;)
        if (match_at(d, i, needle, n, mc, whole)) { c++; i += n; }
        else i++;
    return c;
}

size_t te_replace_all(te_doc *d, const char *needle, const char *with, bool mc, bool whole)
{
    size_t n = needle ? strlen(needle) : 0, wn = with ? strlen(with) : 0, c = 0;
    if (!n) return 0;
    te_group_begin(d);
    for (size_t i = 0; i + n <= d->len;)
        if (match_at(d, i, needle, n, mc, whole)) { i = te_replace(d, i, i + n, with ? with : "", wn, false); c++; }
        else i++;
    te_group_end(d);
    return c;
}

/* ------------------------------------------------------------ files */

/* the length of a valid UTF-8 character at s (0: not one) */
static size_t utf8_len(const unsigned char *s, size_t n)
{
    unsigned char c = s[0];
    if (c < 0x80) return 1;
    size_t k = c >= 0xF0 && c <= 0xF4 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 && c < 0xE0 ? 2 : 0;
    if (!k || k > n) return 0;
    for (size_t i = 1; i < k; i++) if ((s[i] & 0xC0) != 0x80) return 0;
    if (k == 3 && c == 0xE0 && s[1] < 0xA0) return 0;   /* overlong */
    if (k == 3 && c == 0xED && s[1] >= 0xA0) return 0;  /* surrogates */
    if (k == 4 && c == 0xF0 && s[1] < 0x90) return 0;
    if (k == 4 && c == 0xF4 && s[1] >= 0x90) return 0;
    return k;
}

static bool valid_utf8(const char *s, size_t n)
{
    for (size_t i = 0; i < n;) {
        size_t k = utf8_len((const unsigned char *)s + i, n - i);
        if (!k) return false;
        i += k;
    }
    return true;
}

char *te_clean(const char *s, size_t n, size_t *out_n)
{
    char *o = malloc(n * 3 + 1);   /* (a bad byte: U+FFFD, 3 bytes) */
    size_t j = 0;
    for (size_t i = 0; i < n;) {
        unsigned char c = (unsigned char)s[i];
        if (c == 0) { i++; continue; }
        if (c == '\r') { o[j++] = '\n'; i += (i + 1 < n && s[i + 1] == '\n') ? 2 : 1; continue; }
        size_t k = utf8_len((const unsigned char *)s + i, n - i);
        if (!k) { memcpy(o + j, "\xEF\xBF\xBD", 3); j += 3; i++; continue; }
        memcpy(o + j, s + i, k);
        j += k;
        i += k;
    }
    o[j] = 0;
    if (out_n) *out_n = j;
    return o;
}

bool te_load(te_doc *d, const char *path, te_info *info, char *err, size_t errn)
{
    memset(info, 0, sizeof *info);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { say(err, errn, "%s", strerror(errno)); return false; }
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        say(err, errn, "%s", S_ISDIR(st.st_mode) ? "it is a folder" : "not a file");
        return false;
    }
    if ((size_t)st.st_size > TE_MAX_FILE) { close(fd); say(err, errn, "%s", "too big (over 64 MB)"); return false; }
    size_t cap = (size_t)st.st_size + 1, n = 0;
    char *buf = malloc(cap + 1);
    for (;;) {   /* (to the end, even if it grew) */
        if (n == cap) {
            if (cap > TE_MAX_FILE) { free(buf); close(fd); say(err, errn, "%s", "too big (over 64 MB)"); return false; }
            cap *= 2;
            buf = realloc(buf, cap + 1);
        }
        ssize_t r = read(fd, buf + n, cap - n);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) { int e = errno; free(buf); close(fd); say(err, errn, "%s", strerror(e)); return false; }
        if (r == 0) break;
        n += (size_t)r;
    }
    close(fd);
    if (memchr(buf, 0, n)) { free(buf); say(err, errn, "%s", "not a text file (it holds NUL bytes)"); return false; }
    char *t = buf;
    size_t tn = n;
    if (tn >= 3 && !memcmp(t, "\xEF\xBB\xBF", 3)) { info->bom = true; t += 3; tn -= 3; }
    char *u;
    size_t un = 0;
    if (valid_utf8(t, tn)) {
        u = malloc(tn + 1);
        memcpy(u, t, tn);
        un = tn;
    } else {   /* read as Latin-1: each byte its character */
        info->enc = TE_LATIN1;
        info->readonly = true;
        info->bom = false;
        u = malloc(n * 2 + 1);
        for (size_t i = 0; i < n; i++) {
            unsigned char c = (unsigned char)buf[i];
            if (c < 0x80) u[un++] = (char)c;
            else { u[un++] = (char)(0xC0 | (c >> 6)); u[un++] = (char)(0x80 | (c & 0x3F)); }
        }
    }
    free(buf);
    /* line ends: CRLF (the first line's says) made LF */
    char *lf = memchr(u, '\n', un);
    info->crlf = lf && lf > u && lf[-1] == '\r';
    if (info->crlf) {
        size_t j = 0;
        for (size_t i = 0; i < un; i++)
            if (!(u[i] == '\r' && i + 1 < un && u[i + 1] == '\n')) u[j++] = u[i];
        un = j;
    }
    te_set_text(d, u, un);
    free(u);
    return true;
}

char *te_bytes(const te_doc *d, const te_info *info, size_t *n)
{
    size_t extra = info && info->crlf ? d->nl : 0;
    char *o = malloc(d->len + extra + 4);
    size_t j = 0;
    if (info && info->bom) { memcpy(o, "\xEF\xBB\xBF", 3); j = 3; }
    for (size_t i = 0; i < d->len; i++) {
        if (info && info->crlf && d->s[i] == '\n') o[j++] = '\r';
        o[j++] = d->s[i];
    }
    o[j] = 0;
    *n = j;
    return o;
}

static bool write_all(int fd, const char *b, size_t n)
{
    while (n) {
        ssize_t w = write(fd, b, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return false;
        b += w;
        n -= (size_t)w;
    }
    return true;
}

bool te_save(te_doc *d, const char *path, const te_info *info, char *err, size_t errn)
{
    te_info as = info ? *info : (te_info){ 0 };
    as.enc = TE_UTF8;   /* (always written as UTF-8) */
    size_t n;
    char *bytes = te_bytes(d, &as, &n);
    /* the file itself, a link followed; its mode kept */
    char real[PATH_MAX];
    struct stat st;
    bool had = stat(path, &st) == 0;
    if (!had || !realpath(path, real)) snprintf(real, sizeof real, "%s", path);
    mode_t mode;
    if (had) mode = st.st_mode & 07777;
    else { mode_t m = umask(0); umask(m); mode = 0666 & ~m; }
    char dir[PATH_MAX], tmp[PATH_MAX + 32];
    snprintf(dir, sizeof dir, "%s", real);
    char *sl = strrchr(dir, '/');
    const char *base = sl ? sl + 1 : real;
    if (sl == dir) dir[1] = 0;
    else if (sl) *sl = 0;
    else snprintf(dir, sizeof dir, ".");
    snprintf(tmp, sizeof tmp, "%s/.%s.XXXXXX", dir, base);
    int fd = mkstemp(tmp);
    bool ok = false;
    int e = 0;
    if (fd >= 0) {
        ok = write_all(fd, bytes, n) && fchmod(fd, mode) == 0 && fsync(fd) == 0;
        e = errno;
        if (had) { if (fchown(fd, st.st_uid, st.st_gid) != 0) {} }   /* (as it was, where allowed) */
        if (close(fd) != 0 && ok) { ok = false; e = errno; }
        if (ok && rename(tmp, real) != 0) { ok = false; e = errno; }
        if (!ok) unlink(tmp);
    } else if (errno == EACCES && had) {   /* the folder not writable, the file is: written in place */
        fd = open(real, O_WRONLY | O_TRUNC | O_CLOEXEC);
        if (fd >= 0) { ok = write_all(fd, bytes, n) && fsync(fd) == 0; e = errno; close(fd); }
        else e = errno;
    } else e = errno;
    free(bytes);
    if (!ok) { say(err, errn, "%s", strerror(e ? e : EIO)); return false; }
    d->saved_at = d->depth;
    d->joining = false;
    return true;
}
