/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * The Text Editor (0.9 step 9; v0.9-design 6; the owner's mockup of
 * 2026-12-03): plain text in UTF-8, OS/2's System Editor's place. Open,
 * save, save as, reload; undo and redo; cut, copy, paste; Find and Replace
 * (a form that stays open), go to a line; lines wrapped or not; the font
 * (the System's Terminal font at first), bigger and smaller; input methods
 * (what is being composed shown underlined at the cursor); the cursor's
 * line and column in the status line; a file changed by another program:
 * Reload or Keep mine; a file not in UTF-8: read as Latin-1, read-only
 * (Save as... saves a copy in UTF-8). At its first start, installed, it
 * becomes Objectspace's program for text files (objectspace-mimeapps.list:
 * Objectspace's sessions only).
 *
 *   osd-textedit [FILE]
 */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "term_setup.h"
#include "textedit_core.h"
#include "ui.h"

#define APP_ID "io.github.sungsookhim.Objectspace.TextEditor"
#define SB_W 18
#define PAD 6
#define TAB_COLS 8

typedef struct { size_t a, b; } row;   /* a visual row: [a, b) of the text (b before its line's LF) */

static struct {
    ui_app *app;
    ui_surface *win;
    te_doc doc;
    te_info info;
    char path[PATH_MAX];
    size_t cur, anc;           /* the cursor; the selection's other end (== cur: none) */
    double goal_x;             /* up and down keep to it (-1: from the cursor) */
    size_t top;                /* the first row shown */
    double hx;                 /* scrolled sideways (wrap off) */
    row *rows;
    size_t nrows, rcap;
    bool rows_stale;
    double rows_w;             /* the width they were wrapped to */
    /* the font */
    char font_spec[200];
    ui_font font;
    double cw, lh, asc;
    bool wrap, overwrite, focused;
    /* the mouse */
    bool selecting, thumb_drag;
    double thumb_off;
    /* dialogs */
    ui_dialog *dlg;            /* the one asking (open, save as, ...) */
    int dlg_kind;
    ui_dialog *find;           /* Find and Replace (stays open) */
    int f_find, f_with, c_case, c_whole, c_back;
    char needle[512], with[512];
    bool m_case, m_whole, m_back;
    int pending;               /* after "Save the changes?": 1 new, 2 open, 3 close, 4 open FILE (dropped) */
    char pending_path[PATH_MAX];
    /* the input method */
    ui_entry *ime;
    bool preedit_drawn;
    /* the file on disk: as read or saved */
    int ino_fd, ino_wd;
    struct stat disk;
    bool have_disk, asking_disk;
    char msg[400];
    term_prefs prefs;
    /* self-tests (OSD_TEXTEDIT_SELFTEST) */
    int st_fd, st_step;
} E;

static void damage(void) { if (E.win) ui_surface_damage_all(E.win); }

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(E.msg, sizeof E.msg, fmt, ap);
    va_end(ap);
    damage();
}

/* ----------------------------------------------------------- settings */

static void conf_path(char *out, size_t n)
{
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(out, n, "%s/objectspace/text-editor.conf", x);
    else snprintf(out, n, "%s/.config/objectspace/text-editor.conf", h ? h : "/tmp");
}

static bool conf_get(const char *key, char *out, size_t n)
{
    char p[PATH_MAX], line[512];
    conf_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    if (!f) return false;
    bool got = false;
    size_t kl = strlen(key);
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        if (!strncmp(line, key, kl) && line[kl] == '=') { snprintf(out, n, "%s", line + kl + 1); got = true; }
    }
    fclose(f);
    return got;
}

static void mkdirs_for(const char *file)
{
    char t[PATH_MAX];
    snprintf(t, sizeof t, "%s", file);
    for (char *p = t + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(t, 0755); *p = '/'; }
}

static void conf_set(const char *key, const char *value)
{
    char p[PATH_MAX], tmp[PATH_MAX + 8], line[512];
    conf_path(p, sizeof p);
    mkdirs_for(p);
    snprintf(tmp, sizeof tmp, "%s.new", p);
    FILE *in = fopen(p, "r"), *out = fopen(tmp, "w");
    if (!out) { if (in) fclose(in); return; }
    size_t kl = strlen(key);
    while (in && fgets(line, sizeof line, in))
        if (!(!strncmp(line, key, kl) && line[kl] == '=')) fputs(line, out);
    fprintf(out, "%s=%s\n", key, value);
    if (in) fclose(in);
    if (fclose(out) == 0) rename(tmp, p);
}

/* ----------------------------------------------------------- the font */

static void set_font(const char *spec)
{
    if (!spec || !*spec || !ui_font_valid(spec)) spec = "11.Monospace";
    snprintf(E.font_spec, sizeof E.font_spec, "%s", spec);
    E.font = ui_font_named(spec);
    E.cw = ui_text_width(E.font, "M");
    if (E.cw < 1) E.cw = 8;
    E.lh = ceil(ui_font_line_h(E.font));
    E.asc = ui_font_ascent(E.font);
    E.rows_stale = true;
}

/* a character's width (non-ASCII measured once each) */
static double char_w(const char *s, size_t k)
{
    unsigned char c = (unsigned char)s[0];
    if (c < 0x80) {
        static double ascii[128];
        static ui_font for_font = -99;
        if (for_font != E.font) { memset(ascii, 0, sizeof ascii); for_font = E.font; }
        if (!ascii[c]) { char t[2] = { (char)c, 0 }; ascii[c] = c < 0x20 ? E.cw : ui_text_width(E.font, t); }
        return ascii[c];
    }
    static struct { uint32_t cp; ui_font f; double w; } cache[4096];
    uint32_t cp = 0;
    for (size_t i = 0; i < k; i++) cp = cp << 8 | (unsigned char)s[i];
    size_t h = (cp * 2654435761u) % 4096;
    if (cache[h].cp == cp && cache[h].f == E.font && cache[h].w > 0) return cache[h].w;
    char t[8] = { 0 };
    memcpy(t, s, k < 7 ? k : 7);
    double w = ui_text_width(E.font, t);
    cache[h].cp = cp;
    cache[h].f = E.font;
    cache[h].w = w;
    return w;
}

static size_t clen(const char *s) { unsigned char c = (unsigned char)*s; return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; }

/* the width of the text at s (k bytes) when it starts at x (a tab: to the next stop) */
static double adv(const char *s, size_t k, double x)
{
    if (*s == '\t') { double t = E.cw * TAB_COLS; return t - fmod(x, t); }
    return char_w(s, k);
}

/* ----------------------------------------------------------- geometry */

static double ui_lh(void) { return ceil(ui_font_line_h(UI_FONT_REGULAR)); }
static double menubar_h(void) { return ui_lh() + 8; }
static double status_h(void) { return ui_lh() + 8; }
static double bar_h(void) { return E.info.readonly ? ui_lh() + 14 : 0; }

static const char *const menu_titles[] = { "File", "Edit", "Search", "View", "Help" };
#define NMENUS 5
static ui_rect menu_title_rect(int i)
{
    ui_rect c = ui_frame_client(E.win);
    double x = c.x + 6;
    for (int k = 0; k < i; k++) x += ui_text_width(UI_FONT_REGULAR, menu_titles[k]) + 18;
    return (ui_rect){ x, c.y + 2, ui_text_width(UI_FONT_REGULAR, menu_titles[i]) + 14, menubar_h() - 4 };
}

static ui_rect bar_rect(void)
{
    ui_rect c = ui_frame_client(E.win);
    return (ui_rect){ c.x + 4, c.y + menubar_h() + 4, c.w - 8, bar_h() - 4 };
}

static ui_rect box_rect(void)   /* the sunken box: text and scroll bar */
{
    ui_rect c = ui_frame_client(E.win);
    double y = c.y + menubar_h() + 4 + bar_h();
    return (ui_rect){ c.x + 4, y, c.w - 8, c.y + c.h - status_h() - 4 - y };
}

static ui_rect text_rect(void)
{
    ui_rect b = box_rect();
    return (ui_rect){ b.x + 2 + PAD, b.y + 2 + 2, b.w - 4 - SB_W - 2 * PAD, b.h - 4 - 4 };
}

static ui_rect sb_rect(void)
{
    ui_rect b = box_rect();
    return (ui_rect){ b.x + b.w - 2 - SB_W, b.y + 2, SB_W, b.h - 4 };
}

