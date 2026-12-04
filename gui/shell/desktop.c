/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* osd-shell: The desktop: the user's folders, the Trash corner, the first start, windows restored at login, opening windows. */
#define _GNU_SOURCE
#include "shell.h"

/* An XDG user folder (XDG_<key>_DIR in user-dirs.dirs), else ~/<fallback>. */
void user_dir(const char *key, const char *fallback, char *out, size_t n)
{
    const char *home = getenv("HOME"), *xdg = getenv("XDG_CONFIG_HOME");
    char cfg[PATH_MAX], line[PATH_MAX + 64], want[64];
    if (xdg && *xdg) snprintf(cfg, sizeof cfg, "%s/user-dirs.dirs", xdg);
    else snprintf(cfg, sizeof cfg, "%s/.config/user-dirs.dirs", home ? home : "");
    snprintf(out, n, "%s/%s", home ? home : "", fallback);
    snprintf(want, sizeof want, "XDG_%s_DIR=\"", key);
    size_t wl = strlen(want);
    FILE *fp = fopen(cfg, "r");
    while (fp && fgets(line, sizeof line, fp)) {
        if (strncmp(line, want, wl)) continue;
        char *v = line + wl, *e = strrchr(v, '"');
        if (!e) break;
        *e = 0;
        if (!strncmp(v, "$HOME", 5)) snprintf(out, n, "%s%s", home ? home : "", v + 5);
        else if (v[0] == '/') snprintf(out, n, "%s", v);
        break;
    }
    if (fp) fclose(fp);
    mkdir(out, 0755);   /* a fresh account may not have one yet */
}

/* ---- the screens (0.7: one desktop across all of them)
 *
 * In the Objectspace session the desktop's window spans every screen; the
 * compositor says where each screen's usable area is in it (an S line,
 * the primary first). Icons stay on screens (one in a gap, or on a screen
 * gone, is shown on the nearest, its stored place kept for when that
 * screen comes back); Arrange and new icons fill the primary; the Trash
 * Can in the primary's corner; the wallpaper fitted to each. None told
 * (inside GNOME): the window is the one screen. */
static ui_rect scr[8];
static int nscr;

int desktop_screens(ui_rect *out, int max)
{
    int n = nscr < max ? nscr : max;
    for (int i = 0; i < n; i++) out[i] = scr[i];
    return n;
}

void desktop_screens_line(char **f, int k)
{
    ui_rect now[8];
    int n = 0;
    for (int i = 1; i < k && n < 8; i++) {
        double x, y, w, h;
        if (sscanf(f[i], "%lf,%lf,%lf,%lf", &x, &y, &w, &h) == 4 && w > 0 && h > 0) now[n++] = (ui_rect){ x, y, w, h };
    }
    if (n == nscr && !memcmp(now, scr, (size_t)n * sizeof *now)) return;
    memcpy(scr, now, (size_t)n * sizeof *now);
    nscr = n;
    wallpaper_set_screens(scr, nscr);
    for (struct folder *d = folders; d; d = d->next)
        if (d->desktop && !d->closing) {
            folder_icons_changed(d);   /* (the primary's columns; stored places shown again, fitted) */
            ui_surface_damage_all(d->win);
        }
}

/* A place on the desktop (an icon's corner) kept on a screen: the one
 * its cell's middle is on, else the nearest; inside it, clear of its
 * right and bottom edges. */
void desktop_fit(struct folder *f, int64_t *x, int64_t *y)
{
    const ui_icon_set *set = folder_icons(f);
    ui_rect c = ui_frame_client(f->win), r = { 0, 0, c.w, c.h };
    if (nscr) {
        double mx = (double)*x + set->cell_w / 2, my = (double)*y + set->cell_h / 2, best = -1;
        for (int i = 0; i < nscr; i++) {
            double dx = mx < scr[i].x ? scr[i].x - mx : mx > scr[i].x + scr[i].w ? mx - scr[i].x - scr[i].w : 0;
            double dy = my < scr[i].y ? scr[i].y - my : my > scr[i].y + scr[i].h ? my - scr[i].y - scr[i].h : 0;
            double d = dx * dx + dy * dy;
            if (best < 0 || d < best) { best = d; r = scr[i]; }
        }
    }
    if (r.w > set->cell_w && *x > r.x + r.w - set->cell_w - 8) *x = (int64_t)(r.x + r.w - set->cell_w - 8);
    if (r.h > set->cell_h && *y > r.y + r.h - set->cell_h - 8) *y = (int64_t)(r.y + r.h - set->cell_h - 8);
    if (*x < r.x) *x = (int64_t)r.x;
    if (*y < r.y) *y = (int64_t)r.y;
}

