/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Where the text is, for IBus's candidate window (0.10). IBus's panel
 * (ibus-ui-gtk3) cannot place its windows on a Wayland compositor that is
 * not GNOME's: GTK 3 has no way to ask where. So the compositor places
 * the candidate window itself, at the text: it watches, on IBus's own bus,
 * the cursor rectangles IBus passes on to the panel (the Panel interface's
 * SetCursorLocation, in screen coordinates: X11 programs through XIM; and
 * SetCursorLocationRelative, in the coordinates of the window that has the
 * keyboard: GTK's and Objectspace's programs on Wayland). It only listens
 * (a match rule with eavesdrop, as dbus-monitor's): the calls still go to
 * the panel, and are never answered from here.
 *
 * IBus starts after the compositor (the session starts it, or a program
 * does): until it is there, and again when it goes, a look every 2
 * seconds for its address.
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <systemd/sd-bus.h>

#include "comp.h"

static struct {
    sd_bus *bus;
    struct wl_event_source *fd_src, *timer;
    int x, y, w, h;
    bool relative, known;
    bool debug;
    int last_err;           /* (logged once) */
} iw;

/* IBus's address: IBUS_ADDRESS, else the file the daemon wrote for this
 * display (~/.config/ibus/bus/MACHINE-unix-WAYLAND_DISPLAY), as in the
 * toolkit (gui/ui_ibus.c). */
static bool address(char *out, size_t n)
{
    const char *env = getenv("IBUS_ADDRESS");
    if (env && *env) { snprintf(out, n, "%s", env); return true; }
    char mid[64] = "";
    FILE *f = fopen("/etc/machine-id", "r");
    if (!f) f = fopen("/var/lib/dbus/machine-id", "r");
    if (f) { if (!fgets(mid, sizeof mid, f)) mid[0] = 0; fclose(f); }
    mid[strcspn(mid, "\n")] = 0;
    const char *wd = getenv("WAYLAND_DISPLAY");
    if (!mid[0] || !wd || !*wd) return false;
    const char *cfg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    char path[4096];
    if (cfg && *cfg) snprintf(path, sizeof path, "%s/ibus/bus/%s-unix-%s", cfg, mid, wd);
    else snprintf(path, sizeof path, "%s/.config/ibus/bus/%s-unix-%s", home ? home : "", mid, wd);
    f = fopen(path, "r");
    if (!f) return false;
    char line[1024];
    bool ok = false;
    while (!ok && fgets(line, sizeof line, f))
        if (!strncmp(line, "IBUS_ADDRESS=", 13)) {
            line[strcspn(line, "\n")] = 0;
            snprintf(out, n, "%s", line + 13);
            ok = out[0] != 0;
        }
    fclose(f);
    return ok;
}

static void disconnect(void)
{
    if (iw.fd_src) wl_event_source_remove(iw.fd_src);
    iw.fd_src = NULL;
    if (iw.bus) sd_bus_flush_close_unref(iw.bus);
    iw.bus = NULL;
    iw.known = false;
    if (iw.timer) wl_event_source_timer_update(iw.timer, 2000);   /* look for it again */
}

/* Every message comes here first: the panel's calls are read, and every
 * call not to us is taken here, so sd-bus never answers it. */
static int on_message(sd_bus_message *m, void *data, sd_bus_error *err)
{
    (void)data; (void)err;
    uint8_t type = 0;
    sd_bus_message_get_type(m, &type);
    if (type != SD_BUS_MESSAGE_METHOD_CALL) return 0;
    const char *ifc = sd_bus_message_get_interface(m), *member = sd_bus_message_get_member(m);
    if (ifc && member && !strcmp(ifc, "org.freedesktop.IBus.Panel")) {
        bool rel = !strcmp(member, "SetCursorLocationRelative");
        int32_t x, y, w, h;
        if ((rel || !strcmp(member, "SetCursorLocation")) && sd_bus_message_read(m, "iiii", &x, &y, &w, &h) >= 0) {
            bool same = iw.known && iw.relative == rel && iw.x == x && iw.y == y && iw.w == w && iw.h == h;
            iw.x = x; iw.y = y; iw.w = w; iw.h = h;
            iw.relative = rel;
            iw.known = true;
            if (!same) {
                if (iw.debug) fprintf(stderr, "osd-compositor: %.1f IBus: the text at %d,%d %dx%d%s\n", comp_uptime(), x, y, w, h, rel ? " (in its window)" : "");
                comp_im_text_moved();
            }
        }
    }
    const char *dest = sd_bus_message_get_destination(m), *me = NULL;
    sd_bus_get_unique_name(iw.bus, &me);
    return dest && me && !strcmp(dest, me) ? 0 : 1;
}

static int on_bus(int fd, uint32_t mask, void *data)
{
    (void)fd; (void)data;
    if (!iw.bus) return 0;
    if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) { disconnect(); return 0; }
    int r;
    while ((r = sd_bus_process(iw.bus, NULL)) > 0) {}
    if (r < 0) disconnect();
    return 0;
}