static size_t page_rows(void)
{
    size_t n = (size_t)(text_rect().h / E.lh);
    return n ? n : 1;
}

/* ----------------------------------------------------------- rows */

static void add_row(size_t a, size_t b)
{
    if (E.nrows == E.rcap) { E.rcap = E.rcap ? E.rcap * 2 : 256; E.rows = realloc(E.rows, E.rcap * sizeof *E.rows); }
    E.rows[E.nrows++] = (row){ a, b };
}

static void layout_rows(void)
{
    double w = text_rect().w;
    if (!E.rows_stale && w == E.rows_w) return;
    E.rows_stale = false;
    E.rows_w = w;
    E.nrows = 0;
    const char *s = E.doc.s;
    for (size_t l = 0; l < E.doc.nl; l++) {
        size_t a = te_line_start(&E.doc, l), end = te_line_end(&E.doc, l);
        if (!E.wrap || w < E.cw * 4) { add_row(a, end); continue; }
        size_t start = a, brk = 0;   /* brk: after the row's last space (0: none) */
        double x = 0;
        for (size_t i = a; i < end;) {
            size_t k = clen(s + i);
            if (i + k > end) k = end - i;
            double cw = adv(s + i, k, x);
            if (x + cw > w && i > start && s[i] != ' ') {
                size_t at = brk > start ? brk : i;   /* (at a space if the row has one, else here) */
                add_row(start, at);
                start = at;
                brk = 0;
                x = 0;
                for (size_t j = start; j < i;) { size_t kk = clen(s + j); x += adv(s + j, kk, x); j += kk; }
                continue;
            }
            x += cw;
            i += k;
            if (s[i - k] == ' ' || s[i - k] == '\t') brk = i;
        }
        add_row(start, end);
    }
}

static size_t row_of(size_t pos)
{
    layout_rows();
    size_t lo = 0, hi = E.nrows;   /* the last row starting at or before pos */
    while (hi - lo > 1) {
        size_t m = (lo + hi) / 2;
        if (E.rows[m].a <= pos) lo = m;
        else hi = m;
    }
    /* (a wrapped row's end is the next one's start: the cursor there goes with the next) */
    return lo;
}

/* x of pos in its row (from the row's start) */
static double x_in_row(size_t r, size_t pos)
{
    const row *rw = &E.rows[r];
    double x = 0;
    for (size_t i = rw->a; i < pos && i < rw->b;) {
        size_t k = clen(E.doc.s + i);
        x += adv(E.doc.s + i, k, x);
        i += k;
    }
    return x;
}

/* the position in row r nearest x */
static size_t hit_in_row(size_t r, double x)
{
    const row *rw = &E.rows[r];
    double cx = 0;
    for (size_t i = rw->a; i < rw->b;) {
        size_t k = clen(E.doc.s + i);
        double w = adv(E.doc.s + i, k, cx);
        if (x < cx + w / 2) return i;
        cx += w;
        i += k;
    }
    return rw->b;
}

static void clamp_top(void)
{
    layout_rows();
    size_t pr = page_rows();
    size_t max = E.nrows > pr ? E.nrows - pr : 0;
    if (E.top > max) E.top = max;
}

static void show_cursor(void)
{
    layout_rows();
    size_t r = row_of(E.cur), pr = page_rows();
    if (r < E.top) E.top = r;
    else if (r >= E.top + pr) E.top = r - pr + 1;
    clamp_top();
    if (!E.wrap) {   /* sideways */
        double x = x_in_row(r, E.cur), w = text_rect().w;
        if (x < E.hx) E.hx = fmax(0, x - w / 4);
        else if (x > E.hx + w - E.cw) E.hx = x - w * 3 / 4;
    } else E.hx = 0;
}

static void ime_place(void)
{
    if (!E.ime || !E.focused) return;
    layout_rows();
    size_t r = row_of(E.cur);
    ui_rect t = text_rect();
    double x = t.x + x_in_row(r, E.cur) - E.hx, y = t.y + ((double)r - (double)E.top) * E.lh;
    ui_text_input_focus(E.win, E.ime, (ui_rect){ x, y, fmax(t.x + t.w - x, E.cw * 4), E.lh });
}

/* ----------------------------------------------------------- the title */

static const char *base_name(void)
{
    const char *b = strrchr(E.path, '/');
    return E.path[0] ? (b ? b + 1 : E.path) : "Untitled";
}

static void set_title(void)
{
    char t[PATH_MAX + 80];
    snprintf(t, sizeof t, "%s - Text Editor%s", base_name(), E.info.readonly ? " (read-only)" : "");
    ui_window_set_title(E.win, t);
    ui_frame_damage(E.win);
}

/* ----------------------------------------------------------- drawing */

static void draw_run(cairo_t *cr, const char *s, size_t n, double x, double baseline)
{
    char buf[1024];
    while (n) {   /* (in pieces, at whole characters) */
        size_t take = n < sizeof buf - 8 ? n : sizeof buf - 8;
        while (take < n && ((unsigned char)s[take] & 0xC0) == 0x80) take--;
        memcpy(buf, s, take);
        buf[take] = 0;
        ui_text_draw(cr, E.font, x, baseline, buf, 0);
        x += ui_text_width(E.font, buf);
        s += take;
        n -= take;
    }
}

/* a row's text from x0 (tabs as gaps); shift: the text from `at` on drawn
 * that much further right (the input method's text there) */
static void draw_row_text(cairo_t *cr, size_t r, double x0, double baseline, size_t at, double shift)
{
    const row *rw = &E.rows[r];
    const char *s = E.doc.s;
    double x = 0, run_x = 0;
    size_t run = rw->a;
    for (size_t i = rw->a;;) {
        bool split = shift > 0 && i == at && i > run;
        if (i >= rw->b || s[i] == '\t' || split) {
            if (i > run) draw_run(cr, s + run, i - run, x0 + run_x + (shift > 0 && run >= at ? shift : 0), baseline);
            if (i >= rw->b) break;
            run = i;
            run_x = x;
            if (s[i] == '\t') { x += adv(s + i, 1, x); i++; run = i; run_x = x; }
            continue;
        }
        size_t k = clen(s + i);
        x += adv(s + i, k, x);
        i += k;
    }
}