/* The primary screen's usable area in the desktop's window. */
ui_rect desktop_primary(struct folder *f)
{
    ui_rect c = ui_frame_client(f->win);
    return nscr ? scr[0] : (ui_rect){ 0, 0, c.w, c.h };
}

/* The desktop folder: XDG_DESKTOP_DIR, else ~/Desktop. */
static void desktop_dir(char *out, size_t n) { user_dir("DESKTOP", "Desktop", out, n); }

/* The desktop's first start (the Templates and System folders' shadows,
 * and 0.2's objects): osdd does it, once each step, versioned. */
/* First-start step 7 (0.2): the Trash Can in the desktop's lower right
 * corner, as on OS/2; step 16 (0.10): the Shredder left of it. Done by the desktop, which knows its size: a moment
 * after the first start (TheBar has taken its edge by then, and
 * the shadow is made), tried again a few times while it is not there. */
static int corner_timer = -1, corner_tries;
/* The desktop's first arrangement (by name, then stored positions) and the
 * first start: not arranged until its reply; on a new desktop, arranged
 * again as each of the shadows it makes comes (in no fixed order: each took
 * the next spot, and the Trash Can's was left empty when it moved), until
 * the Trash Can is in its corner, and once more then, without it. */
static int arrange_hold = 0;   /* 1: until the reply; 2: until the corner */
/* the Trash Can's shadow in its corner; (0.10, step 16) the Shredder left of it */
static char corner_name[2][NAME_MAX + 1];
static int corner_x[2], corner_y[2];
static bool corner_trash, corner_shred;   /* still to place */
int desktop_arrange_hold(void) { return arrange_hold; }

void desktop_keep_corner(struct folder *f)
{
    for (int k = 0; k < 2; k++)
        if (f->desktop && corner_name[k][0]) layout_place(f->lay, corner_name[k], corner_x[k], corner_y[k]);
}

static void arrange_release(int hold)
{
    arrange_hold = hold;
    for (struct folder *f = folders; f; f = f->next)
        if (f->desktop && !f->closing) {
            f->arranged_by_name = false;
            layout_follow(f, true);
            ui_surface_damage_all(f->win);
        }
}

/* An icon put at x, y for good (k: its corner slot). */
static void corner_put(struct folder *f, int k, const char *nm, int64_t x, int64_t y)
{
    char addr[PATH_MAX];
    if (nm[0] == '\x01') snprintf(addr, sizeof addr, "%s", nm + 1);
    else snprintf(addr, sizeof addr, "%s/%s", f->path, nm);
    const char *t[1] = { addr };
    layout_place(f->lay, nm, (int)x, (int)y);
    snprintf(corner_name[k], sizeof corner_name[k], "%s", nm);
    corner_x[k] = (int)x;
    corner_y[k] = (int)y;
    folder_place(f, f->path, t, &x, &y, 1, placed_reply, as_arg(f));
}

/* Whether another icon than item `self` has its place over (x, y)'s cell. */
static bool cell_taken(struct folder *f, size_t self, double x, double y, double w, double h)
{
    for (size_t i = 0; i < f->m.total; i++) {
        double ix, iy;
        if (i == self) continue;
        layout_pos(f->lay, i, &ix, &iy);
        if (ix < x + w && ix + w > x && iy < y + h && iy + h > y) return true;
    }
    return false;
}

