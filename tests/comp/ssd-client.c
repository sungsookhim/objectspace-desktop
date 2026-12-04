/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * A test client for osd-compositor: one xdg toplevel that asks for a
 * server-side frame (xdg-decoration) and fills itself with a colour, at
 * whatever size it is configured to (400x300 when the compositor leaves
 * it the choice). It logs every configure and exits when asked to close.
 *
 * usage: ssd-client TITLE [RRGGBB] [csd|max]   (csd: no decoration asked for;
 *        max: asks to be maximized before it first shows, as LibreOffice does)
 * SSD_APP_ID: its app ID instead of Objectspace's test one (an app with an icon).
 * Keys it gets are logged ("key TITLE: SYM, layout N"; 0.10: each window's
 * input source).
 */
#define _GNU_SOURCE
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

#include "xdg-shell-client-protocol.h"
#include "xdg-decoration-unstable-v1-client-protocol.h"

static struct wl_compositor *comp;
static struct wl_shm *shm;
static struct xdg_wm_base *wm;
static struct zxdg_decoration_manager_v1 *deco_mgr;
static struct wl_surface *surf;
static struct xdg_surface *xs;
static struct xdg_toplevel *top;
static int w = 400, h = 300, pend_w, pend_h;
static uint32_t color = 0xff3060a0;
static bool running = true, maximized;
static const char *title_now = "";

/* ---- the keyboard: what each key types, by the layout the compositor says */
static struct xkb_context *xctx;
static struct xkb_keymap *xmap;
static struct xkb_state *xst;

static void kb_keymap(void *d, struct wl_keyboard *k, uint32_t fmt, int32_t fd, uint32_t size)
{
    (void)d; (void)k;
    char *m = fmt == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 ? mmap(NULL, size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (m == MAP_FAILED) return;
    if (!xctx) xctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (xst) xkb_state_unref(xst);
    if (xmap) xkb_keymap_unref(xmap);
    xmap = xkb_keymap_new_from_string(xctx, m, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(m, size);
    xst = xmap ? xkb_state_new(xmap) : NULL;
}
static void kb_enter(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf, struct wl_array *keys) { (void)d; (void)k; (void)s; (void)sf; (void)keys; }
static void kb_leave(void *d, struct wl_keyboard *k, uint32_t s, struct wl_surface *sf) { (void)d; (void)k; (void)s; (void)sf; }
static void kb_key(void *d, struct wl_keyboard *k, uint32_t serial, uint32_t time, uint32_t key, uint32_t state)
{
    (void)d; (void)k; (void)serial; (void)time;
    if (!xst || state != WL_KEYBOARD_KEY_STATE_PRESSED) return;
    char name[64];
    xkb_keysym_get_name(xkb_state_key_get_one_sym(xst, key + 8), name, sizeof name);
    xkb_layout_index_t g = 0;
    for (xkb_layout_index_t i = 0; i < xkb_keymap_num_layouts(xmap); i++)
        if (xkb_state_layout_index_is_active(xst, i, XKB_STATE_LAYOUT_EFFECTIVE)) g = i;
    fprintf(stderr, "key %s: %s, layout %u\n", title_now, name, g + 1);
}
static void kb_mods(void *d, struct wl_keyboard *k, uint32_t s, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group)
{
    (void)d; (void)k; (void)s;
    if (xst) xkb_state_update_mask(xst, dep, lat, lock, 0, 0, group);
}
static void kb_repeat(void *d, struct wl_keyboard *k, int32_t r, int32_t dl) { (void)d; (void)k; (void)r; (void)dl; }
static const struct wl_keyboard_listener kb_l = { kb_keymap, kb_enter, kb_leave, kb_key, kb_mods, kb_repeat };

static void seat_caps(void *d, struct wl_seat *seat, uint32_t caps)
{
    (void)d;
    static struct wl_keyboard *kb;
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) && !kb) {
        kb = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(kb, &kb_l, NULL);
    }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) { (void)d; (void)s; (void)n; }
static const struct wl_seat_listener seat_l = { seat_caps, seat_name };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver)
{
    if (getenv("SSD_LIST_GLOBALS")) fprintf(stderr, "global %s\n", iface);   /* (0.10: what this program is offered) */
    (void)d; (void)ver;
    if (!strcmp(iface, wl_compositor_interface.name)) comp = wl_registry_bind(r, name, &wl_compositor_interface, 4);
    else if (!strcmp(iface, wl_shm_interface.name)) shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) wm = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
    else if (!strcmp(iface, wl_seat_interface.name)) wl_seat_add_listener(wl_registry_bind(r, name, &wl_seat_interface, 5), &seat_l, NULL);
    else if (!strcmp(iface, zxdg_decoration_manager_v1_interface.name))
        deco_mgr = wl_registry_bind(r, name, &zxdg_decoration_manager_v1_interface, 1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t n) { (void)d; (void)r; (void)n; }