static void e_draw(ui_surface *s, cairo_t *cr, ui_rect clip)
{
    const ui_scheme *k = &ui_scheme_now;
    ui_frame_draw(s, cr, clip, ui_window_title(s));
    ui_rect c = ui_frame_client(s);
    ui_fill(cr, c, k->face);
    /* the menu bar */
    for (int i = 0; i < NMENUS; i++) {
        ui_rect t = menu_title_rect(i);
        ui_set_color(cr, k->text);
        ui_text_draw(cr, UI_FONT_REGULAR, t.x + 7, t.y + (t.h - ui_lh()) / 2 + ui_font_ascent(UI_FONT_REGULAR), menu_titles[i], 0);
        double uw = ui_text_width(UI_FONT_REGULAR, (char[]){ menu_titles[i][0], 0 });
        ui_fill(cr, (ui_rect){ t.x + 7, t.y + (t.h + ui_lh()) / 2 - 1, uw, 1 }, k->text);
    }
    ui_fill(cr, (ui_rect){ c.x, c.y + menubar_h(), c.w, 1 }, k->shadow);
    ui_fill(cr, (ui_rect){ c.x, c.y + menubar_h() + 1, c.w, 1 }, k->light);
    /* not UTF-8: the bar saying so */
    if (E.info.readonly) {
        ui_rect b = bar_rect();
        ui_fill(cr, b, (ui_color){ 1, 0.957, 0.77, 1 });
        ui_bevel(cr, b, false);
        ui_set_color(cr, (ui_color){ 0, 0, 0, 1 });
        ui_text_draw(cr, UI_FONT_REGULAR, b.x + 10, b.y + (b.h - ui_lh()) / 2 + ui_font_ascent(UI_FONT_REGULAR),
                     "Not UTF-8 (read as Latin-1): read-only. Save as... saves a copy in UTF-8.", b.w - 20);
    }
    /* the text */
    layout_rows();
    clamp_top();
    ui_rect bx = box_rect(), t = text_rect();
    ui_fill(cr, bx, k->client_bg);
    ui_draw_sunken(cr, bx);
    size_t sa = E.cur < E.anc ? E.cur : E.anc, sb = E.cur < E.anc ? E.anc : E.cur;
    const char *pre = E.ime ? ui_entry_preedit(E.ime) : NULL;
    double pw = pre && *pre ? ui_text_width(E.font, pre) : 0;
    size_t cr_row = row_of(E.cur);
    cairo_save(cr);
    cairo_rectangle(cr, t.x - PAD + 1, t.y, t.w + 2 * PAD - 2, t.h);
    cairo_clip(cr);
    size_t pr = page_rows() + 1;
    for (size_t r = E.top; r < E.nrows && r < E.top + pr; r++) {
        double y = t.y + (double)(r - E.top) * E.lh, x0 = t.x - E.hx;
        const row *rw = &E.rows[r];
        bool here = r == cr_row && pw > 0;
        /* the selection behind it (to the row's end when the line's LF is in it) */
        if (sb > sa && sa <= rw->b && sb >= rw->a && !(sb == rw->a && r > 0 && E.rows[r - 1].b == rw->a)) {
            size_t a = sa > rw->a ? sa : rw->a, b = sb < rw->b ? sb : rw->b;
            double xa = x_in_row(r, a), xb = x_in_row(r, b);
            if (sb > rw->b && rw->b < E.doc.len && E.doc.s[rw->b] == '\n') xb += E.cw / 2;
            if (xb > xa) ui_fill(cr, (ui_rect){ x0 + xa, y, xb - xa, E.lh }, k->selection);
        }
        ui_set_color(cr, k->text);
        draw_row_text(cr, r, x0, y + E.asc, here ? E.cur : (size_t)-1, here ? pw : 0);
        if (sb > sa && sa < rw->b && sb > rw->a) {   /* the selected text in its colour */
            size_t a = sa > rw->a ? sa : rw->a, b = sb < rw->b ? sb : rw->b;
            double xa = x_in_row(r, a), xb = x_in_row(r, b);
            cairo_save(cr);
            cairo_rectangle(cr, x0 + xa, y, xb - xa, E.lh);
            cairo_clip(cr);
            ui_set_color(cr, k->selection_text);
            draw_row_text(cr, r, x0, y + E.asc, (size_t)-1, 0);
            cairo_restore(cr);
        }
        if (r == cr_row) {
            double cx = x0 + x_in_row(r, E.cur);
            if (pw > 0) {   /* being composed: at the cursor, underlined */
                ui_fill(cr, (ui_rect){ cx, y, pw, E.lh }, k->client_bg);
                ui_set_color(cr, k->text);
                ui_text_draw(cr, E.font, cx, y + E.asc, pre, 0);
                ui_fill(cr, (ui_rect){ cx, y + E.lh - 2, pw, 1 }, k->text);
                cx += pw;
                E.preedit_drawn = true;
            }
            if (E.focused) {
                if (E.overwrite && pw == 0) {
                    size_t nx = te_next(&E.doc, E.cur);
                    double w = E.cur < E.doc.len && E.doc.s[E.cur] != '\n' ? adv(E.doc.s + E.cur, nx - E.cur, cx - x0) : E.cw;
                    cairo_save(cr);
                    ui_set_color(cr, k->text);
                    cairo_set_operator(cr, CAIRO_OPERATOR_DIFFERENCE);
                    cairo_set_source_rgb(cr, 1, 1, 1);
                    cairo_rectangle(cr, cx, y, w, E.lh);
                    cairo_fill(cr);
                    cairo_restore(cr);
                } else ui_fill(cr, (ui_rect){ floor(cx), y, 2, E.lh }, k->text);
            } else ui_fill(cr, (ui_rect){ floor(cx), y, 1, E.lh }, k->shadow);
        }
    }
    cairo_restore(cr);
    /* the scroll bar */
    ui_rect sbr = sb_rect();
    ui_fill(cr, sbr, (ui_color){ k->face.r * 0.85, k->face.g * 0.85, k->face.b * 0.85, 1 });
    for (int a = 0; a < 2; a++) {
        ui_rect b = { sbr.x, a ? sbr.y + sbr.h - SB_W : sbr.y, SB_W, SB_W };
        ui_fill(cr, b, k->face);
        ui_bevel(cr, b, true);
        ui_set_color(cr, k->text);
        double cx = b.x + SB_W / 2, cy = b.y + SB_W / 2;
        if (a) { cairo_move_to(cr, cx - 4, cy - 2); cairo_line_to(cr, cx + 4, cy - 2); cairo_line_to(cr, cx, cy + 2); }
        else { cairo_move_to(cr, cx - 4, cy + 2); cairo_line_to(cr, cx + 4, cy + 2); cairo_line_to(cr, cx, cy - 2); }
        cairo_close_path(cr);
        cairo_fill(cr);
    }
    {
        double ty, th, track = sbr.h - 2 * SB_W, total = (double)(E.nrows > 0 ? E.nrows : 1), shown = (double)page_rows();
        th = total <= shown ? track : fmax(16, track * shown / total);
        double maxtop = total > shown ? total - shown : 1;
        ty = sbr.y + SB_W + (track - th) * fmin(1, (double)E.top / maxtop);
        ui_rect tr = { sbr.x, ty, SB_W, th };
        ui_fill(cr, tr, k->face);
        ui_bevel(cr, tr, true);
    }
    /* the status line */
    ui_rect st = { c.x + 4, c.y + c.h - status_h() - 2, c.w - 8, status_h() };
    ui_bevel(cr, st, false);
    char where[64];
    size_t line = te_line_of(&E.doc, E.cur), col = 1;
    for (size_t i = te_line_start(&E.doc, line); i < E.cur; i = te_next(&E.doc, i)) col++;
    snprintf(where, sizeof where, "Line %zu, column %zu", line + 1, col);
    const char *enc = E.info.enc == TE_LATIN1 ? "Latin-1 (read-only)" : E.info.bom ? "UTF-8 with BOM" : "UTF-8";
    const char *parts[7] = { where, enc, E.info.crlf ? "CRLF" : "LF", E.wrap ? "Wrap: on" : "Wrap: off",
                             E.overwrite ? "Overwrite" : "Insert", te_modified(&E.doc) ? "Changed" : NULL, E.msg[0] ? E.msg : NULL };
    double x = st.x + 8, by = st.y + (st.h - ui_lh()) / 2 + ui_font_ascent(UI_FONT_REGULAR);
    for (int i = 0; i < 7; i++) {
        if (!parts[i]) continue;
        if (x > st.x + 8) { ui_fill(cr, (ui_rect){ x - 8, st.y + 4, 1, st.h - 8 }, k->shadow); }
        ui_set_color(cr, k->text);
        ui_text_draw(cr, UI_FONT_REGULAR, x, by, parts[i], st.x + st.w - x - 6);
        x += ui_text_width(UI_FONT_REGULAR, parts[i]) + 16;
        if (x > st.x + st.w) break;
    }
}

/* ----------------------------------------------------------- the file on disk */

static void watch_file(void)
{
    if (E.ino_fd < 0) return;
    if (E.ino_wd >= 0) { inotify_rm_watch(E.ino_fd, E.ino_wd); E.ino_wd = -1; }
    E.have_disk = E.path[0] && stat(E.path, &E.disk) == 0;
    if (!E.path[0]) return;
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", E.path);
    char *sl = strrchr(dir, '/');
    if (sl == dir) dir[1] = 0;
    else if (sl) *sl = 0;
    else snprintf(dir, sizeof dir, ".");
    E.ino_wd = inotify_add_watch(E.ino_fd, dir, IN_CLOSE_WRITE | IN_MOVED_TO | IN_CREATE | IN_DELETE | IN_MOVED_FROM);
}

static bool same_as_disk(const struct stat *st)
{
    return E.have_disk && st->st_ino == E.disk.st_ino && st->st_size == E.disk.st_size &&
           st->st_mtim.tv_sec == E.disk.st_mtim.tv_sec && st->st_mtim.tv_nsec == E.disk.st_mtim.tv_nsec;
}

/* ----------------------------------------------------------- files */

static void reset_view(void)
{
    E.cur = E.anc = 0;
    E.top = 0;
    E.hx = 0;
    E.goal_x = -1;
    E.rows_stale = true;
}

