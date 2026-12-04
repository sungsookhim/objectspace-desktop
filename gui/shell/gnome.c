/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Settings shared with GNOME (gnome.h). */
#define _GNU_SOURCE
#include "gnome.h"

#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static ui_app *app;
static bool both;
static void (*osd_set)(const char *cls, const char *key, const char *value);
static void (*font_changed)(void);
static bool read_osd_once;    /* the objects' values have been read at least once */

/* GNOME's values we follow (text as gsettings prints it, unquoted). */
static struct { const char *schema, *key; char val[256]; } g[] = {
    { "org.gnome.desktop.interface", "color-scheme", "" },
    { "org.gnome.desktop.a11y.interface", "high-contrast", "" },
    { "org.gnome.desktop.peripherals.mouse", "left-handed", "" },
    { "org.gnome.desktop.peripherals.mouse", "double-click", "" },
    { "org.gnome.desktop.sound", "event-sounds", "" },
    { "org.gnome.desktop.interface", "font-name", "" },
    { "org.gnome.desktop.interface", "text-scaling-factor", "" },
    { "org.gnome.desktop.interface", "accent-color", "" },   /* (GNOME 47 on; written, not followed) */
};
#define NG (sizeof g / sizeof *g)
enum { G_SCHEME, G_CONTRAST, G_LEFT, G_DOUBLE, G_SOUNDS, G_FONT, G_SCALE, G_ACCENT };

/* The Objectspace objects' values. */
static char w_scheme[32], w_left[8], w_double[16], w_sounds[8];
static char scheme_from_gnome[32];   /* the scheme GNOME's values chose (its accent not written back inside GNOME) */

static pid_t mon_pid[4];
static int mon_fd[4] = { -1, -1, -1, -1 };

const char *gnome_value(const char *key)
{
    for (size_t i = 0; i < NG; i++) if (!strcmp(g[i].key, key)) return g[i].val;
    return NULL;
}

static bool off(void) { return getenv("OSD_NO_GSETTINGS") != NULL; }

bool gnome_get(const char *schema, const char *key, char *out, size_t n)
{
    char cmd[512], buf[4096 + 64] = "";
    snprintf(cmd, sizeof cmd, "gsettings get %s %s 2>/dev/null", schema, key);
    FILE *p = popen(cmd, "r");
    if (!p) return false;
    bool ok = fgets(buf, sizeof buf, p) != NULL;
    pclose(p);
    if (!ok) return false;
    buf[strcspn(buf, "\n")] = 0;
    char *s = buf;
    size_t l = strlen(s);
    if (l >= 2 && s[0] == '\'' && s[l - 1] == '\'') { s[l - 1] = 0; s++; }
    if (!strncmp(s, "uint32 ", 7)) s += 7;
    snprintf(out, n, "%s", s);
    return true;
}

static void gget(size_t i) { gnome_get(g[i].schema, g[i].key, g[i].val, sizeof g[i].val); }

/* gsettings set, for values we make (enums, numbers, booleans). */
static void gset(size_t i, const char *value)
{
    if (!strcmp(g[i].val, value)) return;
    snprintf(g[i].val, sizeof g[i].val, "%s", value);   /* what GNOME will say: no echo */
    bool str = i == G_SCHEME || i == G_ACCENT;
    char arg[300];
    snprintf(arg, sizeof arg, str ? "'%s'" : "%s", value);
    char *argv[] = { "gsettings", "set", (char *)g[i].schema, (char *)g[i].key, arg, NULL };
    pid_t pid;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) == 0) waitpid(pid, NULL, 0);
}

/* (0.10) A boolean of GNOME's of the System's own (per-window input
 * sources): written when it differs (nothing without gsettings). */
void gnome_set_bool(const char *schema, const char *key, bool on)
{
    char cur[32];
    if (off() || (gnome_get(schema, key, cur, sizeof cur) && !strcmp(cur, on ? "true" : "false"))) return;
    char *argv[] = { "gsettings", "set", (char *)schema, (char *)key, on ? "true" : "false", NULL };
    pid_t pid;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) == 0) waitpid(pid, NULL, 0);
}