static const struct wl_registry_listener reg_l = { reg_global, reg_remove };

static void ping(void *d, struct xdg_wm_base *b, uint32_t s) { (void)d; xdg_wm_base_pong(b, s); }
static const struct xdg_wm_base_listener wm_l = { ping };

static void draw(void)
{
    int stride = w * 4, size = stride * h;
    int fd = memfd_create("ssd-client", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, size) < 0) return;
    uint32_t *px = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            px[y * w + x] = ((x / 20 + y / 20) % 2) ? color : (color & 0xff000000) | ((color & 0xfefefe) >> 1);
    munmap(px, (size_t)size);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, size);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, w, h, stride, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_surface_attach(surf, buf, 0, 0);
    wl_surface_damage_buffer(surf, 0, 0, w, h);
    wl_surface_commit(surf);
}

static void xs_configure(void *d, struct xdg_surface *x, uint32_t serial)
{
    (void)d;
    xdg_surface_ack_configure(x, serial);
    if (pend_w > 0 && pend_h > 0) { w = pend_w; h = pend_h; }
    fprintf(stderr, "ssd-client: configured %dx%d%s\n", w, h, maximized ? " maximized" : "");
    draw();
}
static const struct xdg_surface_listener xs_l = { xs_configure };

static void top_configure(void *d, struct xdg_toplevel *t, int32_t cw, int32_t ch, struct wl_array *states)
{
    (void)d; (void)t;
    pend_w = cw;
    pend_h = ch;
    maximized = false;
    uint32_t *s;
    wl_array_for_each(s, states) if (*s == XDG_TOPLEVEL_STATE_MAXIMIZED) maximized = true;
}
static void top_close(void *d, struct xdg_toplevel *t) { (void)d; (void)t; fprintf(stderr, "ssd-client: asked to close\n"); running = false; }
static void top_bounds(void *d, struct xdg_toplevel *t, int32_t a, int32_t b) { (void)d; (void)t; (void)a; (void)b; }
static void top_caps(void *d, struct xdg_toplevel *t, struct wl_array *c) { (void)d; (void)t; (void)c; }
static const struct xdg_toplevel_listener top_l = { top_configure, top_close, top_bounds, top_caps };

static void deco_mode(void *d, struct zxdg_toplevel_decoration_v1 *z, uint32_t mode)
{
    (void)d; (void)z;
    fprintf(stderr, "ssd-client: decoration %s\n", mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE ? "server side" : "client side");
}
static const struct zxdg_toplevel_decoration_v1_listener deco_l = { deco_mode };

int main(int argc, char **argv)
{
    const char *title = argc > 1 ? argv[1] : "Test";
    title_now = title;
    if (argc > 2) color = 0xff000000 | (uint32_t)strtoul(argv[2], NULL, 16);
    bool csd = argc > 3 && !strcmp(argv[3], "csd"), max = argc > 3 && !strcmp(argv[3], "max");
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) { fprintf(stderr, "ssd-client: no display\n"); return 1; }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_l, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shm || !wm) { fprintf(stderr, "ssd-client: missing globals\n"); return 1; }
    xdg_wm_base_add_listener(wm, &wm_l, NULL);
    surf = wl_compositor_create_surface(comp);
    xs = xdg_wm_base_get_xdg_surface(wm, surf);
    xdg_surface_add_listener(xs, &xs_l, NULL);
    top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_l, NULL);
    xdg_toplevel_set_title(top, title);
    const char *app = getenv("SSD_APP_ID");
    xdg_toplevel_set_app_id(top, app && *app ? app : "io.github.sungsookhim.Objectspace.test.ssd");
    if (max) xdg_toplevel_set_maximized(top);
    if (deco_mgr && !csd) {
        struct zxdg_toplevel_decoration_v1 *deco = zxdg_decoration_manager_v1_get_toplevel_decoration(deco_mgr, top);
        zxdg_toplevel_decoration_v1_add_listener(deco, &deco_l, NULL);
        zxdg_toplevel_decoration_v1_set_mode(deco, ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
    wl_surface_commit(surf);
    while (running && wl_display_dispatch(dpy) != -1) {}
    wl_display_disconnect(dpy);
    return 0;
}