static bool load(const char *path)
{
    char err[300];
    te_info in;
    te_doc nd;
    te_init(&nd);
    if (!te_load(&nd, path, &in, err, sizeof err)) {
        te_free(&nd);
        say("Not opened: %s", err);
        return false;
    }
    te_free(&E.doc);
    E.doc = nd;
    E.info = in;
    char real[PATH_MAX];
    snprintf(E.path, sizeof E.path, "%s", realpath(path, real) ? real : path);
    reset_view();
    watch_file();
    set_title();
    if (in.readonly) say("Read as Latin-1: read-only");
    else say("Opened");
    return true;
}

static bool save_to(const char *path)
{
    char err[300];
    te_info as = E.info;
    if (as.enc == TE_LATIN1) { as.enc = TE_UTF8; as.bom = false; }
    if (!te_save(&E.doc, path, &as, err, sizeof err)) { say("Not saved: %s", err); return false; }
    E.info = as;
    E.info.readonly = false;
    char real[PATH_MAX];
    snprintf(E.path, sizeof E.path, "%s", realpath(path, real) ? real : path);
    watch_file();
    set_title();
    E.rows_stale = true;   /* (the bar gone: the rows' room changed) */
    say("Saved");
    return true;
}

enum { D_OPEN = 1, D_SAVE_AS, D_ASK_SAVE, D_GOTO, D_FONT, D_DISK, D_INFO };

static void after_saved_or_not(void);
static void save_as(void);

static bool save(void)
{
    if (!E.path[0] || E.info.readonly) { save_as(); return false; }
    return save_to(E.path);
}

static void home_file(const char *name, char *out, size_t n)
{
    const char *h = getenv("HOME");
    snprintf(out, n, "%s/%s", h && *h ? h : "/tmp", name);
}

static void dialog_done(void *ctx, int choice);

static void ask_path(int kind, const char *title, const char *message, const char *start, const char *ok)
{
    if (E.dlg) return;
    const char *const buttons[] = { ok, "Cancel" };
    E.dlg_kind = kind;
    E.dlg = ui_dialog_open_entry(E.app, title, message, false, buttons, 2, 0, dialog_done, NULL);
    if (E.dlg) ui_dialog_set_text(E.dlg, start);
}

static void save_as(void)
{
    char s[PATH_MAX + 16];
    if (E.path[0]) {
        snprintf(s, sizeof s, "%s", E.path);
        if (E.info.readonly) {   /* (a copy, in UTF-8, beside it) */
            char *dot = strrchr(s, '.'), *sl = strrchr(s, '/');
            char ext[64] = "";
            if (dot && (!sl || dot > sl)) { snprintf(ext, sizeof ext, "%s", dot); *dot = 0; }
            size_t l = strlen(s);
            snprintf(s + l, sizeof s - l, "-utf8%s", ext);
        }
    } else home_file("Untitled.txt", s, sizeof s);
    ask_path(D_SAVE_AS, "Save as - Text Editor", "Save the text (in UTF-8) as:", s, "Save");
}

static void do_new(void)
{
    te_free(&E.doc);
    te_init(&E.doc);
    memset(&E.info, 0, sizeof E.info);
    E.path[0] = 0;
    reset_view();
    watch_file();
    set_title();
    say("A new text");
}

static void after_saved_or_not(void)
{
    int p = E.pending;
    E.pending = 0;
    if (p == 1) do_new();
    else if (p == 2) {
        char s[PATH_MAX];
        if (E.path[0]) { snprintf(s, sizeof s, "%s", E.path); char *sl = strrchr(s, '/'); if (sl) sl[1] = 0; }
        else home_file("", s, sizeof s);
        ask_path(D_OPEN, "Open - Text Editor", "Open a text file:", s, "Open");
    } else if (p == 3) ui_app_quit(E.app);
    else if (p == 4) load(E.pending_path);
    else if (p == 5) load(E.path);   /* Reload */
}

/* New, Open, Close, a file dropped: the changes saved first, if wanted */
static void unless_changed(int what)
{
    E.pending = what;
    if (!te_modified(&E.doc)) { after_saved_or_not(); return; }
    if (E.dlg) return;
    const char *const buttons[] = { "~Save", "~Don't save", "Cancel" };
    char m[PATH_MAX + 80];
    snprintf(m, sizeof m, "Save the changes to %s?", base_name());
    E.dlg_kind = D_ASK_SAVE;
    E.dlg = ui_dialog_open(E.app, "Text Editor", m, buttons, 3, 0, dialog_done, NULL);
}

static void disk_changed(void)
{
    if (E.dlg || E.asking_disk) return;
    E.asking_disk = true;
    const char *const buttons[] = { "~Reload", "~Keep mine" };
    char m[PATH_MAX + 200];
    snprintf(m, sizeof m, "%s was changed by another program.\n"
                          "Reload it (your changes here are lost), or keep yours (saving them replaces the other program's).",
             base_name());
    E.dlg_kind = D_DISK;
    E.dlg = ui_dialog_open(E.app, "Text Editor", m, buttons, 2, 0, dialog_done, NULL);
    if (E.dlg) ui_dialog_set_kind(E.dlg, UI_DIALOG_QUESTION);
}

static void on_inotify(void *arg, int fd, short re)
{
    (void)arg; (void)re;
    char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
    ssize_t n = read(fd, buf, sizeof buf);
    if (n <= 0 || !E.path[0]) return;
    const char *bn = strrchr(E.path, '/');
    bn = bn ? bn + 1 : E.path;
    bool ours = false;
    for (char *p = buf; p < buf + n;) {
        struct inotify_event *ev = (struct inotify_event *)p;
        if (ev->len && !strcmp(ev->name, bn)) ours = true;
        p += sizeof *ev + ev->len;
    }
    if (!ours) return;
    struct stat st;
    if (stat(E.path, &st) != 0) {   /* gone */
        if (E.have_disk) { E.have_disk = false; say("%s was deleted or moved: Save writes it again", bn); }
        return;
    }
    if (same_as_disk(&st)) return;   /* (our own save) */
    disk_changed();
}

/* ----------------------------------------------------------- find and replace */

static void find_close_done(void) { E.find = NULL; }

static bool read_find_form(void)
{
    if (!E.find) return E.needle[0] != 0;
    snprintf(E.needle, sizeof E.needle, "%s", ui_dialog_field(E.find, E.f_find) ? ui_dialog_field(E.find, E.f_find) : "");
    snprintf(E.with, sizeof E.with, "%s", ui_dialog_field(E.find, E.f_with) ? ui_dialog_field(E.find, E.f_with) : "");
    E.m_case = ui_dialog_checked(E.find, E.c_case);
    E.m_whole = ui_dialog_checked(E.find, E.c_whole);
    E.m_back = ui_dialog_checked(E.find, E.c_back);
    return E.needle[0] != 0;
}

static void find_say(const char *m)
{
    if (E.find) ui_dialog_set_message(E.find, m);
    say("%s", m);
}

static bool find_next(bool backwards)
{
    if (!E.needle[0]) { find_say("Nothing to find"); return false; }
    size_t sa = E.cur < E.anc ? E.cur : E.anc, sb = E.cur < E.anc ? E.anc : E.cur, a, b;
    if (!te_find(&E.doc, E.needle, backwards ? sa : sb, E.m_case, E.m_whole, backwards, &a, &b)) {
        char m[600];
        snprintf(m, sizeof m, "\"%s\" not found", E.needle);
        find_say(m);
        return false;
    }
    E.anc = a;
    E.cur = b;
    E.goal_x = -1;
    show_cursor();
    size_t n = te_count(&E.doc, E.needle, E.m_case, E.m_whole), k = 0;
    size_t i = 0, c, d;
    while (te_find(&E.doc, E.needle, i, E.m_case, E.m_whole, false, &c, &d) && c >= i && c <= a) { k++; i = d; if (c == a) break; }
    char m[200];
    snprintf(m, sizeof m, "%zu found; this is the %zu%s", n, k, k % 10 == 1 && k % 100 != 11 ? "st" : k % 10 == 2 && k % 100 != 12 ? "nd" : k % 10 == 3 && k % 100 != 13 ? "rd" : "th");
    find_say(m);
    return true;
}

static bool sel_is_match(void)
{
    size_t sa = E.cur < E.anc ? E.cur : E.anc, sb = E.cur < E.anc ? E.anc : E.cur, a, b;
    return sb > sa && sb - sa == strlen(E.needle) && te_find(&E.doc, E.needle, sa, E.m_case, E.m_whole, false, &a, &b) && a == sa;
}