static bool trash_to_corner(void)
{
    struct folder *f = NULL;
    for (struct folder *o = folders; o && !f; o = o->next) if (o->desktop && !o->closing) f = o;
    if (!f || !f->m.complete) return false;
    ui_rect c = desktop_primary(f);   /* (the primary's corner) */
    const ui_icon_set *set = folder_icons(f);
    int64_t x = (int64_t)(c.x + c.w - set->cell_w - 8), y = (int64_t)(c.y + c.h - set->cell_h - 8);
    if (x < 0 || y < 0) return false;
    size_t trash = SIZE_MAX, shred = SIZE_MAX;
    for (size_t i = 0; i < f->m.total; i++) {
        struct row *rw = row_at(f, i);
        const char *nm = model_name(&f->m, i);
        if (!rw || !nm) continue;
        if (rw->shadow && rw->target && is_trash_dir(rw->target) && trash == SIZE_MAX) trash = i;
        if (rw->shredder && !rw->shadow && shred == SIZE_MAX) shred = i;
    }
    if (corner_trash && trash != SIZE_MAX) {
        corner_put(f, 0, model_name(&f->m, trash), x, y);
        corner_trash = false;
    }
    if (corner_shred && shred != SIZE_MAX && !corner_trash) {
        /* left of the Trash Can (where it is now), when nothing is there */
        double tx = (double)x, ty = (double)y;
        if (corner_name[0][0]) { tx = corner_x[0]; ty = corner_y[0]; }   /* (just put there: not laid out yet) */
        else if (trash != SIZE_MAX) layout_pos(f->lay, trash, &tx, &ty);
        double sx = tx - set->cell_w - 8;
        if (sx >= c.x && !cell_taken(f, shred, sx, ty, set->cell_w, set->cell_h))
            corner_put(f, 1, model_name(&f->m, shred), (int64_t)sx, (int64_t)ty);
        corner_shred = false;   /* (else: where the desktop put it) */
    }
    return !corner_trash && !corner_shred;
}

static void on_corner_timer(void *arg, int fd, short rev)
{
    (void)arg; (void)rev;
    uint64_t x;
    if (read(fd, &x, sizeof x) < 0) {}
    if (trash_to_corner() || ++corner_tries >= 8) {
        arrange_release(0);   /* (arranged once more: the Trash Can's spot not left empty) */
        ui_app_unwatch_fd(app, fd);
        close(fd);
        corner_timer = -1;
    }
}

static void first_started(void *arg, const cv *reply)
{
    (void)arg;
    for (struct folder *f = folders; f; f = f->next)
        if (f->desktop && !f->closing) bg_follow(f);   /* its Background (its own, or GNOME's) */
    if (!getenv("OSD_NO_STARTUP")) startup_at_login();
    int64_t from = -1;
    if (!reply || !cv_int(reply, "result", &from) || from >= 16 || corner_timer >= 0) {
        if (corner_timer < 0) arrange_release(0);
        return;
    }
    corner_trash = from < 7;
    corner_shred = true;   /* (step 16, 0.10: the Shredder beside it) */
    corner_timer = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (corner_timer < 0) { arrange_release(0); return; }
    arrange_release(2);
    struct itimerspec its = { { 1, 500000000 }, { 2, 0 } };
    timerfd_settime(corner_timer, 0, &its, NULL);
    ui_app_watch_fd(app, corner_timer, POLLIN, on_corner_timer, NULL);
}

static void desktop_first_start(const char *desk) { arrange_hold = 1; svc_first_start(desk, first_started, NULL); }

/* ---- open windows restored at login (v0.2-design 7.2)
 *
 * The desktop's own windows - folder windows (folder, view, size, place),
 * Find windows (folder, name), notebooks (object, page) - are written to
 * <state>/open-windows when they change (looked at every 2 s, so a crash
 * loses little; the end of a session closes none of them, so the list
 * stands as it was). At the next login (once a session) they open again;
 * in the Objectspace session the compositor puts each where it was ("place"),
 * inside GNOME GNOME places them. Lines: F path view w h x y maximized,
 * S folder name x y, N target page x y (x -1: not known). */
static int rec_timer = -1;

static char *rec_last;

