/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * The jobs' progress windows (0.9 step 6; the owner's, after the mockup of
 * 2026-12-02): a copy, move, trash or delete that takes more than 2
 * seconds gets a window of its own: what it does ("Copying 12 of 40
 * objects to Reports"), the object it is on, a bar (by bytes when the size
 * was measured before it started, else by objects), how much and how long
 * is left, and Pause (Resume) and Cancel, centred as the dialogs'. The
 * folder's status line still counts; questions (a name clash, no room)
 * come as dialogs, as before. Closing the window only hides it: the job
 * goes on.
 */
#define _GNU_SOURCE
#include "shell.h"

#include <math.h>
#include <poll.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#define AFTER_MS 2000      /* a job this old (and not done) gets its window */
#define W 440
#define M 16

struct prog {
    struct prog *next;
    int64_t job;
    char kind[8], dest[PATH_MAX], cur[NAME_MAX + 1];
    int64_t done, total, bytes, bytes_total;
    double t0, paused_at, paused_ms;
    bool paused, asking, hidden;
    ui_surface *win;
    int focus, pressed;    /* 0 Pause/Resume, 1 Cancel */
};

static struct prog *progs;
static int timer = -1;

static struct prog *find(int64_t job)
{
    for (struct prog *p = progs; p; p = p->next) if (p->job == job) return p;
    return NULL;
}

static bool is_move(const struct prog *p) { return !strcmp(p->kind, "move"); }
static bool is_deletion(const struct prog *p) { return !strcmp(p->kind, "trash") || !strcmp(p->kind, "delete"); }

/* ------------------------------------------------------------- words */

static void title_of(const struct prog *p, char *out, size_t n)
{
    const char *base = strrchr(p->dest, '/');
    base = base && base[1] ? base + 1 : p->dest[0] ? p->dest : "";
    const char *verb = !strcmp(p->kind, "trash") ? "Moving to the trash" : !strcmp(p->kind, "delete") ? "Deleting"
                     : is_move(p) ? "Moving" : "Copying";
    if (is_deletion(p) || !*base) snprintf(out, n, "%s", verb);
    else snprintf(out, n, "%s - %s", verb, base);
}

static void gist_of(const struct prog *p, char *out, size_t n)
{
    const char *base = strrchr(p->dest, '/');
    base = base && base[1] ? base + 1 : p->dest;
    long long d = (long long)p->done, t = (long long)p->total;
    const char *obj = t == 1 ? "object" : "objects";
    if (!strcmp(p->kind, "trash")) snprintf(out, n, "Moving %lld of %lld %s to the trash", d, t, obj);
    else if (!strcmp(p->kind, "delete")) snprintf(out, n, "Deleting %lld of %lld %s", d, t, obj);
    else snprintf(out, n, "%s %lld of %lld %s%s%s", is_move(p) ? "Moving" : "Copying", d, t, obj, *base ? " to " : "", base);
}

static void size_words(double v, char *out, size_t n)
{
    const char *u[] = { "bytes", "KB", "MB", "GB", "TB" };
    int i = 0;
    while (v >= 1024 && i < 4) { v /= 1024; i++; }
    snprintf(out, n, i ? "%.1f %s" : "%.0f %s", v, u[i]);
}

static double fraction(const struct prog *p)
{
    if (p->bytes_total > 0) return fmin(1, (double)p->bytes / (double)p->bytes_total);
    return p->total > 0 ? fmin(1, (double)p->done / (double)p->total) : 0;
}

static void left_words(const struct prog *p, char *out, size_t n)
{
    out[0] = 0;
    if (p->paused) { snprintf(out, n, "Paused"); return; }
    if (p->asking) { snprintf(out, n, "Waiting for your answer"); return; }
    double f = fraction(p), ran = ui_now_ms() - p->t0 - p->paused_ms;
    if (f < 0.02 || ran < 3000) return;
    double s = ran * (1 - f) / f / 1000;
    if (s < 5) snprintf(out, n, "Almost done");
    else if (s < 60) snprintf(out, n, "About %.0f seconds left", ceil(s / 5) * 5);
    else if (s < 90) snprintf(out, n, "About 1 minute left");
    else if (s < 3600) snprintf(out, n, "About %.0f minutes left", round(s / 60));
    else snprintf(out, n, "About %.1f hours left", s / 3600);
}

/* ------------------------------------------------------------- the window */

static double win_h(void) { return ui_scheme_now.title_h + 2 * ui_scheme_now.border + M + 18 + 22 + 8 + 18 + 26 + M + 26 + M; }

static ui_rect button_rect(struct prog *p, int i)
{
    ui_rect c = ui_frame_client(p->win);
    double bw = 80, row = 2 * bw + 8;
    return (ui_rect){ floor(c.x + (c.w - row) / 2 + i * (bw + 8)), c.y + c.h - M - 26, bw, 26 };
}