/* GNOME's font: "Family Name 11" in points; Objectspace draws in pixels (96 dpi). */
static void apply_font(void)
{
    char fam[256];
    snprintf(fam, sizeof fam, "%s", g[G_FONT].val);
    char *sp = strrchr(fam, ' ');
    double pt = sp ? atof(sp + 1) : 0, scale = atof(g[G_SCALE].val);
    if (!sp || pt <= 0) return;
    *sp = 0;
    if (scale <= 0) scale = 1;
    double px = pt * 96.0 / 72.0 * scale;
    double before = ui_scheme_now.font_px, scale_before = ui_text_scale();
    ui_text_set_scale(scale);   /* the Font Palette's sizes too */
    ui_text_set_font(fam, (double)(int)(px + 0.5));
    if ((ui_scheme_now.font_px != before || ui_text_scale() != scale_before) && font_changed) font_changed();
}

/* The scheme as libadwaita sees a desktop (0.7 step 6, v0.6-design 9):
 * dark by its colours (a scheme of the user's from Dark is dark too: its
 * windows' background), high contrast by its name. */
static double luma(ui_color c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }
static bool scheme_contrast(void) { return ui_scheme_now.name && strcasestr(ui_scheme_now.name, "contrast"); }
static bool scheme_dark(void) { return luma(ui_scheme_now.client_bg) < 0.4; }

/* GNOME's accent colour nearest the scheme's selection: by hue, or
 * slate for a grey one (libadwaita's: blue #3584e4, teal #2190a4, green
 * #3a944a, yellow #c88800, orange #ed5b00, red #e62d42, pink #d56199,
 * purple #9141ac, slate #6f8396). Classic's navy: blue. */
const char *gnome_accent_of(ui_color c)
{
    double mx = fmax(c.r, fmax(c.g, c.b)), mn = fmin(c.r, fmin(c.g, c.b)), d = mx - mn;
    if (mx <= 0 || d / mx < 0.25 || d < 0.08) return "slate";
    double h;
    if (mx == c.r) h = 60 * fmod((c.g - c.b) / d, 6);
    else if (mx == c.g) h = 60 * ((c.b - c.r) / d + 2);
    else h = 60 * ((c.r - c.g) / d + 4);
    if (h < 0) h += 360;
    static const struct { const char *name; double hue; } acc[] = {
        { "blue", 213 }, { "teal", 189 }, { "green", 130 }, { "yellow", 41 },
        { "orange", 23 }, { "red", 353 }, { "pink", 331 }, { "purple", 285 },
    };
    const char *best = "blue";
    double bd = 999;
    for (size_t i = 0; i < sizeof acc / sizeof *acc; i++) {
        double dd = fabs(h - acc[i].hue);
        if (dd > 180) dd = 360 - dd;
        if (dd < bd) { bd = dd; best = acc[i].name; }
    }
    return best;
}

/* GNOME -> Objectspace: the scheme changed only when it is not already
 * as GNOME says (a dark scheme of the user's kept when GNOME says dark). */
static void to_osd(void)
{
    if (!both || !osd_set || !read_osd_once) return;
    bool hc = !strcmp(g[G_CONTRAST].val, "true"), dark = !strcmp(g[G_SCHEME].val, "prefer-dark");
    const char *sch = NULL;
    if (hc && !scheme_contrast()) sch = "high contrast";
    else if (!hc && scheme_contrast()) sch = dark ? "dark" : "classic";
    else if (!hc && dark != scheme_dark()) sch = dark ? "dark" : "classic";
    if (sch && strcasecmp(w_scheme, sch)) {
        snprintf(w_scheme, sizeof w_scheme, "%s", sch);
        snprintf(scheme_from_gnome, sizeof scheme_from_gnome, "%s", sch);
        osd_set("OsdSchemePalette", "scheme", sch);
    }
    const char *lh = !strcmp(g[G_LEFT].val, "true") ? "1" : "0";
    if (g[G_LEFT].val[0] && strcmp(w_left, lh)) { snprintf(w_left, sizeof w_left, "%s", lh); osd_set("OsdMouse", "left_handed", lh); }
    if (atoi(g[G_DOUBLE].val) > 0 && strcmp(w_double, g[G_DOUBLE].val)) {
        snprintf(w_double, sizeof w_double, "%s", g[G_DOUBLE].val);
        osd_set("OsdMouse", "double_click_ms", g[G_DOUBLE].val);
    }
    const char *es = !strcmp(g[G_SOUNDS].val, "false") ? "0" : "1";
    if (g[G_SOUNDS].val[0] && strcmp(w_sounds, es)) { snprintf(w_sounds, sizeof w_sounds, "%s", es); osd_set("OsdSound", "enabled", es); }
}