static void open_windows_file(char *out, size_t n)
{
    const char *sd = getenv("OSD_STATE_DIR"), *xs = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
    char dir[PATH_MAX];
    if (sd && *sd) snprintf(dir, sizeof dir, "%s", sd);
    else if (xs && *xs) snprintf(dir, sizeof dir, "%s/objectspace", xs);
    else snprintf(dir, sizeof dir, "%s/.local/state/objectspace", home ? home : "");
    char *q = dir;
    while ((q = strchr(q + 1, '/'))) { *q = 0; mkdir(dir, 0700); *q = '/'; }
    mkdir(dir, 0700);
    snprintf(out, n, "%s/open-windows", dir);
}

static bool plain(const char *s) { return s && !strpbrk(s, "\t\n"); }

static void rec_add(struct rec *r, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char line[PATH_MAX * 2 + 128];
    int n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n <= 0 || (size_t)n >= sizeof line) return;
    if (r->len + (size_t)n + 1 > r->cap) {
        r->cap = (r->len + (size_t)n + 1) * 2;
        r->buf = realloc(r->buf, r->cap);
    }
    memcpy(r->buf + r->len, line, (size_t)n + 1);
    r->len += (size_t)n;
}

static void where_is(ui_surface *s, const char *app_id, int *x, int *y, bool *max)
{
    *x = *y = -1;
    *max = false;
    if (!winlist_where(app_id, ui_window_title(s), x, y, max)) *x = *y = -1;
}

static void rec_find(void *ctx, const char *folder, const char *name, ui_surface *s)
{
    int x, y;
    bool mx;
    where_is(s, "io.github.sungsookhim.Objectspace.Find", &x, &y, &mx);
    if (plain(folder) && plain(name)) rec_add(ctx, "S\t%s\t%s\t%d\t%d\n", folder, name, x, y);
}

static char *describe_windows(void)
{
    struct rec r = { 0 };
    rec_add(&r, "# Objectspace's open windows (the desktop writes this; they reopen at login)\n");
    /* oldest first: they reopen in the same order (the list is newest first) */
    size_t n = 0;
    for (struct folder *f = folders; f; f = f->next) n++;
    struct folder **all = calloc(n ? n : 1, sizeof *all);
    n = 0;
    for (struct folder *f = folders; f; f = f->next) all[n++] = f;
    for (size_t i = n; i-- > 0;) {
        struct folder *f = all[i];
        if (f->desktop || f->closing || f->col_owner || !plain(f->path)) continue;   /* (a pane: its window's) */
        int x, y;
        bool mx;
        where_is(f->win, "io.github.sungsookhim.Objectspace.shell", &x, &y, &mx);
        /* (then whether it is a work area, and the one it was opened from: 0.4 step 10) */
        rec_add(&r, "F\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n", f->path, (int)ui_container_view(f->cont), (int)ui_surface_width(f->win),
                (int)ui_surface_height(f->win), x, y, mx || ui_window_maximized(f->win), f->work_area, f->wa_group);
    }
    free(all);
    findwin_each(rec_find, &r);
    for (struct props *p = props_open; p; p = p->next) {
        if (!p->nb || !plain(p->target)) continue;
        int x, y;
        bool mx;
        where_is(ui_notebook_surface(p->nb), "io.github.sungsookhim.Objectspace.notebook", &x, &y, &mx);
        rec_add(&r, "N\t%s\t%zu\t%d\t%d\n", p->target, ui_notebook_page(p->nb), x, y);
    }
    return r.buf;
}

static void on_rec_timer(void *arg, int fd, short rev)
{
    (void)arg; (void)rev;
    uint64_t x;
    if (read(fd, &x, sizeof x) < 0) {}
    char *now = describe_windows();
    if (!now || (rec_last && !strcmp(now, rec_last))) { free(now); return; }
    char path[PATH_MAX], tmp[PATH_MAX + 8];
    open_windows_file(path, sizeof path);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "w");
    if (f && fputs(now, f) >= 0 && fclose(f) == 0 && rename(tmp, path) == 0) { free(rec_last); rec_last = now; return; }
    if (f) unlink(tmp);
    free(now);
}