static bool try_connect(void)
{
    char addr[1024];
    if (!address(addr, sizeof addr)) return false;
    if (sd_bus_new(&iw.bus) < 0) return false;
    sd_bus_set_address(iw.bus, addr);
    sd_bus_set_bus_client(iw.bus, true);
    int r = sd_bus_start(iw.bus);
    if (r < 0) {
        if (iw.debug && r != iw.last_err) fprintf(stderr, "osd-compositor: %.1f IBus: not reached (%s)\n", comp_uptime(), strerror(-r));
        iw.last_err = r;
        sd_bus_unref(iw.bus);
        iw.bus = NULL;
        return false;
    }
    sd_bus_set_method_call_timeout(iw.bus, 500000);
    sd_bus_add_filter(iw.bus, NULL, on_message, NULL);
    static const char *const rules[] = {
        "eavesdrop=true,type='method_call',interface='org.freedesktop.IBus.Panel',member='SetCursorLocation'",
        "eavesdrop=true,type='method_call',interface='org.freedesktop.IBus.Panel',member='SetCursorLocationRelative'",
    };
    for (size_t i = 0; i < sizeof rules / sizeof *rules; i++)
        if ((r = sd_bus_call_method(iw.bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "AddMatch",
                                    NULL, NULL, "s", rules[i])) < 0) {
            if (iw.debug) fprintf(stderr, "osd-compositor: %.1f IBus: cannot watch it (%s)\n", comp_uptime(), strerror(-r));
            sd_bus_flush_close_unref(iw.bus);
            iw.bus = NULL;
            return false;
        }
    iw.fd_src = wl_event_loop_add_fd(server.loop, sd_bus_get_fd(iw.bus), WL_EVENT_READABLE, on_bus, NULL);
    fprintf(stderr, "osd-compositor: %.1f IBus: watching where the text is\n", comp_uptime());
    iw.last_err = 0;
    return true;
}

static int on_timer(void *data)
{
    (void)data;
    if (!iw.bus && !try_connect()) wl_event_source_timer_update(iw.timer, 2000);
    return 0;
}

void imwatch_start(void)
{
    iw.debug = getenv("OSD_DEBUG_IM") != NULL || getenv("OSD_COMP_SCRIPT") != NULL;
    iw.timer = wl_event_loop_add_timer(server.loop, on_timer, NULL);
    wl_event_source_timer_update(iw.timer, 500);
}

bool imwatch_logging(void) { return iw.debug; }

/* The text's rectangle on the screen (layout coordinates), the relative
 * one from the window that has the keyboard (the program composing):
 * false where IBus has given none. */
bool imwatch_text(struct wlr_box *out)
{
    if (!iw.known) return false;
    int ox = 0, oy = 0;
    if (iw.relative) {
        struct toplevel *k = comp_keyboard_window();
        if (!k || !k->client) return false;
        wlr_scene_node_coords(&k->client->node, &ox, &oy);
    }
    *out = (struct wlr_box){ ox + iw.x, oy + iw.y, iw.w > 0 ? iw.w : 1, iw.h > 0 ? iw.h : 1 };
    return true;
}
