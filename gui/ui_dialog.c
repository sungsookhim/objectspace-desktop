/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Message dialogs: a message and a row of buttons (gui-design.md, Widget
 * set 5). Enter chooses the focused button (in a field: the default one),
 * Escape the last one (by convention the cancelling one), Tab moves
 * through the fields, check boxes and buttons, the arrows between the
 * buttons. With text fields (ui_dialog_open_entry, ui_dialog_add_field),
 * typing goes to the focused one; a secret one (a passphrase) shows dots,
 * cannot be copied, does not go through input methods, and is wiped when
 * the dialog closes.
 *
 * (0.9 step 5, v0.9-design.md 3; the owner's mockup of 2026-12-01: the
 * OS/2 layout, flat icons, buttons centred in every style) On an 8 px
 * grid, margins 16: the kind's icon at the left, the message's gist in
 * bold beside it and the rest below; the form's labels and fields; a
 * Details disclosure; the buttons centred at the bottom, all as wide as
 * the widest (at least 80), each with a mnemonic. The width follows the
 * content, 320 to 560 (440 at least with fields), the Dialogs font's
 * sizes making it all bigger. */
#define _GNU_SOURCE
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "ui.h"

#define M 16                     /* the margin */
#define GAP 8                    /* the grid's step */
/* (sizes for the 13-pixel font; the Dialogs font's make them bigger) */
#define LINE_H (18 + ui_dialog_grow())
#define BUTTON_H (26 + ui_dialog_grow())
#define ENTRY_H (26 + ui_dialog_grow())
#define CHECK (15 + ui_dialog_grow() / 2)
#define ICON (32 + ui_dialog_grow())
#define BUTTON_MIN (80 * ui_dialog_wider())
#define WIDTH_MIN (320 * ui_dialog_wider())
#define WIDTH_FORM (440 * ui_dialog_wider())
#define WIDTH_MAX (560 * ui_dialog_wider())

enum { F_TEXT, F_SECRET, F_CHECK };

struct field {
    int kind;
    char *label;              /* "" none (an entry dialog's field: the message asks) */
    int mnem;                 /* the mnemonic's byte in label (-1: none) */
    ui_entry *entry;          /* F_TEXT, F_SECRET */
    bool on;                  /* F_CHECK */
    ui_rect r, lr;            /* the field (or check box) and its label, client-relative */
};

struct button {
    char *label;
    int mnem;
    ui_rect r;
};

struct ui_dialog {
    ui_surface *win;
    char title[256];
    char *message;
    int kind;                 /* UI_DIALOG_AUTO: by its buttons and fields */
    char **gist, **lines;     /* the message wrapped: the bold first part, the rest */
    size_t ngist, nlines;
    struct button *buttons;
    size_t nbuttons;
    struct field *fields;
    size_t nfields;
    int def;                  /* the default button */
    int focus;                /* fields 0..nfields-1, then Details (if any), then the buttons */
    int pressed;
    ui_dialog_fn fn;
    void *ctx;
    bool done;
    unsigned keep;            /* (0.9 step 9) buttons that leave it open: bit i, button i */
    int held;                 /* a press in this field: its drag selects (-1: none) */
    char *details;            /* behind the Details disclosure (NULL: none) */
    char **dlines;
    size_t ndlines;
    bool details_open, details_sel;
    int details_mnem;
    bool laying;              /* (layout's own resize) */
    /* the layout, client-relative */
    double cw, ch, tx, tw;    /* the client's size; the text's x and width */
    ui_rect icon, disclose, dbox;
};

static ui_font mono_font(void)
{
    static ui_font f;
    static bool have;
    if (!have) { f = ui_font_named("10.Monospace"); have = true; }
    return f;
}

static double mono_line(void) { return ceil(ui_font_px(mono_font()) * 1.4); }

/* ---------------------------------------------------------------- text */

static void add_line(char ***v, size_t *n, const char *s, size_t len)
{
    *v = realloc(*v, (*n + 1) * sizeof **v);
    (*v)[(*n)++] = strndup(s, len);
}

static void free_lines(char ***v, size_t *n)
{
    for (size_t i = 0; i < *n; i++) free((*v)[i]);
    free(*v);
    *v = NULL;
    *n = 0;
}

/* Word-wrap text to width in font f (paragraphs on \n). */
static void wrap(ui_font f, const char *text, double width, char ***out, size_t *n)
{
    char *copy = strdup(text), *save = NULL;
    for (char *para = strtok_r(copy, "\n", &save); para; para = strtok_r(NULL, "\n", &save)) {
        char line[1024] = "";
        char *wsave = NULL;
        for (char *w = strtok_r(para, " ", &wsave); w; w = strtok_r(NULL, " ", &wsave)) {
            char trial[1024];
            snprintf(trial, sizeof trial, "%s%s%s", line, line[0] ? " " : "", w);
            if (line[0] && ui_text_width(f, trial) > width) {
                add_line(out, n, line, strlen(line));
                snprintf(line, sizeof line, "%s", w);
            } else {
                snprintf(line, sizeof line, "%s", trial);
            }
        }
        add_line(out, n, line, strlen(line));
    }
    free(copy);
}