static void underline(cairo_t *cr, double x, double base, const char *s, size_t at)
{
    double x0 = ui_text_caret_x(UI_FONT_DIALOG, s, at), x1 = ui_text_caret_x(UI_FONT_DIALOG, s, at + 1);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, x + x0, floor(base + 2) + 0.5);
    cairo_line_to(cr, x + x1, floor(base + 2) + 0.5);
    cairo_stroke(cr);
}

static void pw_draw(ui_surface *s, cairo_t *cr, ui_rect clip)
{
    struct prog *p = ui_surface_data(s);
    const ui_scheme *k = &ui_scheme_now;
    char t[PATH_MAX + 64];
    title_of(p, t, sizeof t);
    ui_frame_draw(s, cr, clip, t);
    ui_rect c = ui_frame_client(s);
    ui_fill(cr, c, k->face);
    double y = c.y + M, tw = c.w - 2 * M;
    ui_set_color(cr, k->text);
    gist_of(p, t, sizeof t);
    ui_text_draw(cr, UI_FONT_DIALOG_BOLD, c.x + M, y + 14, t, tw);
    y += 22;
    ui_text_draw(cr, UI_FONT_DIALOG, c.x + M, y + 14, p->cur, tw);
    y += 18 + 8;
    /* the bar: sunk, filled in the selection colour (the Pipes: rounded, the title bar's) */
    ui_rect b = { c.x + M, y, tw, 18 };
    ui_draw_sunken(cr, b);
    double f = fraction(p), fw = floor((b.w - 4) * f);
    if (fw >= 1) {
        bool round = k->frame_style == UI_STYLE_PIPE || k->frame_style == UI_STYLE_SLIM_PIPE;
        ui_set_color(cr, round ? k->title_active : k->selection);
        if (round && fw > 8) {
            double x = b.x + 2, yy = b.y + 2, h = b.h - 4, r = h / 2;
            cairo_new_sub_path(cr);
            cairo_arc(cr, x + fw - r, yy + r, r, -M_PI / 2, M_PI / 2);
            cairo_arc(cr, x + r, yy + r, r, M_PI / 2, 3 * M_PI / 2);
            cairo_close_path(cr);
            cairo_fill(cr);
        } else {
            cairo_rectangle(cr, b.x + 2, b.y + 2, fw, b.h - 4);
            cairo_fill(cr);
        }
    }
    y += 18 + 6;
    ui_set_color(cr, k->text);
    if (p->bytes_total > 0) {
        char a[32], z[32];
        size_words((double)p->bytes, a, sizeof a);
        size_words((double)p->bytes_total, z, sizeof z);
        snprintf(t, sizeof t, "%s of %s", a, z);
        ui_text_draw(cr, UI_FONT_DIALOG, c.x + M, y + 14, t, tw / 2);
    }
    left_words(p, t, sizeof t);
    if (t[0]) ui_text_draw(cr, UI_FONT_DIALOG, c.x + c.w - M - ui_text_width(UI_FONT_DIALOG, t), y + 14, t, 0);
    static const char *const labels[2] = { "Pause", "Cancel" };
    for (int i = 0; i < 2; i++) {
        const char *l = i == 0 && p->paused ? "Resume" : labels[i];
        ui_rect r = button_rect(p, i);
        bool down = p->pressed == i;
        ui_draw_button(cr, r, down, p->focus == i);
        ui_set_color(cr, k->text);
        double lx = r.x + (r.w - ui_text_width(UI_FONT_DIALOG, l)) / 2 + (down ? 1 : 0);
        double base = r.y + (r.h + ui_font_ascent(UI_FONT_DIALOG)) / 2 - 1 + (down ? 1 : 0);
        ui_text_draw(cr, UI_FONT_DIALOG, lx, base, l, 0);
        if (i == 0) underline(cr, lx, base, l, 0);   /* Alt+P, Alt+R (Cancel: Escape) */
    }
}

static void act(struct prog *p, int i)
{
    if (i == 1) { svc_job_cancel(p->job); return; }
    svc_job_pause(p->job, !p->paused);
}

static void pw_pointer(ui_surface *s, const ui_pointer_event *e)
{
    struct prog *p = ui_surface_data(s);
    if (e->kind != UI_PRESS || ui_frame_hit(s, e->x, e->y) != UI_HIT_CLIENT)
        if (ui_frame_pointer(s, e) && e->kind == UI_PRESS) return;
    if (e->kind == UI_PRESS && e->button == ui_mouse_button(UI_ACT_SELECT)) {
        for (int i = 0; i < 2; i++)
            if (ui_rect_has(button_rect(p, i), e->x, e->y)) { p->pressed = p->focus = i; ui_surface_damage_all(s); }
    } else if (e->kind == UI_RELEASE && p->pressed >= 0) {
        int i = p->pressed;
        p->pressed = -1;
        ui_surface_damage_all(s);
        if (ui_rect_has(button_rect(p, i), e->x, e->y)) act(p, i);
    }
}