static bool refuse_readonly(void)
{
    if (!E.info.readonly) return false;
    say("Read-only (not UTF-8): Save as... makes a copy in UTF-8 to edit");
    return true;
}

static void find_done(void *ctx, int choice)
{
    (void)ctx;
    if (choice < 0 || choice >= 3) { find_close_done(); damage(); return; }   /* Close, Escape */
    if (!read_find_form()) { find_say("Type what to find"); return; }
    if (choice == 0) find_next(E.m_back);
    else if (choice == 1) {   /* Replace: the one selected, then the next */
        if (refuse_readonly()) return;
        if (sel_is_match()) {
            size_t sa = E.cur < E.anc ? E.cur : E.anc, sb = E.cur < E.anc ? E.anc : E.cur;
            E.cur = E.anc = te_replace(&E.doc, sa, sb, E.with, strlen(E.with), false);
            if (E.m_back) E.cur = E.anc = sa;
            E.rows_stale = true;
        }
        find_next(E.m_back);
    } else {
        if (refuse_readonly()) return;
        size_t n = te_replace_all(&E.doc, E.needle, E.with, E.m_case, E.m_whole);
        E.rows_stale = true;
        if (E.cur > E.doc.len) E.cur = E.doc.len;
        E.anc = E.cur;
        char m[200];
        if (n) snprintf(m, sizeof m, "Replaced %zu", n);
        else snprintf(m, sizeof m, "\"%.150s\" not found", E.needle);
        find_say(m);
    }
    damage();
}

static void open_find(void)
{
    if (E.find) { ui_surface_damage_all(ui_dialog_surface(E.find)); ui_dialog_focus_field(E.find, E.f_find); return; }
    size_t sa = E.cur < E.anc ? E.cur : E.anc, sb = E.cur < E.anc ? E.anc : E.cur;
    if (sb > sa && sb - sa < sizeof E.needle && !memchr(E.doc.s + sa, '\n', sb - sa)) {   /* (the selection: what to find) */
        memcpy(E.needle, E.doc.s + sa, sb - sa);
        E.needle[sb - sa] = 0;
    }
    const char *const buttons[] = { "~Find next", "~Replace", "Replace ~all", "Close" };
    char m[PATH_MAX + 40];
    snprintf(m, sizeof m, "Find and replace in %s.", base_name());
    E.find = ui_dialog_open(E.app, "Find and Replace - Text Editor", m, buttons, 4, 0, find_done, NULL);
    if (!E.find) return;
    ui_dialog_set_kind(E.find, UI_DIALOG_PLAIN);
    ui_dialog_keep_open(E.find, 0x7);
    E.f_find = ui_dialog_add_field(E.find, "F~ind:", E.needle, false);
    E.f_with = ui_dialog_add_field(E.find, "Replace ~with:", E.with, false);
    E.c_case = ui_dialog_add_check(E.find, "Match ~case", E.m_case);
    E.c_whole = ui_dialog_add_check(E.find, "Wh~ole words", E.m_whole);
    E.c_back = ui_dialog_add_check(E.find, "Search ~backwards", E.m_back);
    ui_dialog_focus_field(E.find, E.f_find);
}

/* ----------------------------------------------------------- dialogs' answers */

static void dialog_done(void *ctx, int choice)
{
    (void)ctx;
    ui_dialog *d = E.dlg;
    int kind = E.dlg_kind;
    E.dlg = NULL;
    char t[PATH_MAX] = "";
    if (d && (kind == D_OPEN || kind == D_SAVE_AS || kind == D_GOTO || kind == D_FONT)) {
        const char *s = ui_dialog_text(d);
        if (s) snprintf(t, sizeof t, "%s", s);
        if (t[0] == '~' && getenv("HOME")) { char u[PATH_MAX]; snprintf(u, sizeof u, "%s%s", getenv("HOME"), t + 1); snprintf(t, sizeof t, "%s", u); }
    }
    switch (kind) {
    case D_OPEN:
        if (choice == 0 && t[0]) load(t);
        break;
    case D_SAVE_AS:
        if (choice == 0 && t[0]) { if (save_to(t)) after_saved_or_not(); }
        else E.pending = 0;
        break;
    case D_ASK_SAVE:
        if (choice == 0) { if (save()) after_saved_or_not(); }
        else if (choice == 1) after_saved_or_not();
        else E.pending = 0;
        break;
    case D_GOTO:
        if (choice == 0 && t[0]) {
            long n = strtol(t, NULL, 10);
            if (n < 1) n = 1;
            if ((size_t)n > E.doc.nl) n = (long)E.doc.nl;
            E.cur = E.anc = te_line_start(&E.doc, (size_t)n - 1);
            E.goal_x = -1;
            show_cursor();
        }
        break;
    case D_FONT:
        if (choice == 0 && t[0]) {
            if (!ui_font_valid(t)) say("Not a font: %s (as the Font Palette names them: 12.Monospace)", t);
            else { set_font(t); conf_set("font", E.font_spec); show_cursor(); say("Font: %s", E.font_spec); }
        }
        break;
    case D_DISK:
        E.asking_disk = false;
        if (choice == 0) { size_t c = E.cur; if (load(E.path)) { E.cur = E.anc = c > E.doc.len ? E.doc.len : te_prev(&E.doc, te_next(&E.doc, c)); show_cursor(); say("Reloaded"); } }
        else { struct stat st; if (stat(E.path, &st) == 0) { E.disk = st; E.have_disk = true; } say("Kept yours: Save replaces the file"); }
        break;
    default:
        break;
    }
    damage();
}

/* ----------------------------------------------------------- editing */

static void select_none(void) { E.anc = E.cur; }

static void edited(void)
{
    E.rows_stale = true;
    E.goal_x = -1;
    show_cursor();
    ime_place();
    damage();
}

static void insert(const char *s, size_t n, bool typed)
{
    if (refuse_readonly()) return;
    size_t sa = E.cur < E.anc ? E.cur : E.anc, sb = E.cur < E.anc ? E.anc : E.cur;
    if (sa == sb && E.overwrite && typed && n && *s != '\n' && sa < E.doc.len && E.doc.s[sa] != '\n') sb = te_next(&E.doc, sa);
    E.cur = E.anc = te_replace(&E.doc, sa, sb, s, n, typed && sa == sb);   /* (typing runs together for undo) */
    edited();
}

static void delete_dir(int dir, bool word)
{
    if (refuse_readonly()) return;
    size_t sa = E.cur < E.anc ? E.cur : E.anc, sb = E.cur < E.anc ? E.anc : E.cur;
    if (sa == sb) {
        if (dir < 0) sa = word ? te_word_left(&E.doc, sa) : te_prev(&E.doc, sa);
        else sb = word ? te_word_right(&E.doc, sb) : te_next(&E.doc, sb);
    }
    if (sa == sb) return;
    E.cur = E.anc = te_replace(&E.doc, sa, sb, "", 0, !word);
    edited();
}

static void copy_sel(bool cut)
{
    size_t sa = E.cur < E.anc ? E.cur : E.anc, sb = E.cur < E.anc ? E.anc : E.cur;
    if (sa == sb) { say("Nothing selected"); return; }
    char *t = strndup(E.doc.s + sa, sb - sa);
    ui_clipboard_set(t);
    free(t);
    if (cut) {
        if (refuse_readonly()) return;
        E.cur = E.anc = te_replace(&E.doc, sa, sb, "", 0, false);
        edited();
    }
}

static void paste(void)
{
    const char *c = ui_clipboard_text();
    if (!c || !*c) { say("Nothing to paste"); return; }
    size_t n;
    char *t = te_clean(c, strlen(c), &n);
    te_group_begin(&E.doc);
    insert(t, n, false);
    te_group_end(&E.doc);
    free(t);
}

static void undo(bool back)
{
    if (refuse_readonly()) return;
    size_t a, b;
    if (!(back ? te_undo(&E.doc, &a, &b) : te_redo(&E.doc, &a, &b))) { say("Nothing to %s", back ? "undo" : "redo"); return; }
    E.anc = a;
    E.cur = b;
    edited();
}

/* ----------------------------------------------------------- moving */

static void move_to(size_t pos, bool extend)
{
    E.cur = pos > E.doc.len ? E.doc.len : pos;
    if (!extend) E.anc = E.cur;
    show_cursor();
    ime_place();
    damage();
}