/* The gist: the first paragraph, or (one paragraph) its first sentence
 * when more follows; the rest is the detail. */
static size_t gist_end(const char *m, size_t *rest)
{
    const char *nl = strchr(m, '\n');
    if (nl) { *rest = (size_t)(nl - m) + 1; return (size_t)(nl - m); }
    for (const char *p = m; *p; p++)
        if ((*p == '.' || *p == '?' || *p == '!') && p[1] == ' ' && p[2]) {
            *rest = (size_t)(p - m) + 2;
            return (size_t)(p - m) + 1;
        }
    *rest = strlen(m);
    return strlen(m);
}

static void wrap_message(ui_dialog *d, double width)
{
    free_lines(&d->gist, &d->ngist);
    free_lines(&d->lines, &d->nlines);
    size_t rest, g = gist_end(d->message, &rest);
    char *gist = strndup(d->message, g);
    wrap(UI_FONT_DIALOG_BOLD, gist, width, &d->gist, &d->ngist);
    free(gist);
    if (d->message[rest]) wrap(UI_FONT_DIALOG, d->message + rest, width, &d->lines, &d->nlines);
}

/* A label's "~" taken out; the letter after it its mnemonic. */
static char *strip_label(const char *s, int *mnem)
{
    char *o = malloc(strlen(s) + 1), *q = o;
    *mnem = -1;
    for (const char *p = s; *p; p++) {
        if (*p == '~' && p[1] && *mnem < 0) { *mnem = (int)(q - o); continue; }
        *q++ = *p;
    }
    *q = 0;
    return o;
}

static int letter_of(const char *label, int mnem) { return mnem >= 0 ? tolower((unsigned char)label[mnem]) : 0; }

/* A mnemonic for a label not given one: its words' first letters, then
 * any letter, not one taken. */
static void pick(const char *label, int *mnem, bool *used)
{
    if (*mnem >= 0) return;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; label[i]; i++) {
            unsigned char c = (unsigned char)label[i];
            if (!isalpha(c) || c >= 0x80) continue;
            if (pass == 0 && i && label[i - 1] != ' ') continue;
            if (used[tolower(c)]) continue;
            *mnem = i;
            used[tolower(c)] = true;
            return;
        }
}

static void mnemonics(ui_dialog *d)
{
    bool used[256] = { false };
    for (size_t i = 0; i < d->nbuttons; i++) if (d->buttons[i].mnem >= 0) used[letter_of(d->buttons[i].label, d->buttons[i].mnem)] = true;
    for (size_t i = 0; i < d->nfields; i++) if (d->fields[i].mnem >= 0) used[letter_of(d->fields[i].label, d->fields[i].mnem)] = true;
    for (size_t i = 0; i < d->nbuttons; i++) {
        if (d->nbuttons == 1 || !strcmp(d->buttons[i].label, "Cancel")) continue;   /* (Enter, Escape) */
        pick(d->buttons[i].label, &d->buttons[i].mnem, used);
    }
    if (d->details) { d->details_mnem = -1; pick("Details", &d->details_mnem, used); }
    for (size_t i = 0; i < d->nfields; i++)
        if (d->fields[i].label[0]) pick(d->fields[i].label, &d->fields[i].mnem, used);
}

/* Text with its mnemonic underlined. */
static void text_mnem(cairo_t *cr, ui_font f, double x, double base, const char *s, int mnem, double max_w)
{
    ui_text_draw(cr, f, x, base, s, max_w);
    if (mnem < 0) return;
    double x0 = ui_text_caret_x(f, s, (size_t)mnem), x1 = ui_text_caret_x(f, s, (size_t)mnem + 1);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, x + x0, floor(base + 2) + 0.5);
    cairo_line_to(cr, x + x1, floor(base + 2) + 0.5);
    cairo_stroke(cr);
}

/* --------------------------------------------------------------- layout */

static int kind_of(ui_dialog *d)
{
    if (d->kind != UI_DIALOG_AUTO) return d->kind;
    return d->nbuttons > 1 || d->nfields ? UI_DIALOG_QUESTION : UI_DIALOG_INFO;
}

static int focus_count(ui_dialog *d) { return (int)d->nfields + (d->details ? 1 : 0) + (int)d->nbuttons; }
static int focus_details(ui_dialog *d) { return d->details ? (int)d->nfields : -1; }
static int focus_button0(ui_dialog *d) { return (int)d->nfields + (d->details ? 1 : 0); }
static int focused_button(ui_dialog *d) { int b = d->focus - focus_button0(d); return b >= 0 && b < (int)d->nbuttons ? b : -1; }
static struct field *focused_field(ui_dialog *d) { return d->focus >= 0 && d->focus < (int)d->nfields ? &d->fields[d->focus] : NULL; }