static void start_recording(void)
{
    if (rec_timer >= 0) return;
    rec_timer = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (rec_timer < 0) return;
    struct itimerspec its = { { 2, 0 }, { 2, 0 } };
    timerfd_settime(rec_timer, 0, &its, NULL);
    ui_app_watch_fd(app, rec_timer, POLLIN, on_rec_timer, NULL);
}

static void place_next(const char *app_id, const char *title, int x, int y)
{
    if (x < 0 && y < 0) return;
    char arg[600];
    snprintf(arg, sizeof arg, "%s\t%s\t%d\t%d", app_id, plain(title) ? title : "", x, y);
    winlist_ext("place", arg);   /* (the Objectspace session's compositor; GNOME's extension ignores it) */
}

/* At login: what was open opens again (once a session), then the
 * recording goes on. */
void windows_at_login(void)
{
    const char *rt = getenv("OSD_RUNTIME_DIR");
    if (!rt || !*rt) rt = getenv("XDG_RUNTIME_DIR");
    const char *sid = getenv("XDG_SESSION_ID");
    char marker[PATH_MAX], was[64] = "";
    snprintf(marker, sizeof marker, "%s/osd-windows-restored", rt && *rt ? rt : "/tmp");
    FILE *m = fopen(marker, "r");
    if (m) { if (!fgets(was, sizeof was, m)) was[0] = 0; fclose(m); }
    was[strcspn(was, "\n")] = 0;
    bool again = m && !strcmp(was, sid ? sid : "");   /* (the desktop started again in this session) */
    if ((m = fopen(marker, "w"))) { fprintf(m, "%s\n", sid ? sid : ""); fclose(m); }
    char path[PATH_MAX];
    open_windows_file(path, sizeof path);
    /* (work areas, and the folders opened from them, open again even with
     * restoring off: v0.4-design 11) */
    bool all = restore_windows && !getenv("OSD_NO_RESTORE");
    FILE *f = again || getenv("OSD_NO_RESTORE") ? NULL : fopen(path, "r");
    char line[PATH_MAX * 3 + 128];
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        char *fl[11] = { 0 };
        int k = 0;
        for (char *p = line, *t; k < 11 && (t = strsep(&p, "\t"));) fl[k++] = t;
        struct stat st;
        bool wa = k >= 10 && (!strcmp(fl[8], "1") || fl[9][0]);
        if (!all && !wa) continue;
        if (k >= 8 && !strcmp(fl[0], "F") && stat(fl[1], &st) == 0 && S_ISDIR(st.st_mode)) {
            int v = atoi(fl[2]);
            next_w = atof(fl[3]);
            next_h = atof(fl[4]);
            struct folder *nf = open_window(fl[1], v == 1 ? UI_VIEW_DETAILS : v == 2 ? UI_VIEW_TREE : UI_VIEW_ICON, false);
            if (nf && k >= 10) workarea_join(nf, fl[9]);   /* (its work area's group again) */
            /* (asked once it has its title; it shows only after a round trip) */
            if (nf) place_next("io.github.sungsookhim.Objectspace.shell", ui_window_title(nf->win), atoi(fl[5]), atoi(fl[6]));
            if (nf && atoi(fl[7])) ui_window_set_maximized(nf->win);
        } else if (k >= 5 && !strcmp(fl[0], "S")) {
            place_next("io.github.sungsookhim.Objectspace.Find", "Find", atoi(fl[3]), atoi(fl[4]));
            findwin_open(fl[1], fl[2]);
        } else if (k >= 5 && !strcmp(fl[0], "N")) {
            place_next("io.github.sungsookhim.Objectspace.notebook", "", atoi(fl[3]), atoi(fl[4]));   /* (its title comes with its pages) */
            if (open_properties(fl[1])) props_open->want_page = (size_t)atoll(fl[2]);
        }
    }
    if (f) fclose(f);
    start_recording();   /* (also with restoring off: turned on again, it has the list) */
}

