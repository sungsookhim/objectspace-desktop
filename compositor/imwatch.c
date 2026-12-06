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
 * (0.12) It hears the engine's properties too (RegisterProperties,
 * UpdateProperty): an engine's own mode, its "InputMode" property's
 * symbol (ibus-hangul: 한 or EN), for TheBar and the tag at the text.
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

#include "../gui/ibus_address.h"
#include "comp.h"

static struct {
    sd_bus *bus;
    struct wl_event_source *fd_src, *timer;
    int x, y, w, h;
    bool relative, known;
    bool debug;
    int last_err;           /* (logged once) */
} iw;

static void disconnect(void)
{
    if (iw.fd_src) wl_event_source_remove(iw.fd_src);
    iw.fd_src = NULL;
    if (iw.bus) sd_bus_flush_close_unref(iw.bus);
    iw.bus = NULL;
    iw.known = false;
    if (iw.timer) wl_event_source_timer_update(iw.timer, 2000);   /* look for it again */
}

/* An IBusText (in a variant, read at it): its text. */
static bool read_ibus_text(sd_bus_message *m, char *out, size_t n)
{
    const char *t = NULL;
    out[0] = 0;
    if (sd_bus_message_enter_container(m, 'v', "(sa{sv}sv)") <= 0) return false;
    bool ok = sd_bus_message_enter_container(m, 'r', "sa{sv}sv") > 0
              && sd_bus_message_skip(m, "sa{sv}") >= 0 && sd_bus_message_read(m, "s", &t) >= 0
              && sd_bus_message_skip(m, "v") >= 0 && sd_bus_message_exit_container(m) >= 0;
    if (ok && t) snprintf(out, n, "%s", t);
    return sd_bus_message_exit_container(m) >= 0 && ok;
}

/* An IBusProperty (in a variant, read at it): its key, label and symbol. */
static bool read_ibus_prop(sd_bus_message *m, char *key, size_t kn, char *label, size_t ln, char *sym, size_t sn)
{
    const char *k = NULL;
    if (sd_bus_message_enter_container(m, 'v', "(sa{sv}suvsvbbuvv)") <= 0) return false;
    bool ok = sd_bus_message_enter_container(m, 'r', "sa{sv}suvsvbbuvv") > 0
              && sd_bus_message_skip(m, "sa{sv}") >= 0 && sd_bus_message_read(m, "s", &k) >= 0
              && sd_bus_message_skip(m, "u") >= 0 && read_ibus_text(m, label, ln)
              && sd_bus_message_skip(m, "svbbuv") >= 0 && read_ibus_text(m, sym, sn)
              && sd_bus_message_exit_container(m) >= 0;
    snprintf(key, kn, "%s", ok && k ? k : "");
    return sd_bus_message_exit_container(m) >= 0 && ok;
}

/* The engine's mode: its InputMode property's symbol and label ("" none). */
static void properties_heard(sd_bus_message *m, bool all)
{
    char key[64], label[128], sym[32];
    if (!all) {   /* UpdateProperty: one */
        if (read_ibus_prop(m, key, sizeof key, label, sizeof label, sym, sizeof sym) && !strcmp(key, "InputMode"))
            comp_im_mode(sym, label, true);
        return;
    }
    /* RegisterProperties: the engine's list (a new engine, or another input context) */
    bool found = false;
    if (sd_bus_message_enter_container(m, 'v', "(sa{sv}av)") > 0 && sd_bus_message_enter_container(m, 'r', "sa{sv}av") > 0
        && sd_bus_message_skip(m, "sa{sv}") >= 0 && sd_bus_message_enter_container(m, 'a', "v") > 0) {
        while (!found && read_ibus_prop(m, key, sizeof key, label, sizeof label, sym, sizeof sym))
            if (!strcmp(key, "InputMode")) found = true;
    }
    if (found) comp_im_mode(sym, label, false);
    else comp_im_mode("", "", false);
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
    if (ifc && member && !strcmp(ifc, "org.freedesktop.IBus.Panel")
        && (!strcmp(member, "RegisterProperties") || !strcmp(member, "UpdateProperty"))) {
        properties_heard(m, member[0] == 'R');
    } else if (ifc && member && !strcmp(ifc, "org.freedesktop.IBus.Panel")) {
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
    if (!ibus_address(addr, sizeof addr)) {
        if (iw.debug && iw.last_err != 1) fprintf(stderr, "osd-compositor: %.1f IBus: no address (for %s, in %s)\n", comp_uptime(),
                                                  getenv("WAYLAND_DISPLAY") ? getenv("WAYLAND_DISPLAY") : "no display",
                                                  getenv("XDG_CONFIG_HOME") ? getenv("XDG_CONFIG_HOME") : "~/.config");
        iw.last_err = 1;
        return false;
    }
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
        "eavesdrop=true,type='method_call',interface='org.freedesktop.IBus.Panel',member='RegisterProperties'",
        "eavesdrop=true,type='method_call',interface='org.freedesktop.IBus.Panel',member='UpdateProperty'",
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