static double button_w(ui_dialog *d)
{
    double w = BUTTON_MIN;
    for (size_t i = 0; i < d->nbuttons; i++) w = fmax(w, ceil(ui_text_width(UI_FONT_DIALOG, d->buttons[i].label)) + 24);
    return w;
}

static double label_w(ui_dialog *d)
{
    double w = 0;
    for (size_t i = 0; i < d->nfields; i++)
        if (d->fields[i].kind != F_CHECK && d->fields[i].label[0])
            w = fmax(w, ceil(ui_text_width(UI_FONT_DIALOG, d->fields[i].label)));
    return w;
}

static double border(void) { return ui_scheme_now.border; }

/* Every place, at the client width cw (fit: the width from the content). */
static void layout(ui_dialog *d, bool fit)
{
    int kind = kind_of(d);
    double icon = kind != UI_DIALOG_PLAIN ? ICON : 0;
    double tx = M + (icon ? icon + M : 0);
    double bw = button_w(d), row = (double)d->nbuttons * bw + (double)(d->nbuttons ? d->nbuttons - 1 : 0) * GAP;
    double lw = label_w(d);
    double fx = lw ? M + lw + GAP : tx;   /* fields after their labels; an entry dialog's under the text */
    double cw;
    if (fit) {
        double max_text = WIDTH_MAX - 2 * border() - tx - M;
        wrap_message(d, max_text);
        double textw = 0;
        for (size_t i = 0; i < d->ngist; i++) textw = fmax(textw, ui_text_width(UI_FONT_DIALOG_BOLD, d->gist[i]));
        for (size_t i = 0; i < d->nlines; i++) textw = fmax(textw, ui_text_width(UI_FONT_DIALOG, d->lines[i]));
        cw = fmax(tx + ceil(textw) + M, row + 2 * M);
        for (size_t i = 0; i < d->nfields; i++)
            if (d->fields[i].kind == F_CHECK)
                cw = fmax(cw, fx + CHECK + GAP + ceil(ui_text_width(UI_FONT_DIALOG, d->fields[i].label)) + M);
        double min = (d->nfields ? WIDTH_FORM : WIDTH_MIN) - 2 * border();
        if (cw < min) cw = min;
        double max = WIDTH_MAX - 2 * border();
        if (cw > max && row + 2 * M <= max) cw = max;
        cw = ceil(cw);
        if (d->details) {   /* the server's words: wrapped to the box */
            free_lines(&d->dlines, &d->ndlines);
            wrap(mono_font(), d->details, cw - 2 * M - 16, &d->dlines, &d->ndlines);
        }
    } else {
        cw = d->cw;
        wrap_message(d, cw - tx - M);
    }
    d->cw = cw;
    d->tx = tx;
    d->tw = cw - tx - M;
    d->icon = (ui_rect){ M, M, icon, icon };
    double text_h = (double)d->ngist * LINE_H + (d->nlines ? LINE_H / 2 + (double)d->nlines * LINE_H : 0);
    double y = M + fmax(icon, text_h) + M;
    for (size_t i = 0; i < d->nfields; i++) {
        struct field *f = &d->fields[i];
        if (f->kind == F_CHECK) {
            double tw = ceil(ui_text_width(UI_FONT_DIALOG, f->label));
            f->r = (ui_rect){ fx, y + (LINE_H - CHECK) / 2, CHECK, CHECK };
            f->lr = (ui_rect){ fx + CHECK + GAP, y, tw, LINE_H };
            y += LINE_H + GAP;
        } else {
            f->lr = (ui_rect){ M, y, lw, ENTRY_H };
            f->r = (ui_rect){ fx, y, cw - fx - M, ENTRY_H };
            y += ENTRY_H + GAP;
        }
    }
    if (d->nfields) y += M - GAP;
    if (d->details) {
        d->disclose = (ui_rect){ M, y, 14 + ceil(ui_text_width(UI_FONT_DIALOG, "Details")), LINE_H };
        y += LINE_H + GAP;
        if (d->details_open) {
            d->dbox = (ui_rect){ M, y, cw - 2 * M, (double)d->ndlines * mono_line() + 16 };
            y += d->dbox.h + GAP;
        }
        y += M - GAP;
    }
    double bx = (cw - row) / 2;   /* centred, as OS/2's */
    for (size_t i = 0; i < d->nbuttons; i++) d->buttons[i].r = (ui_rect){ floor(bx + (double)i * (bw + GAP)), y, bw, BUTTON_H };
    y += BUTTON_H + M;
    d->ch = ceil(y);
    if (d->win && !d->laying) {
        d->laying = true;
        double w = d->cw + 2 * border(), h = d->ch + 2 * border() + ui_scheme_now.title_h;
        if (fit || h > ui_surface_height(d->win)) ui_window_set_size(d->win, w, fmax(h, fit ? 0 : ui_surface_height(d->win)), false);
        d->laying = false;
        ui_surface_damage_all(d->win);
    }
}

static ui_rect at(ui_dialog *d, ui_rect r)
{
    ui_rect c = ui_frame_client(d->win);
    return (ui_rect){ c.x + r.x, c.y + r.y, r.w, r.h };
}