/* ---- folder windows as they were last closed (0.4 step 5)
 *
 * Each view's window is kept on the folder (per user: osdd's properties,
 * with no field): win_icon, win_details, win_tree as "x,y,w,h,maximized,
 * scroll" (x -1: not known, as inside GNOME), and win_view, the view it
 * was last closed in (what a plain Open opens). In the Objectspace session the
 * compositor puts it back in its place ("place"); GNOME places it itself. */
static const char *const view_keys[4] = { "icon", "details", "tree", "column" };

static struct folder *open_in(const char *path, ui_view view)
{
    for (struct folder *o = folders; o; o = o->next)
        if (!o->closing && !o->desktop && !o->col_owner && !strcmp(o->path, path) &&
            (view == VIEW_LAST || (view == VIEW_GALLERY ? o->gallery : ui_container_view(o->cont) == view && !o->gallery))) return o;
    return NULL;
}

struct win_req { struct win_req *next; char path[PATH_MAX]; ui_view view; char group[PATH_MAX]; };   /* group: the work area it is opened from */
static struct win_req *win_reqs;

static void got_win(void *arg, const cv *reply)
{
    struct win_req *r = arg;
    for (struct win_req **pp = &win_reqs; *pp; pp = &(*pp)->next)
        if (*pp == r) { *pp = r->next; break; }
    const cv *res = reply ? cv_get(reply, "result") : NULL;
    char geo[4][128] = { "", "", "", "" }, last[16] = "";
    for (size_t i = 0; res && res->k == CV_ARRAY && i < res->n; i++) {
        const char *k = cv_text(&res->items[i], "name"), *v = cv_text(&res->items[i], "value");
        if (!k || !v) continue;
        if (!strcmp(k, "win_view")) snprintf(last, sizeof last, "%s", v);
        for (int j = 0; j < 4; j++)
            if (!strncmp(k, "win_", 4) && !strcmp(k + 4, view_keys[j])) snprintf(geo[j], sizeof geo[j], "%s", v);
    }
    ui_view v = r->view;
    bool gal = v == VIEW_GALLERY || (v == VIEW_LAST && !strcmp(last, "gallery"));
    if (v == VIEW_LAST) v = !strcmp(last, "details") ? UI_VIEW_DETAILS : !strcmp(last, "tree") ? UI_VIEW_TREE
                          : !strcmp(last, "column") ? UI_VIEW_LIST : UI_VIEW_ICON;
    if (gal) v = UI_VIEW_ICON;   /* (the Gallery: the Icon view, a strip) */
    struct folder *f = open_in(r->path, gal ? VIEW_GALLERY : v);
    if (f) { workarea_join(f, r->group); ui_window_activate(f->win); free(r); return; }   /* (opened meanwhile) */
    int x = -1, y = -1, mx = 0;
    double w = 0, h = 0, sc = 0;
    bool have = sscanf(geo[v], "%d,%d,%lf,%lf,%d,%lf", &x, &y, &w, &h, &mx, &sc) >= 4 && w >= 100 && h >= 80;
    if (have) { next_w = w; next_h = h; }
    f = open_window(r->path, v, false);
    if (f && gal) gallery_set(f, true);
    if (f) workarea_join(f, r->group);   /* opened from a work area: its group's */
    if (f && have) {
        place_next("io.github.sungsookhim.Objectspace.shell", ui_window_title(f->win), x, y);
        if (mx) ui_window_set_maximized(f->win);
        f->want_scroll = v == UI_VIEW_TREE ? 0 : sc;
    }
    free(r);
}

struct folder *open_folder(const char *path, ui_view view) { return open_folder_from(NULL, path, view); }

/* Opened from a folder's window: a work area's (or one of its group's),
 * the new window joins its group (0.4 step 9, the owner's follow-up: a
 * shadow of a folder, or a link to one, too). */
struct folder *open_folder_from(struct folder *from, const char *path, ui_view view)
{
    char real[PATH_MAX];
    const char *want = realpath(path, real) ? real : path;
    const char *group = workarea_group_of(from);
    struct folder *o = open_in(want, view);
    if (o) { workarea_join(o, group); ui_window_activate(o->win); return o; }   /* open already: switch to it, as OS/2 did */
    for (struct win_req *r = win_reqs; r; r = r->next)
        if (!strcmp(r->path, want) && r->view == view) return NULL;   /* (asked already: a second click) */
    struct win_req *r = calloc(1, sizeof *r);
    snprintf(r->path, sizeof r->path, "%s", want);
    snprintf(r->group, sizeof r->group, "%s", group ? group : "");
    r->view = view;
    r->next = win_reqs;
    win_reqs = r;
    svc_props(want, got_win, r);
    return NULL;
}