static void pw_key(ui_surface *s, const ui_key_event *e)
{
    struct prog *p = ui_surface_data(s);
    char c = e->utf8[0] && !e->utf8[1] ? (char)(e->utf8[0] | 0x20) : 0;
    switch (e->sym) {
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: case XKB_KEY_space: act(p, p->focus); return;
    case XKB_KEY_Escape: act(p, 1); return;
    case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: case XKB_KEY_Left: case XKB_KEY_Right: p->focus = !p->focus; break;
    default:
        if (c == 'p' || c == 'r') act(p, 0);   /* Pause, Resume (with Alt or without) */
        return;
    }
    ui_surface_damage_all(s);
}

static void destroy_win(void *arg) { ui_surface_destroy(arg); }

static void pw_close(ui_surface *s)
{
    struct prog *p = ui_surface_data(s);   /* hidden: the job goes on, the status line counts */
    p->hidden = true;
    p->win = NULL;
    ui_app_post(app, destroy_win, s);
}

static void pw_focus(ui_surface *s, bool on) { (void)on; ui_frame_damage(s); }

static const ui_surface_ops pw_ops = { .draw = pw_draw, .pointer = pw_pointer, .key = pw_key, .close = pw_close, .focus = pw_focus };

static void open_win(struct prog *p)
{
    char t[PATH_MAX + 64];
    title_of(p, t, sizeof t);
    p->pressed = -1;
    p->win = ui_window_new(app, &pw_ops, p, "io.github.sungsookhim.Objectspace.progress", W, win_h());
    ui_window_set_title(p->win, t);
    ui_window_set_close_only(p->win, true);
    gist_of(p, t, sizeof t);
    ui_a11y_window(p->win, UI_ROLE_DIALOG, t);
}

/* ------------------------------------------------------------- the clock */

static void stop_timer(void)
{
    if (timer < 0) return;
    ui_app_unwatch_fd(app, timer);
    close(timer);
    timer = -1;
}

static void tick(void *arg, int fd, short rev)
{
    (void)arg; (void)rev;
    uint64_t n;
    if (read(fd, &n, sizeof n) < 0) {}
    double now = ui_now_ms();
    for (struct prog *p = progs; p; p = p->next) {
        if (!p->win && !p->hidden && now - p->t0 >= AFTER_MS) open_win(p);
        else if (p->win) ui_surface_damage_all(p->win);   /* (the time left) */
    }
}

static void start_timer(void)
{
    if (timer >= 0) return;
    timer = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC | TFD_NONBLOCK);
    if (timer < 0) return;
    struct itimerspec it = { { 0, 500 * 1000000L }, { 0, 500 * 1000000L } };
    timerfd_settime(timer, 0, &it, NULL);
    ui_app_watch_fd(app, timer, POLLIN, tick, NULL);
}

/* ------------------------------------------------------------- the jobs */

void progress_update(int64_t job, const char *kind, const char *dest, int64_t bytes_total, const char *state, int64_t done,
                     int64_t total, int64_t bytes, const char *current)
{
    struct prog *p = find(job);
    if (!p) {
        p = calloc(1, sizeof *p);
        p->job = job;
        p->t0 = ui_now_ms();
        p->pressed = -1;
        snprintf(p->kind, sizeof p->kind, "%s", kind ? kind : "");
        snprintf(p->dest, sizeof p->dest, "%s", dest ? dest : "");
        p->next = progs;
        progs = p;
        start_timer();
    }
    p->bytes_total = bytes_total;
    p->done = done;
    p->total = total;
    p->bytes = bytes;
    if (current && *current) snprintf(p->cur, sizeof p->cur, "%s", current);
    bool paused = state && !strcmp(state, "paused");
    if (paused && !p->paused) p->paused_at = ui_now_ms();
    if (!paused && p->paused) p->paused_ms += ui_now_ms() - p->paused_at;
    p->paused = paused;
    p->asking = state && !strcmp(state, "needs-decision");
    if (p->win) ui_surface_damage_all(p->win);
}

void progress_end(int64_t job)
{
    for (struct prog **pp = &progs; *pp; pp = &(*pp)->next) {
        struct prog *p = *pp;
        if (p->job != job) continue;
        *pp = p->next;
        if (p->win) ui_surface_destroy(p->win);   /* (from a reply, not the window's own callback) */
        free(p);
        break;
    }
    if (!progs) stop_timer();
}

bool progress_window_shown(int64_t job) { struct prog *p = find(job); return p && p->win; }
ui_surface *progress_window(int64_t job) { struct prog *p = find(job); return p ? p->win : NULL; }