/* --------------------------------------------------------------- focus */

static void focus_moved(ui_dialog *d)
{
    struct field *f = focused_field(d);
    if (f && f->kind == F_TEXT) ui_text_input_focus(d->win, f->entry, at(d, f->r));
    else ui_text_input_focus(d->win, NULL, (ui_rect){ 0, 0, 0, 0 });
    /* for screen readers */
    ui_a11y_info info = { .role = UI_ROLE_BUTTON, .index = 0, .count = 0 };
    int b = focused_button(d);
    if (b >= 0) {
        info.name = d->buttons[b].label;
        info.index = b;
        info.count = (int)d->nbuttons;
    } else if (f) {
        info.role = f->kind == F_CHECK ? UI_ROLE_CHECK_BOX : UI_ROLE_ENTRY;
        info.name = f->label[0] ? f->label : d->message;
        info.checked = f->on;
        info.text = f->kind == F_TEXT ? ui_entry_text(f->entry) : NULL;
    } else if (d->focus == focus_details(d)) {
        info.name = "Details";
        info.expandable = true;
        info.expanded = d->details_open;
    }
    ui_a11y_focus(d->win, &info);
    ui_surface_damage_all(d->win);
}

/* ---------------------------------------------------------------- draw */

static void focus_box(cairo_t *cr, ui_rect r)
{
    static const double dash[] = { 1, 1 };
    ui_set_color(cr, ui_scheme_now.text);
    cairo_set_line_width(cr, 1);
    cairo_set_dash(cr, dash, 2, 0);
    cairo_rectangle(cr, r.x - 1.5, r.y + 0.5, r.w + 3, r.h - 1);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
}

static void draw_secret(ui_dialog *d, cairo_t *cr, struct field *f, ui_rect r, bool focused)
{
    const ui_scheme *k = &ui_scheme_now;
    (void)d;
    ui_draw_sunken(cr, r);
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *)ui_entry_text(f->entry); *p; p++) n += (*p & 0xc0) != 0x80;
    double x = r.x + 6, y = r.y + r.h / 2;
    ui_set_color(cr, k->text);
    for (size_t i = 0; i < n && x < r.x + r.w - 10; i++, x += 10) {
        cairo_arc(cr, x + 3, y, 3, 0, 2 * M_PI);
        cairo_fill(cr);
    }
    if (focused) ui_fill(cr, (ui_rect){ x + 1, r.y + 5, 1, r.h - 10 }, k->text);   /* the caret, at the end */
}

static void dlg_draw(ui_surface *s, cairo_t *cr, ui_rect clip)
{
    ui_dialog *d = ui_surface_data(s);
    const ui_scheme *k = &ui_scheme_now;
    ui_frame_draw(s, cr, clip, d->title);
    ui_rect c = ui_frame_client(s);
    if (!ui_rect_meets(clip, c)) return;
    ui_fill(cr, c, k->face);
    int kind = kind_of(d);
    if (kind != UI_DIALOG_PLAIN) { ui_rect i = at(d, d->icon); ui_draw_message_icon(cr, i.x, i.y, i.w, kind); }
    ui_set_color(cr, k->text);
    double y = c.y + M;
    for (size_t i = 0; i < d->ngist; i++, y += LINE_H)
        ui_text_draw(cr, UI_FONT_DIALOG_BOLD, c.x + d->tx, y + LINE_H - 4, d->gist[i], d->tw);
    if (d->nlines) y += LINE_H / 2;
    for (size_t i = 0; i < d->nlines; i++, y += LINE_H)
        ui_text_draw(cr, UI_FONT_DIALOG, c.x + d->tx, y + LINE_H - 4, d->lines[i], d->tw);
    double asc = ui_font_ascent(UI_FONT_DIALOG);
    for (size_t i = 0; i < d->nfields; i++) {
        struct field *f = &d->fields[i];
        ui_rect r = at(d, f->r), lr = at(d, f->lr);
        bool focused = d->focus == (int)i;
        if (f->kind == F_CHECK) {
            ui_draw_check(cr, r, f->on);
            ui_set_color(cr, k->text);
            text_mnem(cr, UI_FONT_DIALOG, lr.x, lr.y + (lr.h + asc) / 2 - 1, f->label, f->mnem, 0);
            if (focused) focus_box(cr, lr);
            continue;
        }
        if (f->label[0]) {
            ui_set_color(cr, k->text);
            text_mnem(cr, UI_FONT_DIALOG, lr.x, lr.y + (lr.h + asc) / 2 - 1, f->label, f->mnem, 0);
        }
        if (f->kind == F_SECRET) draw_secret(d, cr, f, r, focused);
        else ui_entry_draw(f->entry, cr, r, focused);
    }
    if (d->details) {
        ui_rect r = at(d, d->disclose);
        ui_set_color(cr, k->text);
        double cy = r.y + r.h / 2;
        if (d->details_open) {
            cairo_move_to(cr, r.x, cy - 3);
            cairo_line_to(cr, r.x + 9, cy - 3);
            cairo_line_to(cr, r.x + 4.5, cy + 4);
        } else {
            cairo_move_to(cr, r.x + 1, cy - 5);
            cairo_line_to(cr, r.x + 8, cy);
            cairo_line_to(cr, r.x + 1, cy + 5);
        }
        cairo_close_path(cr);
        cairo_fill(cr);
        text_mnem(cr, UI_FONT_DIALOG, r.x + 14, r.y + (r.h + asc) / 2 - 1, "Details", d->details_mnem, 0);
        if (d->focus == focus_details(d)) focus_box(cr, (ui_rect){ r.x + 14, r.y, r.w - 14, r.h });
        if (d->details_open) {
            ui_rect b = at(d, d->dbox);
            ui_draw_sunken(cr, b);
            double ly = b.y + 8;
            for (size_t i = 0; i < d->ndlines; i++, ly += mono_line()) {
                if (d->details_sel) {
                    double w = ui_text_width(mono_font(), d->dlines[i]);
                    ui_fill(cr, (ui_rect){ b.x + 8, ly, fmin(w, b.w - 16), mono_line() }, k->selection);
                    ui_set_color(cr, k->selection_text);
                } else {
                    ui_set_color(cr, k->text);
                }
                ui_text_draw(cr, mono_font(), b.x + 8, ly + mono_line() - 4, d->dlines[i], b.w - 16);
            }
        }
    }
    int fb = focused_button(d), marked = fb >= 0 ? fb : d->def;
    for (size_t i = 0; i < d->nbuttons; i++) {
        struct button *bt = &d->buttons[i];
        ui_rect b = at(d, bt->r);
        bool down = d->pressed == (int)i;
        ui_draw_button(cr, b, down, marked == (int)i);
        ui_set_color(cr, k->text);
        double tw = ui_text_width(UI_FONT_DIALOG, bt->label);
        text_mnem(cr, UI_FONT_DIALOG, b.x + (b.w - tw) / 2 + (down ? 1 : 0), b.y + (b.h + asc) / 2 - 1 + (down ? 1 : 0), bt->label,
                  bt->mnem, 0);
        if (fb == (int)i) focus_box(cr, (ui_rect){ b.x + 4, b.y + 3, b.w - 8, b.h - 6 });
    }
}

