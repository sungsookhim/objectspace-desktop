/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Objectspace Terminal's looks from Objectspace's settings objects (osdd's "setup"): the
 * scheme in use (the Scheme Palette's: colours, frame sizes), the System's
 * frame options, and its Terminal font. Asked once, as the window opens;
 * without osdd (started by hand, outside Objectspace) Classic and the defaults. */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include "cbor.h"
#include "term_setup.h"
#include "ui.h"

static bool io(int fd, void *buf, size_t n, bool wr)
{
    unsigned char *b = buf;
    while (n) {
        ssize_t r = wr ? send(fd, b, n, MSG_NOSIGNAL) : read(fd, b, n);
        if (r <= 0) { if (r < 0 && errno == EINTR) continue; return false; }
        b += r;
        n -= (size_t)r;
    }
    return true;
}

static int connect_osdd(void)
{
    char path[4096];
    const char *s = getenv("OSD_SOCKET"), *rt = getenv("OSD_RUNTIME_DIR"), *xr = getenv("XDG_RUNTIME_DIR");
    if (s && *s) snprintf(path, sizeof path, "%s", s);
    else if (rt && *rt) snprintf(path, sizeof path, "%s/objectspace.sock", rt);
    else if (xr && *xr) snprintf(path, sizeof path, "%s/objectspace.sock", xr);
    else snprintf(path, sizeof path, "/tmp/objectspace-%u/objectspace.sock", (unsigned)getuid());
    struct sockaddr_un sa = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof sa.sun_path) return -1;
    snprintf(sa.sun_path, sizeof sa.sun_path, "%s", path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct timeval tv = { 2, 0 };   /* (a busy or stuck osdd: the defaults after 2 s) */
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) { close(fd); return -1; }
    return fd;
}

/* A settings object's value: its "settings" map's key. */
static const char *setting(const cv *objects, const char *cls, const char *key)
{
    const cv *o = cv_get(objects, cls), *st = o ? cv_get(o, "settings") : NULL;
    return st ? cv_text(st, key) : NULL;
}

static bool color_of(const char *v, ui_color *out)
{
    double rgb[3];
    if (!v || !*v || !ui_parse_color(v, rgb)) return false;
    *out = (ui_color){ rgb[0], rgb[1], rgb[2], 1 };
    return true;
}

bool term_setup_read(term_prefs *p)
{
    memset(p, 0, sizeof *p);
    p->scrollback = -1;
    int fd = connect_osdd();
    if (fd < 0) return false;
    cbuf b;
    cb_init(&b);
    cb_map(&b, 2);
    cb_text(&b, "id"); cb_int(&b, 1);
    cb_text(&b, "op"); cb_text(&b, "setup");
    unsigned char h[4] = { (unsigned char)(b.n >> 24), (unsigned char)(b.n >> 16), (unsigned char)(b.n >> 8), (unsigned char)b.n };
    bool ok = io(fd, h, 4, true) && io(fd, b.d, b.n, true);
    cb_free(&b);
    cv m = { 0 };
    bool got = false;
    for (int tries = 0; ok && !got && tries < 16; tries++) {   /* (events may come first) */
        if (!io(fd, h, 4, false)) break;
        size_t n = (size_t)h[0] << 24 | (size_t)h[1] << 16 | (size_t)h[2] << 8 | h[3];
        if (n > (64u << 20)) break;
        unsigned char *buf = malloc(n ? n : 1);
        if (!buf || !io(fd, buf, n, false)) { free(buf); break; }
        int rc = cv_decode(buf, n, &m);
        free(buf);
        if (rc) break;
        int64_t id;
        if (cv_int(&m, "id", &id) && id == 1) got = true;
        else cv_free(&m);
    }
    close(fd);
    if (!got) return false;
    const cv *res = cv_get(&m, "result"), *objs = res ? cv_get(res, "objects") : NULL, *sch = res ? cv_get(res, "schemes") : NULL;
    /* every scheme defined, the Scheme Palette's used */
    for (size_t i = 0; sch && sch->k == CV_ARRAY && i < sch->n; i++) {
        const char *t = cv_text(&sch->items[i], "title"), *v = cv_text(&sch->items[i], "values");
        if (t && *t && v) ui_scheme_define(t, "classic", v);
    }
    const char *use = objs ? setting(objs, "OsdSchemePalette", "scheme") : NULL;
    if (!use || !ui_scheme_use(use)) ui_scheme_use("classic");
    /* the System's frame options (corners, border, title layout ...) */
    const cv *so = objs ? cv_get(objs, "OsdSystem") : NULL, *st = so ? cv_get(so, "settings") : NULL;
    for (size_t i = 0; st && st->k == CV_MAP && i < st->n; i++) {
        const cv *k = &st->items[2 * i], *v = &st->items[2 * i + 1];
        if (k->k == CV_TEXT && v->k == CV_TEXT) ui_scheme_set_option(k->s, v->s);
    }
    const char *tf = objs ? setting(objs, "OsdSystem", "font_terminal") : NULL;
    if (tf && *tf && ui_font_valid(tf)) snprintf(p->font, sizeof p->font, "%s", tf);
    /* the Terminal object's own (0.8) */
    const char *v = objs ? setting(objs, "OsdTerminal", "font") : NULL;
    if (v && *v && ui_font_valid(v)) snprintf(p->font, sizeof p->font, "%s", v);
    p->has_bg = color_of(objs ? setting(objs, "OsdTerminal", "background") : NULL, &p->bg);
    p->has_fg = color_of(objs ? setting(objs, "OsdTerminal", "text") : NULL, &p->fg);
    for (int i = 0; i < 16; i++) {
        char k[16];
        snprintf(k, sizeof k, "color%d", i);
        p->has_pal[i] = color_of(objs ? setting(objs, "OsdTerminal", k) : NULL, &p->pal[i]);
    }
    v = objs ? setting(objs, "OsdTerminal", "columns") : NULL;
    if (v && atoi(v) > 0) p->cols = atoi(v);
    v = objs ? setting(objs, "OsdTerminal", "rows") : NULL;
    if (v && atoi(v) > 0) p->rows = atoi(v);
    v = objs ? setting(objs, "OsdTerminal", "scrollback") : NULL;
    if (v && *v) { long s = atol(v); p->scrollback = s < 0 ? 0 : s > 100000 ? 100000 : s; }
    static const char *const watch[] = { "OsdTerminal", "OsdSchemePalette", "OsdSystem" };
    for (int i = 0; i < 3 && objs; i++) {
        const cv *o = cv_get(objs, watch[i]);
        const char *a = o ? cv_text(o, "address") : NULL;
        if (a && *a) snprintf(p->addrs[p->naddrs++], sizeof p->addrs[0], "%s", a);
        else if (i == 0) p->addrs[p->naddrs++][0] = 0;   /* (the first: the Terminal object's, or none) */
    }
    cv_free(&m);
    return true;
}

bool term_setup_call(const cbuf *b, cv *reply)
{
    memset(reply, 0, sizeof *reply);
    int fd = connect_osdd();
    if (fd < 0) return false;
    unsigned char h[4] = { (unsigned char)(b->n >> 24), (unsigned char)(b->n >> 16), (unsigned char)(b->n >> 8), (unsigned char)b->n };
    bool ok = io(fd, h, 4, true) && io(fd, b->d, b->n, true), got = false;
    for (int tries = 0; ok && !got && tries < 16; tries++) {   /* (events may come first) */
        if (!io(fd, h, 4, false)) break;
        size_t n = (size_t)h[0] << 24 | (size_t)h[1] << 16 | (size_t)h[2] << 8 | h[3];
        if (n > (64u << 20)) break;
        unsigned char *buf = malloc(n ? n : 1);
        if (!buf || !io(fd, buf, n, false)) { free(buf); break; }
        int rc = cv_decode(buf, n, reply);
        free(buf);
        if (rc) break;
        int64_t id;
        if (cv_int(reply, "id", &id) && id == 1) got = true;
        else cv_free(reply);
    }
    close(fd);
    return got;
}

/* A setting of the Terminal object set (a colour dropped on a terminal):
 * kept there, so every terminal follows. False: no osdd, or no object. */
bool term_setup_set(const term_prefs *p, const char *key, const char *value)
{
    if (!p->naddrs || !p->addrs[0][0]) return false;
    int fd = connect_osdd();
    if (fd < 0) return false;
    cbuf b;
    cb_init(&b);
    cb_map(&b, 4);
    cb_text(&b, "id"); cb_int(&b, 2);
    cb_text(&b, "op"); cb_text(&b, "settings_set");
    cb_text(&b, "target"); cb_text(&b, p->addrs[0]);
    cb_text(&b, "values"); cb_map(&b, 1); cb_text(&b, key); cb_text(&b, value);
    unsigned char h[4] = { (unsigned char)(b.n >> 24), (unsigned char)(b.n >> 16), (unsigned char)(b.n >> 8), (unsigned char)b.n };
    bool ok = io(fd, h, 4, true) && io(fd, b.d, b.n, true);
    cb_free(&b);
    if (ok) ok = io(fd, h, 4, false);   /* (its answer: then it is kept) */
    if (ok) {
        size_t n = (size_t)h[0] << 24 | (size_t)h[1] << 16 | (size_t)h[2] << 8 | h[3];
        unsigned char *buf = n < (1u << 20) ? malloc(n ? n : 1) : NULL;
        ok = buf && io(fd, buf, n, false);
        free(buf);
    }
    close(fd);
    return ok;
}

/* ---- following changes (0.8): a connection of its own, subscribed to the
 * objects; any event on it: read them again */

static void (*watch_fn)(void);
static ui_app *watch_app;
static int watch_fd = -1;

static void on_watch(void *arg, int fd, short rev)
{
    (void)arg;
    unsigned char h[4];
    struct timeval tv = { 1, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    if (!(rev & POLLIN) || !io(fd, h, 4, false)) {   /* osdd gone: no more following */
        ui_app_unwatch_fd(watch_app, fd);
        close(fd);
        watch_fd = -1;
        return;
    }
    size_t n = (size_t)h[0] << 24 | (size_t)h[1] << 16 | (size_t)h[2] << 8 | h[3];
    unsigned char *buf = n < (64u << 20) ? malloc(n ? n : 1) : NULL;
    bool ok = buf && io(fd, buf, n, false);
    cv m = { 0 };
    bool event = ok && cv_decode(buf, n, &m) == 0 && cv_text(&m, "event");
    if (ok) cv_free(&m);
    free(buf);
    if (event && watch_fn) watch_fn();
}

void term_setup_watch(ui_app *app, const term_prefs *p, void (*fn)(void))
{
    if (!p->naddrs || watch_fd >= 0) return;
    int fd = connect_osdd();
    if (fd < 0) return;
    cbuf b;
    cb_init(&b);
    cb_map(&b, 5);
    cb_text(&b, "id"); cb_int(&b, 1);
    cb_text(&b, "op"); cb_text(&b, "subscribe");
    cb_text(&b, "objects"); cb_array(&b, (size_t)p->naddrs);
    for (int i = 0; i < p->naddrs; i++) cb_text(&b, p->addrs[i]);
    cb_text(&b, "folders"); cb_array(&b, 0);
    cb_text(&b, "jobs"); cb_bool(&b, false);
    unsigned char h[4] = { (unsigned char)(b.n >> 24), (unsigned char)(b.n >> 16), (unsigned char)(b.n >> 8), (unsigned char)b.n };
    bool ok = io(fd, h, 4, true) && io(fd, b.d, b.n, true);
    cb_free(&b);
    if (!ok) { close(fd); return; }
    watch_fn = fn;
    watch_app = app;
    watch_fd = fd;
    ui_app_watch_fd(app, fd, POLLIN, on_watch, NULL);   /* (the reply first: not an event, passed over) */
}