static void move_rows(long n, bool extend)
{
    layout_rows();
    size_t r = row_of(E.cur);
    if (E.goal_x < 0) E.goal_x = x_in_row(r, E.cur);
    long nr = (long)r + n;
    if (nr < 0) { double g = E.goal_x; move_to(0, extend); E.goal_x = g; return; }
    if (nr >= (long)E.nrows) { double g = E.goal_x; move_to(E.doc.len, extend); E.goal_x = g; return; }
    double g = E.goal_x;
    size_t p = hit_in_row((size_t)nr, g);
    /* (a wrapped row's end is the next row's start: kept in this row) */
    if (p == E.rows[nr].b && (size_t)nr + 1 < E.nrows && E.rows[nr + 1].a == p && p > E.rows[nr].a) p = te_prev(&E.doc, p);
    move_to(p, extend);
    E.goal_x = g;
}

/* ----------------------------------------------------------- menus */

static void about(void)
{
    if (E.dlg) return;
    const char *const b[] = { "OK" };
    E.dlg_kind = D_INFO;
    E.dlg = ui_dialog_open(E.app, "Text Editor",
                           "Text Editor, Objectspace's own.\n"
                           "Ctrl+O open, Ctrl+S save; Ctrl+Z undo, Ctrl+Y redo; Ctrl+F find and replace, F3 the next, "
                           "Shift+F3 the one before; Ctrl+G go to a line; Ctrl+Plus and Ctrl+Minus the font bigger and smaller; "
                           "Insert typing over; Ctrl+arrows by words.", b, 1, 0, dialog_done, NULL);
    if (E.dlg) ui_dialog_set_kind(E.dlg, UI_DIALOG_INFO);
}

static void font_by(int d)
{
    char fam[200];
    double pt = 11;
    const char *dot = strchr(E.font_spec, '.');
    if (dot) { pt = atof(E.font_spec); snprintf(fam, sizeof fam, "%s", dot + 1); }
    else snprintf(fam, sizeof fam, "%s", E.font_spec);
    pt += d;
    if (pt < 6) pt = 6;
    if (pt > 72) pt = 72;
    char spec[220];
    snprintf(spec, sizeof spec, "%g.%s", pt, fam);
    if (!ui_font_valid(spec)) return;
    set_font(spec);
    conf_set("font", E.font_spec);
    show_cursor();
    say("Font: %s", E.font_spec);
}

static void menu_chosen(void *arg, int64_t id)
{
    (void)arg;
    switch (id) {
    case 101: unless_changed(1); break;
    case 102: unless_changed(2); break;
    case 103: save(); break;
    case 104: save_as(); break;
    case 105: if (E.path[0]) unless_changed(5); break;
    case 106: unless_changed(3); break;
    case 201: undo(true); break;
    case 202: undo(false); break;
    case 203: copy_sel(true); break;
    case 204: copy_sel(false); break;
    case 205: paste(); break;
    case 206: delete_dir(1, false); break;
    case 207: E.anc = 0; E.cur = E.doc.len; damage(); break;
    case 301: open_find(); break;
    case 302: if (E.find) read_find_form(); if (E.needle[0]) find_next(false); else open_find(); break;
    case 303: if (E.find) read_find_form(); if (E.needle[0]) find_next(true); else open_find(); break;
    case 304: { char s[32]; snprintf(s, sizeof s, "%zu", te_line_of(&E.doc, E.cur) + 1);
                char m[80]; snprintf(m, sizeof m, "Go to line (1 to %zu):", E.doc.nl);
                ask_path(D_GOTO, "Go to line - Text Editor", m, s, "Go"); break; }
    case 401: E.wrap = !E.wrap; conf_set("wrap", E.wrap ? "1" : "0"); E.rows_stale = true; show_cursor(); break;
    case 402: ask_path(D_FONT, "Font - Text Editor", "The font, as the Font Palette names it (size.family):", E.font_spec, "OK"); break;
    case 403: font_by(1); break;
    case 404: font_by(-1); break;
    case 501: about(); break;
    default: break;
    }
    damage();
}

static void open_menu(int m, uint32_t serial)
{
    ui_menu_item it[16];
    size_t n = 0;
    bool sel = E.cur != E.anc, ro = E.info.readonly;
#define ADD(i, l, on) it[n++] = (ui_menu_item){ .id = (i), .label = (char *)(l), .enabled = (on) }
#define SEP() it[n++] = (ui_menu_item){ .id = 0, .label = (char *)"-" }
    switch (m) {
    case 0:
        ADD(101, "New\tCtrl+N", true); ADD(102, "Open...\tCtrl+O", true); ADD(103, "Save\tCtrl+S", true);
        ADD(104, "Save as...", true); ADD(105, "Reload", E.path[0] != 0); SEP(); ADD(106, "Close", true);
        break;
    case 1:
        ADD(201, "Undo\tCtrl+Z", !ro && te_can_undo(&E.doc)); ADD(202, "Redo\tCtrl+Y", !ro && te_can_redo(&E.doc)); SEP();
        ADD(203, "Cut\tCtrl+X", sel && !ro); ADD(204, "Copy\tCtrl+C", sel); ADD(205, "Paste\tCtrl+V", !ro);
        ADD(206, "Delete\tDelete", !ro); SEP(); ADD(207, "Select all\tCtrl+A", true);
        break;
    case 2:
        ADD(301, "Find and Replace...\tCtrl+F", true); ADD(302, "Find next\tF3", true);
        ADD(303, "Find previous\tShift+F3", true); SEP(); ADD(304, "Go to line...\tCtrl+G", true);
        break;
    case 3:
        ADD(401, "Wrap lines", true);
        it[n - 1].checked = E.wrap;
        ADD(402, "Font...", true); ADD(403, "Bigger\tCtrl++", true); ADD(404, "Smaller\tCtrl+-", true);
        break;
    default:
        ADD(501, "About and keys", true);
        break;
    }
#undef ADD
#undef SEP
    ui_rect t = menu_title_rect(m);
    ui_menu_popup(E.win, it, n, t.x, t.y + t.h, serial, menu_chosen, NULL);
}

/* ----------------------------------------------------------- input */

static void scroll_rows(long n)
{
    layout_rows();
    long t = (long)E.top + n;
    E.top = t < 0 ? 0 : (size_t)t;
    clamp_top();
    damage();
}

static size_t pos_at(double x, double y)
{
    layout_rows();
    ui_rect t = text_rect();
    double ry = floor((y - t.y) / E.lh);
    long r = (long)E.top + (long)ry;
    if (r < 0) return 0;
    if (r >= (long)E.nrows) return E.doc.len;
    size_t p = hit_in_row((size_t)r, x - t.x + E.hx);
    if (p == E.rows[r].b && (size_t)r + 1 < E.nrows && E.rows[r + 1].a == p && p > E.rows[r].a) p = te_prev(&E.doc, p);
    return p;
}