/* -------------------------------------------------------------- closing */

static void destroy_later(void *arg)
{
    ui_dialog *d = arg;
    free_lines(&d->gist, &d->ngist);
    free_lines(&d->lines, &d->nlines);
    free_lines(&d->dlines, &d->ndlines);
    for (size_t i = 0; i < d->nbuttons; i++) free(d->buttons[i].label);
    for (size_t i = 0; i < d->nfields; i++) {
        struct field *f = &d->fields[i];
        if (f->entry) {
            const char *t = ui_entry_text(f->entry);
            if (t) explicit_bzero((char *)t, strlen(t));   /* (a passphrase) */
            ui_entry_free(f->entry);
        }
        free(f->label);
    }
    free(d->fields);
    free(d->buttons);
    free(d->details);
    free(d->message);
    ui_surface_destroy(d->win);
    free(d);
}

static void finish(ui_dialog *d, int choice)
{
    if (d->done) return;
    if (choice >= 0 && choice < 32 && (d->keep >> choice) & 1u) {   /* (Find next: told, still open) */
        if (d->fn) d->fn(d->ctx, choice);
        return;
    }
    d->done = true;
    if (d->fn) d->fn(d->ctx, choice);
    ui_app_post(ui_surface_app(d->win), destroy_later, d);
}

static void toggle_details(ui_dialog *d)
{
    d->details_open = !d->details_open;
    d->details_sel = false;
    layout(d, false);
    if (!d->details_open) {   /* (shorter again) */
        double h = d->ch + 2 * border() + ui_scheme_now.title_h;
        ui_window_set_size(d->win, ui_surface_width(d->win), h, false);
    }
    focus_moved(d);
}

/* Alt+letter (or the letter where typing does not go to a field). */
static bool mnemonic_key(ui_dialog *d, int c)
{
    c = tolower(c);
    if (!c) return false;
    for (size_t i = 0; i < d->nbuttons; i++)
        if (letter_of(d->buttons[i].label, d->buttons[i].mnem) == c) { finish(d, (int)i); return true; }
    if (d->details && letter_of("Details", d->details_mnem) == c) {
        d->focus = focus_details(d);
        toggle_details(d);
        return true;
    }
    for (size_t i = 0; i < d->nfields; i++)
        if (letter_of(d->fields[i].label, d->fields[i].mnem) == c) {
            d->focus = (int)i;
            if (d->fields[i].kind == F_CHECK) d->fields[i].on = !d->fields[i].on;
            focus_moved(d);
            return true;
        }
    return false;
}

/* ---------------------------------------------------------------- input */