/* Closing: where it is, how big, how far scrolled, for the next Open. */
void folder_window_save(struct folder *f)
{
    if (f->desktop || !f->win || f->col_owner || !plain(f->path)) return;
    ui_view v = ui_container_view(f->cont);
    int x = -1, y = -1;
    bool mx = false;
    if (!winlist_where("io.github.sungsookhim.Objectspace.shell", ui_window_title(f->win), &x, &y, &mx)) x = y = -1;
    mx = mx || ui_window_maximized(f->win);
    double w = ui_surface_width(f->win), h = ui_surface_height(f->win);
    if (mx && f->open_w > 0) { w = f->open_w; h = f->open_h; }   /* (its size when not maximized) */
    char key[16], val[128];
    snprintf(key, sizeof key, "win_%s", view_keys[v]);
    snprintf(val, sizeof val, "%d,%d,%.0f,%.0f,%d,%.0f", x, y, w, h, mx, v == UI_VIEW_TREE ? 0.0 : ui_container_scroll_y(f->cont));
    const char *vk = f->gallery ? "gallery" : view_keys[v];   /* (the Gallery: its geometry the Icon view's) */
    cv a = { .k = CV_TEXT, .s = val, .len = strlen(val) }, b = { .k = CV_TEXT, .s = (char *)vk, .len = strlen(vk) };
    svc_settings_set(f->path, key, &a, -1, ignore_reply, NULL);
    svc_settings_set(f->path, "win_view", &b, -1, ignore_reply, NULL);
}

/* Scrolled back to where it was, once its contents are there (again as
 * they grow: its stored positions come after its names). */
void folder_scroll_restore(struct folder *f)
{
    if (f->want_scroll <= 0 || !f->cont) return;
    ui_container_scroll_by(f->cont, f->want_scroll - ui_container_scroll_y(f->cont));
    if (ui_container_scroll_y(f->cont) >= f->want_scroll - 1) f->want_scroll = 0;
}

struct folder *open_desktop(const char *path)
{
    char d[PATH_MAX];
    if (!path) { desktop_dir(d, sizeof d); path = d; }
    struct folder *f = open_window(path, UI_VIEW_ICON, true);
    desktop_first_start(f->path);
    return f;
}

/* A pane (the Column view's column after the first, columns.c): a folder
 * with no window of its own, drawn in its owner's, read and followed as
 * a window's folder is. */
struct folder *pane_open(struct folder *owner, const char *path)
{
    struct folder *f = calloc(1, sizeof *f);
    f->menubar_open = f->menubar_last = f->menubar_kbd = -1;
    f->id = next_folder_id++;
    char real[PATH_MAX];
    snprintf(f->path, sizeof f->path, "%s", realpath(path, real) ? real : path);
    const char *base = strrchr(f->path, '/');
    snprintf(f->title, sizeof f->title, "%s", base && base[1] ? base + 1 : f->path);
    f->col_owner = owner;
    f->win = owner->win;
    f->arrange_offered = -1;
    f->lay = layout_new(UI_CELL_W, UI_CELL_H);
    f->whole_titles = true;
    f->show_hidden = f->show_ext = true;
    layout_set_height_fn(f->lay, lay_h, f);
    layout_set_width_fn(f->lay, lay_w, f);
    f->free_layout = -1;
    f->cont = ui_container_new(f->win, &folder_src, f, UI_VIEW_LIST);
    f->sort_choice = -1;
    f->icon_size = -1;
    f->next = folders;
    folders = f;
    svc_resolve(f->path, got_title, as_arg(f));
    svc_subscribe_folder(f->path, got_sub, as_arg(f));
    bg_follow(f);   /* (its sort, hidden files, extensions: its own) */
    request_more(f, false);
    return f;
}