/* Objectspace -> GNOME. */
static void to_gnome(void)
{
    if (!both) return;
    if (w_scheme[0] && scheme_contrast()) gset(G_CONTRAST, "true");
    else if (w_scheme[0]) {
        gset(G_CONTRAST, "false");
        bool dark = scheme_dark();
        /* a light one is GNOME's default, unless GNOME already says light */
        if (dark || strcmp(g[G_SCHEME].val, "prefer-light")) gset(G_SCHEME, dark ? "prefer-dark" : "default");
    }
    /* libadwaita's accent (0.7): inside GNOME only for a scheme chosen in
     * Objectspace (not one GNOME's dark or high contrast chose) */
    bool gnomes = !getenv("OSD_SESSION") && !strcasecmp(w_scheme, scheme_from_gnome);
    if (w_scheme[0] && !gnomes) gset(G_ACCENT, gnome_accent_of(ui_scheme_now.selection));
    if (w_left[0]) gset(G_LEFT, !strcmp(w_left, "1") ? "true" : "false");
    if (atoi(w_double) > 0) gset(G_DOUBLE, w_double);
    if (w_sounds[0]) gset(G_SOUNDS, !strcmp(w_sounds, "1") ? "true" : "false");
}

void gnome_osd_value(const char *cls, const char *key, const char *value)
{
    if (!strcmp(cls, "OsdSchemePalette") && !strcmp(key, "scheme")) snprintf(w_scheme, sizeof w_scheme, "%s", value);
    else if (!strcmp(cls, "OsdMouse") && !strcmp(key, "left_handed")) snprintf(w_left, sizeof w_left, "%s", value);
    else if (!strcmp(cls, "OsdMouse") && !strcmp(key, "double_click_ms")) snprintf(w_double, sizeof w_double, "%s", value);
    else if (!strcmp(cls, "OsdSound") && !strcmp(key, "enabled")) snprintf(w_sounds, sizeof w_sounds, "%s", value);
}

void gnome_osd_read(void)
{
    if (off()) return;
    if (!read_osd_once) {
        /* the first time: inside GNOME, GNOME's values win (a setting made
         * there is not overwritten behind the user's back); in the
         * Objectspace session, Objectspace's (its scheme is the desktop's
         * look: libadwaita programs follow it, 0.7 step 6) */
        read_osd_once = true;
        if (getenv("OSD_SESSION")) to_gnome();
        else to_osd();
        return;
    }
    to_gnome();
}

/* ------------------------------------------------------------ following */

static void read_all(void)
{
    for (size_t i = 0; i < NG; i++) gget(i);
}

static void on_monitor(void *arg, int fd, short rev)
{
    (void)arg;
    char buf[4096];
    ssize_t n = read(fd, buf, sizeof buf);
    if (n <= 0 || (rev & (POLLHUP | POLLERR))) {
        ui_app_unwatch_fd(app, fd);
        close(fd);
        for (int i = 0; i < 4; i++) if (mon_fd[i] == fd) mon_fd[i] = -1;
        return;
    }
    read_all();
    apply_font();
    to_osd();
}

static void monitor(int i, const char *schema)
{
    int p[2];
    if (pipe2(p, O_CLOEXEC) != 0) return;
    char *argv[] = { "gsettings", "monitor", (char *)schema, NULL };
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    int e = posix_spawnp(&mon_pid[i], argv[0], &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(p[1]);
    if (e) { close(p[0]); mon_pid[i] = 0; return; }
    mon_fd[i] = p[0];
    ui_app_watch_fd(app, p[0], POLLIN, on_monitor, NULL);
}

void gnome_start(ui_app *a, bool both_ways, void (*set)(const char *cls, const char *key, const char *value),
                 void (*font)(void))
{
    app = a;
    both = both_ways;
    osd_set = set;
    font_changed = font;
    if (off()) return;
    read_all();
    apply_font();
    monitor(0, "org.gnome.desktop.interface");
    if (both) {
        monitor(1, "org.gnome.desktop.a11y.interface");
        monitor(2, "org.gnome.desktop.peripherals.mouse");
        monitor(3, "org.gnome.desktop.sound");
    }
}

void gnome_stop(void)
{
    for (int i = 0; i < 4; i++) {
        if (mon_fd[i] >= 0) { ui_app_unwatch_fd(app, mon_fd[i]); close(mon_fd[i]); mon_fd[i] = -1; }
        if (mon_pid[i] > 0) { kill(mon_pid[i], SIGTERM); waitpid(mon_pid[i], NULL, 0); mon_pid[i] = 0; }
    }
}