static void dlg_pointer(ui_surface *s, const ui_pointer_event *e)
{
    ui_dialog *d = ui_surface_data(s);
    if (e->kind != UI_PRESS || ui_frame_hit(s, e->x, e->y) != UI_HIT_CLIENT)
        if (ui_frame_pointer(s, e) && e->kind == UI_PRESS) return;
    bool select = e->button == ui_mouse_button(UI_ACT_SELECT);
    /* a field: a click places the cursor, a drag selects; a secret one
     * takes none (no selecting, as no copying) */
    if (d->held >= 0 && (e->kind == UI_MOTION || e->kind == UI_RELEASE)) {
        struct field *f = &d->fields[d->held];
        if (e->kind == UI_RELEASE) d->held = -1;
        if (ui_entry_pointer(f->entry, e, at(d, f->r)) != UI_ENTRY_NONE) ui_surface_damage_all(s);
        return;
    }
    if (e->kind == UI_PRESS && select) {
        for (size_t i = 0; i < d->nfields; i++) {
            struct field *f = &d->fields[i];
            bool in = ui_rect_has(at(d, f->r), e->x, e->y), on_label = ui_rect_has(at(d, f->lr), e->x, e->y);
            if (!in && !on_label) continue;
            d->focus = (int)i;
            if (f->kind == F_CHECK) f->on = !f->on;
            else if (f->kind == F_TEXT && in) { d->held = (int)i; ui_entry_pointer(f->entry, e, at(d, f->r)); }
            focus_moved(d);
            return;
        }
        if (d->details && ui_rect_has(at(d, d->disclose), e->x, e->y)) {
            d->focus = focus_details(d);
            toggle_details(d);
            return;
        }
        if (d->details && d->details_open && ui_rect_has(at(d, d->dbox), e->x, e->y)) {
            d->details_sel = !d->details_sel;   /* all of it, for Ctrl+C */
            d->focus = focus_details(d);
            focus_moved(d);
            return;
        }
        for (size_t i = 0; i < d->nbuttons; i++)
            if (ui_rect_has(at(d, d->buttons[i].r), e->x, e->y)) {
                d->pressed = (int)i;
                d->focus = focus_button0(d) + (int)i;
                focus_moved(d);
            }
    } else if (e->kind == UI_RELEASE && d->pressed >= 0) {
        int p = d->pressed;
        d->pressed = -1;
        ui_surface_damage_all(s);
        if (ui_rect_has(at(d, d->buttons[p].r), e->x, e->y)) finish(d, p);
    }
}

static void dlg_key(ui_surface *s, const ui_key_event *e)
{
    ui_dialog *d = ui_surface_data(s);
    int n = focus_count(d), nb = (int)d->nbuttons;
    struct field *f = focused_field(d);
    char c = e->utf8[0] && !e->utf8[1] ? e->utf8[0] : 0;
    if ((e->mods & UI_MOD_ALT) && !(e->mods & UI_MOD_CTRL) && c) { mnemonic_key(d, c); return; }
    switch (e->sym) {
    case XKB_KEY_Escape: finish(d, nb - 1); return;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: {
        int b = focused_button(d);
        if (d->focus == focus_details(d)) { toggle_details(d); return; }
        finish(d, b >= 0 ? b : d->def);
        return;
    }
    case XKB_KEY_Tab: d->focus = (d->focus + 1) % n; focus_moved(d); return;
    case XKB_KEY_ISO_Left_Tab: d->focus = (d->focus + n - 1) % n; focus_moved(d); return;
    case XKB_KEY_Shift_L: case XKB_KEY_Shift_R: case XKB_KEY_Alt_L: case XKB_KEY_Alt_R: return;
    default: break;
    }
    if (f && f->kind != F_CHECK) {
        /* typing goes to the field (a secret one: no copying, no moving
         * about in it - only typing and erasing) */
        if (f->kind == F_SECRET && (e->mods & UI_MOD_CTRL)) return;
        if (f->kind == F_SECRET && e->sym != XKB_KEY_BackSpace && !(e->utf8[0] && (unsigned char)e->utf8[0] >= 0x20)) return;
        if (ui_entry_key(f->entry, e) != UI_ENTRY_NONE) ui_surface_damage_all(s);
        return;
    }
    if ((e->mods & UI_MOD_CTRL) && (e->sym == XKB_KEY_c || e->sym == XKB_KEY_C || e->sym == XKB_KEY_Insert)) {
        if (d->details && d->details_open) ui_clipboard_set(d->details);   /* the server's words */
        return;
    }
    int b = focused_button(d);
    if (e->sym == XKB_KEY_space) {
        if (f) { f->on = !f->on; focus_moved(d); }
        else if (d->focus == focus_details(d)) toggle_details(d);
        else if (b >= 0) finish(d, b);
        return;
    }
    if (b >= 0 && (e->sym == XKB_KEY_Right || e->sym == XKB_KEY_Left)) {
        b = (b + (e->sym == XKB_KEY_Right ? 1 : nb - 1)) % nb;
        d->focus = focus_button0(d) + b;
        focus_moved(d);
        return;
    }
    /* a letter: its mnemonic; else (as before 0.9) a button's first letter */
    if (c && !(e->mods & UI_MOD_CTRL) && !mnemonic_key(d, c))
        for (int i = 0; i < nb; i++)
            if (tolower((unsigned char)d->buttons[i].label[0]) == tolower((unsigned char)c)) { finish(d, i); return; }
}