static void e_pointer(ui_surface *s, const ui_pointer_event *e)
{
    ui_hit h = ui_frame_hit(s, e->x, e->y);
    bool busy = E.selecting || E.thumb_drag;
    if ((e->kind != UI_PRESS || h != UI_HIT_CLIENT) && !busy) ui_frame_pointer(s, e);
    if (h != UI_HIT_CLIENT && !busy) return;
    ui_rect bx = box_rect(), sbr = sb_rect();
    if (e->kind == UI_WHEEL) {
        long n = (long)(fabs(e->wheel) / E.lh + 0.5);
        if (n < 1) n = 1;
        if (e->mods & UI_MOD_CTRL) { font_by(e->wheel < 0 ? 1 : -1); return; }
        if ((e->mods & UI_MOD_SHIFT) && !E.wrap) { E.hx = fmax(0, E.hx + (e->wheel > 0 ? 4 : -4) * E.cw); damage(); return; }
        scroll_rows(e->wheel > 0 ? n * 3 : -n * 3);
        return;
    }
    if (e->kind == UI_MOTION) {
        if (E.thumb_drag) {
            double track = sbr.h - 2 * SB_W, total = (double)E.nrows, shown = (double)page_rows();
            double th = total <= shown ? track : fmax(16, track * shown / total);
            double f = (e->y - E.thumb_off - (sbr.y + SB_W)) / fmax(1, track - th);
            long t = (long)llround(f * fmax(0, total - shown));
            E.top = t < 0 ? 0 : (size_t)t;
            clamp_top();
            damage();
        } else if (E.selecting) {
            ui_rect t = text_rect();
            if (e->y < t.y && E.top) scroll_rows(-1);
            else if (e->y > t.y + t.h) scroll_rows(1);
            E.cur = pos_at(e->x, fmin(fmax(e->y, t.y), t.y + t.h - 1));
            E.goal_x = -1;
            damage();
        }
        return;
    }
    if (e->kind == UI_RELEASE) {
        if (E.selecting) { E.selecting = false; ime_place(); }
        E.thumb_drag = false;
        return;
    }
    if (e->kind != UI_PRESS) return;
    for (int m = 0; m < NMENUS; m++)
        if (ui_rect_has(menu_title_rect(m), e->x, e->y)) { open_menu(m, e->serial); return; }
    if (ui_rect_has(sbr, e->x, e->y)) {
        double track = sbr.h - 2 * SB_W, total = (double)E.nrows, shown = (double)page_rows();
        double th = total <= shown ? track : fmax(16, track * shown / total);
        double maxtop = total > shown ? total - shown : 1;
        double ty = sbr.y + SB_W + (track - th) * fmin(1, (double)E.top / maxtop);
        if (e->y < sbr.y + SB_W) scroll_rows(-1);
        else if (e->y > sbr.y + sbr.h - SB_W) scroll_rows(1);
        else if (e->y < ty) scroll_rows(-(long)page_rows());
        else if (e->y > ty + th) scroll_rows((long)page_rows());
        else { E.thumb_drag = true; E.thumb_off = e->y - ty; }
        return;
    }
    if (!ui_rect_has(bx, e->x, e->y)) return;
    if (e->button == UI_BTN2) {   /* the edit menu where clicked */
        ui_menu_item it[6];
        bool sel = E.cur != E.anc, ro = E.info.readonly;
        size_t n = 0;
        it[n++] = (ui_menu_item){ .id = 203, .label = (char *)"Cut", .enabled = sel && !ro };
        it[n++] = (ui_menu_item){ .id = 204, .label = (char *)"Copy", .enabled = sel };
        it[n++] = (ui_menu_item){ .id = 205, .label = (char *)"Paste", .enabled = !ro };
        it[n++] = (ui_menu_item){ .id = 0, .label = (char *)"-" };
        it[n++] = (ui_menu_item){ .id = 207, .label = (char *)"Select all", .enabled = true };
        ui_menu_popup(E.win, it, n, e->x, e->y, e->serial, menu_chosen, NULL);
        return;
    }
    if (e->button != UI_BTN1) return;
    size_t p = pos_at(e->x, e->y);
    if (e->clicks == 2) {
        size_t a, b;
        te_word_at(&E.doc, p, &a, &b);
        E.anc = a;
        E.cur = b;
    } else {
        E.cur = p;
        if (!(e->mods & UI_MOD_SHIFT)) E.anc = p;
        E.selecting = true;
    }
    E.goal_x = -1;
    ime_place();
    damage();
}

static void e_key(ui_surface *s, const ui_key_event *e)
{
    (void)s;
    bool ctrl = e->mods & UI_MOD_CTRL, shift = e->mods & UI_MOD_SHIFT;
    uint32_t k = e->sym >= XKB_KEY_A && e->sym <= XKB_KEY_Z ? e->sym + 32 : e->sym;
    if (e->alt_tap) { open_menu(0, ui_app_input_serial(E.app)); return; }
    if (e->mods & UI_MOD_ALT) {   /* a menu by its letter */
        for (int m = 0; m < NMENUS; m++) if (k == (uint32_t)(menu_titles[m][0] | 32)) { open_menu(m, ui_app_input_serial(E.app)); return; }
        return;
    }
    if (ctrl) {
        switch (k) {
        case XKB_KEY_z: undo(!shift); return;
        case XKB_KEY_y: undo(false); return;
        case XKB_KEY_s: save(); return;
        case XKB_KEY_o: unless_changed(2); return;
        case XKB_KEY_n: unless_changed(1); return;
        case XKB_KEY_c: case XKB_KEY_Insert: copy_sel(false); return;
        case XKB_KEY_x: copy_sel(true); return;
        case XKB_KEY_v: paste(); return;
        case XKB_KEY_a: menu_chosen(NULL, 207); return;
        case XKB_KEY_f: case XKB_KEY_h: open_find(); return;
        case XKB_KEY_g: menu_chosen(NULL, 304); return;
        case XKB_KEY_plus: case XKB_KEY_equal: case XKB_KEY_KP_Add: font_by(1); return;
        case XKB_KEY_minus: case XKB_KEY_KP_Subtract: font_by(-1); return;
        case XKB_KEY_Left: move_to(te_word_left(&E.doc, E.cur), shift); return;
        case XKB_KEY_Right: move_to(te_word_right(&E.doc, E.cur), shift); return;
        case XKB_KEY_Home: move_to(0, shift); return;
        case XKB_KEY_End: move_to(E.doc.len, shift); return;
        case XKB_KEY_BackSpace: delete_dir(-1, true); return;
        case XKB_KEY_Delete: delete_dir(1, true); return;
        case XKB_KEY_Up: scroll_rows(-1); return;
        case XKB_KEY_Down: scroll_rows(1); return;
        default: return;
        }
    }
    switch (e->sym) {
    case XKB_KEY_F10: open_menu(0, ui_app_input_serial(E.app)); return;
    case XKB_KEY_F3: menu_chosen(NULL, shift ? 303 : 302); return;
    case XKB_KEY_Left: if (!shift && E.cur != E.anc) move_to(E.cur < E.anc ? E.cur : E.anc, false); else move_to(te_prev(&E.doc, E.cur), shift); E.goal_x = -1; return;
    case XKB_KEY_Right: if (!shift && E.cur != E.anc) move_to(E.cur > E.anc ? E.cur : E.anc, false); else move_to(te_next(&E.doc, E.cur), shift); E.goal_x = -1; return;
    case XKB_KEY_Up: move_rows(-1, shift); return;
    case XKB_KEY_Down: move_rows(1, shift); return;
    case XKB_KEY_Page_Up: E.top = E.top > page_rows() ? E.top - page_rows() : 0; move_rows(-(long)page_rows(), shift); return;
    case XKB_KEY_Page_Down: E.top += page_rows(); clamp_top(); move_rows((long)page_rows(), shift); return;
    case XKB_KEY_Home: case XKB_KEY_KP_Home: {
        layout_rows();
        size_t r = row_of(E.cur), a = E.rows[r].a, first = a;   /* the text's start first, then the row's */
        while (first < E.rows[r].b && (E.doc.s[first] == ' ' || E.doc.s[first] == '\t')) first++;
        move_to(E.cur == first ? a : first, shift);
        E.goal_x = -1;
        return;
    }
    case XKB_KEY_End: case XKB_KEY_KP_End: {
        layout_rows();
        size_t r = row_of(E.cur), b = E.rows[r].b;
        if (r + 1 < E.nrows && E.rows[r + 1].a == b && b > E.rows[r].a) b = te_prev(&E.doc, b);   /* (a wrapped row: before its last) */
        move_to(b, shift);
        E.goal_x = -1;
        return;
    }
    case XKB_KEY_BackSpace: delete_dir(-1, false); return;
    case XKB_KEY_Delete: case XKB_KEY_KP_Delete:
        if (shift) copy_sel(true);
        else delete_dir(1, false);
        return;
    case XKB_KEY_Insert:
        if (shift) paste();
        else { E.overwrite = !E.overwrite; damage(); }
        return;
    case XKB_KEY_Escape: if (E.cur != E.anc) { select_none(); damage(); } return;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: insert("\n", 1, true); return;
    case XKB_KEY_Tab: insert("\t", 1, true); return;
    default: break;
    }
    if (e->utf8[0] && (unsigned char)e->utf8[0] >= 0x20 && e->utf8[0] != 0x7f) insert(e->utf8, strlen(e->utf8), true);
}

static void e_resized(ui_surface *s, double w, double h)
{
    (void)w; (void)h;
    E.rows_stale = true;
    show_cursor();
    ime_place();
    ui_surface_damage_all(s);
}

static void e_focus(ui_surface *s, bool on)
{
    E.focused = on;
    if (on) ime_place();
    ui_surface_damage_all(s);
}

static void e_close(ui_surface *s)
{
    (void)s;
    unless_changed(3);
}