struct folder *open_window(const char *path, ui_view view, bool desktop)
{
    char real0[PATH_MAX];
    const char *want = realpath(path, real0) ? real0 : path;
    for (struct folder *o = folders; o; o = o->next)
        if (!o->closing && !o->col_owner && !strcmp(o->path, want) && ui_container_view(o->cont) == view && !desktop) {
            ui_window_activate(o->win);   /* already open in this view: switch to it, as OS/2 did */
            return o;
        }
    struct folder *f = calloc(1, sizeof *f);
    f->menubar_open = f->menubar_last = f->menubar_kbd = -1;
    f->id = next_folder_id++;
    char real[PATH_MAX];
    snprintf(f->path, sizeof f->path, "%s", realpath(path, real) ? real : path);
    const char *base = strrchr(f->path, '/');
    snprintf(f->title, sizeof f->title, "%s", base && base[1] ? base + 1 : f->path);
    double w = view == UI_VIEW_ICON ? 640 : 760, h = 480;
    const char *sz = getenv("OSD_SHELL_SIZE");
    if (sz) sscanf(sz, "%lfx%lf", &w, &h);
    if (next_w > 0 && next_h > 0 && !desktop) { w = next_w; h = next_h; }   /* (reopened at login: its size) */
    next_w = next_h = 0;
    f->open_w = w;
    f->arrange_offered = -1;
    f->open_h = h;
    f->desktop = desktop;
    if (desktop) findwin_set_desktop(path);   /* Find's saved results go there */
    if (desktop) {
        /* Its app ID tells the GNOME Shell extension which window to make
         * GNOME's desktop (below everything, on every workspace). */
        snprintf(f->title, sizeof f->title, "Desktop");
        f->win = ui_window_new(app, &win_ops, f, "io.github.sungsookhim.Objectspace.Desktop", w, h);
        ui_window_set_frameless(f->win, true);
        ui_a11y_window(f->win, UI_ROLE_DESKTOP, NULL);   /* for screen readers: the desktop */
        ui_window_set_maximized(f->win);
    } else {
        f->win = ui_window_new(app, &win_ops, f, "io.github.sungsookhim.Objectspace.shell", w, h);
    }
    f->lay = layout_new(UI_CELL_W, UI_CELL_H);
    f->whole_titles = true;   /* (until its Icon view page says otherwise) */
    f->show_hidden = f->show_ext = true;   /* (until its properties come) */
    layout_set_height_fn(f->lay, lay_h, f);
    layout_set_width_fn(f->lay, lay_w, f);
    f->free_layout = -1;   /* (its Layout: the property, when it comes) */
    f->cont = ui_container_new(f->win, &folder_src, f, view);
    ui_container_set_whole_titles(f->cont, true);
    f->sort_choice = -1;
    f->icon_size = -1;   /* (its set: the System's until its properties come) */
    ui_container_set_head_fns(f->cont, head_clicked, cols_resized, as_arg(f));
    if (desktop) {
        ui_container_set_backdrop(f->cont, desk_backdrop, f);
        wallpaper_start(app, desk_wallpaper_changed, as_arg(f));
    }
    if (view == UI_VIEW_TREE) tree_start(f);
    f->next = folders;
    folders = f;
    if (view == UI_VIEW_LIST) columns_start(f);   /* the Column view: its own list the first column */
    update_title(f);
    layout(f);
    if (!desktop) svc_resolve(f->path, got_title, as_arg(f));
    if (!desktop) raise_in(f, "window.open", NULL, "folder");
    notify_in_use(f->path);
    svc_subscribe_folder(f->path, got_sub, as_arg(f));
    if (!desktop) bg_follow(f);   /* (the desktop's after its first start: then osdd knows it is the desktop) */
    svc_layout(f->path, got_layout, as_arg(f));
    request_more(f, false);
    return f;
}

/* Window events from the GNOME Shell extension, one line each on
 * standard input: event TAB app TAB title TAB x TAB y TAB w TAB h. */
char ev_buf[8192];

size_t ev_len;