static void dlg_close(ui_surface *s) { finish(ui_surface_data(s), (int)((ui_dialog *)ui_surface_data(s))->nbuttons - 1); }

static void dlg_resized(ui_surface *s, double w, double h)
{
    ui_dialog *d = ui_surface_data(s);
    (void)h;
    if (!d->laying) {   /* (the Dialogs font changed, or the frame: laid out again at this width) */
        d->cw = w - 2 * border();
        layout(d, false);
        if (!ui_dialog_fits(d)) layout(d, true);   /* (a bigger font: the width from the content again) */
    }
    ui_surface_damage_all(s);
}

static void dlg_focus(ui_surface *s, bool on) { (void)on; ui_frame_damage(s); }

static const ui_surface_ops dlg_ops = {
    .draw = dlg_draw, .pointer = dlg_pointer, .key = dlg_key, .close = dlg_close, .resized = dlg_resized, .focus = dlg_focus,
    .drag_motion = ui_font_drag_motion, .drop = ui_font_drop,   /* a font: the Dialogs font */
};

/* ------------------------------------------------------------------ API */

static ui_dialog *open_dialog(ui_app *a, const char *title, const char *message, const char *const *buttons, size_t n,
                              int default_button, ui_dialog_fn fn, void *ctx, bool entry, bool secret)
{
    ui_dialog *d = calloc(1, sizeof *d);
    snprintf(d->title, sizeof d->title, "%s", title);
    d->message = strdup(message ? message : "");
    d->kind = UI_DIALOG_AUTO;
    d->fn = fn;
    d->ctx = ctx;
    d->pressed = -1;
    d->held = -1;
    d->details_mnem = -1;
    d->def = default_button >= 0 && (size_t)default_button < n ? default_button : 0;
    d->buttons = calloc(n ? n : 1, sizeof *d->buttons);
    d->nbuttons = n;
    for (size_t i = 0; i < n; i++) d->buttons[i].label = strip_label(buttons[i], &d->buttons[i].mnem);
    if (entry) {
        d->fields = calloc(1, sizeof *d->fields);
        d->fields[0] = (struct field){ .kind = secret ? F_SECRET : F_TEXT, .label = strdup(""), .mnem = -1, .entry = ui_entry_new("") };
        d->nfields = 1;
    }
    mnemonics(d);
    d->focus = d->nfields ? 0 : focus_button0(d) + d->def;
    layout(d, true);
    d->win = ui_window_new(a, &dlg_ops, d, "io.github.sungsookhim.Objectspace.dialog", d->cw + 2 * border(),
                           d->ch + 2 * border() + ui_scheme_now.title_h);
    ui_window_set_title(d->win, title);
    ui_window_set_close_only(d->win, true);   /* (as the mockup: a dialog is not minimized or maximized) */
    ui_a11y_window(d->win, UI_ROLE_DIALOG, d->message);   /* a screen reader reads the message with the title */
    focus_moved(d);
    return d;
}

ui_dialog *ui_dialog_open(ui_app *a, const char *title, const char *message, const char *const *buttons, size_t n,
                          int default_button, ui_dialog_fn fn, void *ctx)
{
    return open_dialog(a, title, message, buttons, n, default_button, fn, ctx, false, false);
}

ui_dialog *ui_dialog_open_entry(ui_app *a, const char *title, const char *message, bool secret, const char *const *buttons,
                                size_t n, int default_button, ui_dialog_fn fn, void *ctx)
{
    return open_dialog(a, title, message, buttons, n, default_button, fn, ctx, true, secret);
}

static struct field *first_text(ui_dialog *d)
{
    for (size_t i = 0; i < d->nfields; i++) if (d->fields[i].kind != F_CHECK) return &d->fields[i];
    return NULL;
}

const char *ui_dialog_text(ui_dialog *d) { struct field *f = first_text(d); return f ? ui_entry_text(f->entry) : ""; }

void ui_dialog_set_text(ui_dialog *d, const char *text)
{
    struct field *f = first_text(d);
    if (!f) return;
    ui_entry_set_text(f->entry, text);
    ui_entry_select_all(f->entry);
    ui_surface_damage_all(d->win);
}

void ui_dialog_set_text_end(ui_dialog *d, const char *text)
{
    struct field *f = first_text(d);
    if (!f) return;
    ui_entry_set_text(f->entry, text);   /* (the cursor after it, nothing selected) */
    ui_surface_damage_all(d->win);
}

ui_surface *ui_dialog_surface(ui_dialog *d) { return d->win; }
void ui_dialog_choose(ui_dialog *d, int choice) { finish(d, choice); }