static uint32_t e_drag_motion(ui_surface *s, double x, double y, const char *const *mimes, size_t n, uint32_t src_actions,
                              unsigned mods, const char **mime)
{
    (void)s; (void)x; (void)y; (void)src_actions; (void)mods;
    for (size_t i = 0; i < n; i++) if (!strcmp(mimes[i], "text/uri-list")) { *mime = mimes[i]; return UI_DND_COPY; }
    for (size_t i = 0; i < n; i++)
        if (!strcmp(mimes[i], "text/plain;charset=utf-8") || !strcmp(mimes[i], "text/plain")) { *mime = mimes[i]; return UI_DND_COPY; }
    return 0;
}

static uint32_t e_drop(ui_surface *s, double x, double y, const char *mime, const char *data, size_t len, uint32_t action,
                       uint32_t start_action, unsigned mods)
{
    (void)s; (void)action; (void)start_action; (void)mods;
    if (!strcmp(mime, "text/uri-list")) {   /* a file: opened (the first) */
        char p[PATH_MAX] = "";
        size_t o = 0;
        const char *q = data, *end = data + len;
        if (len > 7 && !strncmp(q, "file://", 7)) q += 7;
        while (q < end && *q != '\r' && *q != '\n' && o + 1 < sizeof p) {
            if (*q == '%' && q + 2 < end) { char hx[3] = { q[1], q[2], 0 }; p[o++] = (char)strtol(hx, NULL, 16); q += 3; }
            else p[o++] = *q++;
        }
        p[o] = 0;
        if (!p[0]) return 0;
        snprintf(E.pending_path, sizeof E.pending_path, "%s", p);
        unless_changed(4);
        return UI_DND_COPY;
    }
    if (refuse_readonly()) return 0;   /* text: put where dropped */
    E.cur = E.anc = pos_at(x, y);
    size_t n;
    char *t = te_clean(data, len, &n);
    te_group_begin(&E.doc);
    insert(t, n, false);
    te_group_end(&E.doc);
    free(t);
    return UI_DND_COPY;
}

static const ui_surface_ops e_ops = {
    .draw = e_draw, .pointer = e_pointer, .key = e_key, .resized = e_resized, .focus = e_focus, .close = e_close,
    .drag_motion = e_drag_motion, .drop = e_drop,
};

/* ----------------------------------------------------------- the first start */

/* Installed (its .desktop file found): Objectspace's program for text
 * files, in Objectspace's sessions only (objectspace-mimeapps.list; GNOME's
 * mimeapps.list untouched), unless one is already set there. Once. */
static void first_start(void)
{
    char done[8];
    if (conf_get("default_set", done, sizeof done)) return;
    const char *dh = getenv("XDG_DATA_HOME"), *dd = getenv("XDG_DATA_DIRS"), *h = getenv("HOME");
    char dirs[1024], p[PATH_MAX];
    if (dh && *dh) snprintf(dirs, sizeof dirs, "%s:%s", dh, dd && *dd ? dd : "/usr/local/share:/usr/share");
    else snprintf(dirs, sizeof dirs, "%s/.local/share:%s", h ? h : "", dd && *dd ? dd : "/usr/local/share:/usr/share");
    bool installed = false;
    for (char *s = dirs, *t; !installed && (t = strsep(&s, ":"));) {
        snprintf(p, sizeof p, "%s/applications/" APP_ID ".desktop", t);
        installed = *t && access(p, R_OK) == 0;
    }
    if (!installed) return;   /* (a build tree's: tried again when installed) */
    const char *xc = getenv("XDG_CONFIG_HOME");
    char list[PATH_MAX], line[1024];
    if (xc && *xc) snprintf(list, sizeof list, "%s/objectspace-mimeapps.list", xc);
    else snprintf(list, sizeof list, "%s/.config/objectspace-mimeapps.list", h ? h : "/tmp");
    /* its [Default Applications], text/plain added if not there */
    FILE *in = fopen(list, "r");
    char *out = NULL;
    size_t on = 0;
    FILE *o = open_memstream(&out, &on);
    bool in_def = false, has = false, had_section = false;
    while (in && fgets(line, sizeof line, in)) {
        if (line[0] == '[') {
            if (in_def && !has) { fprintf(o, "text/plain=%s.desktop;\n", APP_ID); has = true; }
            in_def = !strncmp(line, "[Default Applications]", 22);
            had_section |= in_def;
        } else if (in_def && !strncmp(line, "text/plain=", 11)) has = true;
        fputs(line, o);
    }
    if (in) fclose(in);
    if (!had_section) { fprintf(o, "%s[Default Applications]\ntext/plain=%s.desktop;\n", on ? "\n" : "", APP_ID); }
    else if (in_def && !has) fprintf(o, "text/plain=%s.desktop;\n", APP_ID);
    fclose(o);
    mkdirs_for(list);
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof tmp, "%s.new", list);
    FILE *w = fopen(tmp, "w");
    if (w) {
        fwrite(out, 1, on, w);
        if (fclose(w) == 0) rename(tmp, list);
    }
    free(out);
    conf_set("default_set", "1");
}

/* ----------------------------------------------------------- self-tests */

/* OSD_TEXTEDIT_SELFTEST=ime: Korean through the input method, as the
 * compositor's would send it: "한" composed (shown underlined), then
 * "한글" committed; saved; said on stderr. */
static void selftest_tick(void *arg, int fd, short re)
{
    (void)arg; (void)re;
    uint64_t n;
    if (read(fd, &n, sizeof n) < 0) {}
    switch (E.st_step++) {
    case 0: ime_place(); ui_text_input_inject(E.app, NULL, "한"); damage(); break;
    case 1:
        fprintf(stderr, "selftest ime: preedit %s\n", E.preedit_drawn ? "shown" : "not shown");
        ui_text_input_inject(E.app, "한글", NULL);
        damage();
        break;
    case 2:
        save();
        fprintf(stderr, "selftest ime: saved\n");
        break;
    default:
        ui_app_unwatch_fd(E.app, fd);
        close(fd);
        break;
    }
}

/* ----------------------------------------------------------- main */

static void prefs_changed(void)
{
    term_prefs n;
    if (!term_setup_read(&n)) return;
    E.prefs = n;
    ui_app_restyle(E.app);
    ui_frame_damage(E.win);
    damage();
}

int main(int argc, char **argv)
{
    const char *file = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--version")) { printf("osd-textedit %s\n", OSD_VERSION); return 0; }
        if (argv[i][0] == '-' && argv[i][1] && strcmp(argv[i], "--")) {
            fprintf(stderr, "usage: osd-textedit [FILE]\n");
            return 2;
        }
        if (!strcmp(argv[i], "--") && i + 1 < argc) { file = argv[++i]; continue; }
        file = argv[i];
    }
    E.app = ui_app_new();
    if (!E.app) return 1;
    E.ino_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    E.ino_wd = -1;
    E.st_fd = -1;
    if (E.ino_fd >= 0) ui_app_watch_fd(E.app, E.ino_fd, POLLIN, on_inotify, NULL);
    term_setup_read(&E.prefs);   /* the scheme in use; the System's Terminal font */
    char spec[200] = "", w[8] = "1";
    if (!conf_get("font", spec, sizeof spec)) snprintf(spec, sizeof spec, "%s", E.prefs.font);
    set_font(spec);
    conf_get("wrap", w, sizeof w);
    E.wrap = strcmp(w, "0") != 0;
    te_init(&E.doc);
    E.goal_x = -1;
    E.rows_stale = true;
    E.win = ui_window_new(E.app, &e_ops, NULL, APP_ID, 900, 640);
    E.ime = ui_entry_new("");
    if (file) {
        struct stat st;
        if (stat(file, &st) != 0 && errno == ENOENT) {   /* a new file: made when saved */
            snprintf(E.path, sizeof E.path, "%s", file);
            watch_file();
            say("A new file: Save makes it");
        } else load(file);
    } else say("A new text");
    set_title();
    first_start();
    term_setup_watch(E.app, &E.prefs, prefs_changed);
    const char *st = getenv("OSD_TEXTEDIT_SELFTEST");
    if (st && !strcmp(st, "ime")) {
        E.st_fd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
        struct itimerspec its = { .it_value = { 1, 500000000 }, .it_interval = { 0, 700000000 } };
        timerfd_settime(E.st_fd, 0, &its, NULL);
        ui_app_watch_fd(E.app, E.st_fd, POLLIN, selftest_tick, NULL);
    }
    ui_app_run(E.app);
    return 0;
}