void ui_dialog_keep_open(ui_dialog *d, unsigned buttons) { if (d) d->keep = buttons; }

void ui_dialog_close(ui_dialog *d) { if (d) finish(d, -1); }

void ui_dialog_set_message(ui_dialog *d, const char *message)
{
    if (d->done) return;
    free(d->message);
    d->message = strdup(message ? message : "");
    layout(d, false);   /* (the width kept; taller only if it must be) */
    ui_a11y_window(d->win, UI_ROLE_DIALOG, d->message);
    ui_surface_damage_all(d->win);
}

void ui_dialog_key(ui_dialog *d, const ui_key_event *e) { dlg_key(d->win, e); }

void ui_dialog_set_kind(ui_dialog *d, int kind)
{
    d->kind = kind;
    layout(d, true);
}

int ui_dialog_kind(ui_dialog *d) { return kind_of(d); }
const char *ui_dialog_message(ui_dialog *d) { return d->message; }

void ui_dialog_set_details(ui_dialog *d, const char *text)
{
    int was_button = focused_button(d);
    free(d->details);
    d->details = text && *text ? strdup(text) : NULL;
    mnemonics(d);
    if (was_button >= 0) d->focus = focus_button0(d) + was_button;
    layout(d, true);
}

static int add_field(ui_dialog *d, int kind, const char *label, const char *text, bool on)
{
    int was_button = focused_button(d);
    d->fields = realloc(d->fields, (d->nfields + 1) * sizeof *d->fields);
    struct field *f = &d->fields[d->nfields];
    *f = (struct field){ .kind = kind, .on = on };
    f->label = strip_label(label ? label : "", &f->mnem);
    if (kind != F_CHECK) {
        f->entry = ui_entry_new(text ? text : "");
        if (kind == F_TEXT && text && *text) ui_entry_select_all(f->entry);
    }
    int i = (int)d->nfields++;
    mnemonics(d);
    if (was_button >= 0 && d->nfields == 1 && kind != F_CHECK) d->focus = 0;   /* (the first field gets the keyboard) */
    else if (was_button >= 0) d->focus = focus_button0(d) + was_button;
    layout(d, true);
    focus_moved(d);
    return i;
}

int ui_dialog_add_field(ui_dialog *d, const char *label, const char *text, bool secret)
{
    return add_field(d, secret ? F_SECRET : F_TEXT, label, text, false);
}

int ui_dialog_add_check(ui_dialog *d, const char *label, bool on) { return add_field(d, F_CHECK, label, NULL, on); }

const char *ui_dialog_field(ui_dialog *d, int i)
{
    if (i < 0 || (size_t)i >= d->nfields || !d->fields[i].entry) return "";
    return ui_entry_text(d->fields[i].entry);
}

bool ui_dialog_checked(ui_dialog *d, int i) { return i >= 0 && (size_t)i < d->nfields && d->fields[i].on; }

void ui_dialog_focus_field(ui_dialog *d, int i)
{
    if (i < 0 || (size_t)i >= d->nfields) return;
    d->focus = i;
    focus_moved(d);
}

char ui_dialog_mnemonic(ui_dialog *d, int b)
{
    if (b < 0 || (size_t)b >= d->nbuttons) return 0;
    return (char)letter_of(d->buttons[b].label, d->buttons[b].mnem);
}

/* Self-tests: every line, label and button's text inside its place, and
 * every place inside the client (the Dialogs font made larger). */
bool ui_dialog_fits(ui_dialog *d)
{
    ui_rect c = ui_frame_client(d->win);
    bool ok = c.w + 0.5 >= d->cw && c.h + 0.5 >= d->ch;
    for (size_t i = 0; i < d->ngist; i++) ok &= ui_text_width(UI_FONT_DIALOG_BOLD, d->gist[i]) <= d->tw + 0.5;
    for (size_t i = 0; i < d->nlines; i++) ok &= ui_text_width(UI_FONT_DIALOG, d->lines[i]) <= d->tw + 0.5;
    for (size_t i = 0; i < d->nbuttons; i++) {
        ui_rect r = d->buttons[i].r;
        ok &= ui_text_width(UI_FONT_DIALOG, d->buttons[i].label) <= r.w - 8 && r.x >= 0 && r.x + r.w <= d->cw && r.y + r.h <= d->ch;
        ok &= r.h >= ui_font_px(UI_FONT_DIALOG);
    }
    for (size_t i = 0; i < d->nfields; i++) {
        struct field *f = &d->fields[i];
        ok &= f->r.x + f->r.w <= d->cw + 0.5 && f->lr.x + f->lr.w <= d->cw && f->r.y + f->r.h <= d->ch;
        if (f->label[0]) ok &= ui_text_width(UI_FONT_DIALOG, f->label) <= f->lr.w + 0.5;
        if (f->kind != F_CHECK) ok &= f->r.h >= ui_font_px(UI_FONT_DIALOG) + 4 && f->lr.x + f->lr.w <= f->r.x;
    }
    return ok;
}
