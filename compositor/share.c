/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Sharing the session by VNC (0.10): wayvnc (a VNC server for wlroots
 * compositors) started and stopped by the compositor, as the System
 * Setup's Remote Desktop object asks (the desktop's "vnc" command).
 *
 * What wayvnc needs, and only wayvnc gets: the screen's pixels
 * (wlr-screencopy), and a keyboard and a pointer of its own for the
 * viewer's input (virtual-keyboard, virtual-pointer). Those globals are
 * hidden from every other program (the display's global filter,
 * xscale.c's, asks share_global_visible): another program could see the
 * screen or type into it. wayvnc is known by its connection, not its name
 * or process: the compositor makes the connection (a socket pair, one end
 * its Wayland client, the other given to wayvnc as WAYLAND_SOCKET).
 *
 * To the desktop: "V TAB running TAB CONTROL-SOCKET", "V TAB stopped",
 * "V TAB failed TAB WHY".
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wlr/types/wlr_screencopy_v1.h>
#include <wlr/types/wlr_virtual_keyboard_v1.h>
#include <wlr/types/wlr_virtual_pointer_v1.h>

#include "comp.h"

static struct {
    struct wl_global *copy, *vkbd, *vptr;
    struct wl_listener new_kbd, new_ptr, client_gone, kbd_gone, ptr_gone;
    struct wl_client *client;      /* wayvnc's connection */
    pid_t pid;
    struct wl_event_source *reap;  /* waiting for wayvnc to end */
    char sock[512];                /* its control socket */
    bool stopping;
} vs;

bool share_global_visible(const struct wl_client *client, const struct wl_global *g)
{
    if (!g || (g != vs.copy && g != vs.vkbd && g != vs.vptr)) return true;
    return vs.client && client == vs.client;
}

static void on_new_kbd(struct wl_listener *l, void *data)
{
    (void)l;
    struct wlr_virtual_keyboard_v1 *k = data;
    if (wl_resource_get_client(k->resource) != vs.client) return;   /* (none other can bind it) */
    comp_add_remote_input(&k->keyboard.base);
}

static void on_new_ptr(struct wl_listener *l, void *data)
{
    (void)l;
    struct wlr_virtual_pointer_v1_new_pointer_event *e = data;
    comp_add_remote_input(&e->new_pointer->pointer.base);
}

/* The managers go with the display: our listeners off them first (wlroots asserts it). */
static void on_kbd_manager_gone(struct wl_listener *l, void *data)
{
    (void)l; (void)data;
    wl_list_remove(&vs.new_kbd.link);
    wl_list_remove(&vs.kbd_gone.link);
}

static void on_ptr_manager_gone(struct wl_listener *l, void *data)
{
    (void)l; (void)data;
    wl_list_remove(&vs.new_ptr.link);
    wl_list_remove(&vs.ptr_gone.link);
}

/* The display's global filter: wayvnc's globals for wayvnc alone, and
 * XWayland's xdg-output for XWayland alone (xscale.c). */
static bool filter(const struct wl_client *client, const struct wl_global *g, void *data)
{
    (void)data;
    return share_global_visible(client, g) && xscale_global_visible(client, g);
}

void share_init(void)
{
    wl_display_set_global_filter(server.display, filter, NULL);
    struct wlr_screencopy_manager_v1 *sc = wlr_screencopy_manager_v1_create(server.display);
    struct wlr_virtual_keyboard_manager_v1 *vk = wlr_virtual_keyboard_manager_v1_create(server.display);
    struct wlr_virtual_pointer_manager_v1 *vp = wlr_virtual_pointer_manager_v1_create(server.display);
    vs.copy = sc ? sc->global : NULL;
    vs.vkbd = vk ? vk->global : NULL;
    vs.vptr = vp ? vp->global : NULL;
    if (vk) {
        vs.new_kbd.notify = on_new_kbd;
        wl_signal_add(&vk->events.new_virtual_keyboard, &vs.new_kbd);
        vs.kbd_gone.notify = on_kbd_manager_gone;
        wl_signal_add(&vk->events.destroy, &vs.kbd_gone);
    }
    if (vp) {
        vs.new_ptr.notify = on_new_ptr;
        wl_signal_add(&vp->events.new_virtual_pointer, &vs.new_ptr);
        vs.ptr_gone.notify = on_ptr_manager_gone;
        wl_signal_add(&vp->events.destroy, &vs.ptr_gone);
    }
}

/* wayvnc ended (or is ending): its process collected. */
static int reap(void *data)
{
    (void)data;
    if (vs.pid <= 0) return 0;
    int st = 0;
    pid_t r = waitpid(vs.pid, &st, WNOHANG);
    if (r == 0) { wl_event_source_timer_update(vs.reap, 200); return 0; }
    char line[256];
    if (vs.stopping || (r > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0) || (r > 0 && WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM))
        snprintf(line, sizeof line, "V\tstopped\n");
    else if (r > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 127)
        snprintf(line, sizeof line, "V\tfailed\twayvnc is not installed\n");
    else if (r > 0 && WIFEXITED(st))
        snprintf(line, sizeof line, "V\tfailed\twayvnc ended (%d)\n", WEXITSTATUS(st));
    else snprintf(line, sizeof line, "V\tfailed\twayvnc ended\n");
    fprintf(stderr, "osd-compositor: %.1f sharing: %s", comp_uptime(), line + 2);
    desktop_send(line);
    vs.pid = 0;
    vs.stopping = false;
    return 0;
}

static void on_client_gone(struct wl_listener *l, void *data)
{
    (void)l; (void)data;
    wl_list_remove(&vs.client_gone.link);
    vs.client = NULL;
    if (vs.pid > 0) wl_event_source_timer_update(vs.reap, 100);
}

bool share_running(void) { return vs.pid > 0; }

void share_stop(void)
{
    if (vs.pid <= 0) return;
    vs.stopping = true;
    kill(vs.pid, SIGTERM);
    if (vs.client) wl_client_destroy(vs.client);   /* (its input devices go with it) */
    wl_event_source_timer_update(vs.reap, 100);
}

/* wayvnc with its configuration file (the address, the port, the
 * password, the keys: written by the desktop), view only or not, on the
 * screen named ("" the first). */
void share_start(const char *conf, bool view_only, const char *output)
{
    if (!vs.reap) vs.reap = wl_event_loop_add_timer(server.loop, reap, NULL);
    if (vs.pid > 0) {   /* started again (another port, view only...): the old one gone first, quietly - */
        share_stop();     /* not "stopped" to the desktop, which would remove the new one's configuration */
        waitpid(vs.pid, NULL, 0);
        vs.pid = 0;
        vs.stopping = false;
        wl_event_source_timer_update(vs.reap, 0);
    }
    const char *rt = getenv("XDG_RUNTIME_DIR");
    snprintf(vs.sock, sizeof vs.sock, "%s/osd-wayvnc-%d.sock", rt && *rt ? rt : "/tmp", (int)getpid());
    unlink(vs.sock);
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) < 0) {
        desktop_send("V\tfailed\tno socket\n");
        return;
    }
    vs.client = wl_client_create(server.display, sv[0]);
    if (!vs.client) { close(sv[0]); close(sv[1]); desktop_send("V\tfailed\tno connection\n"); return; }
    vs.client_gone.notify = on_client_gone;
    wl_client_add_destroy_listener(vs.client, &vs.client_gone);
    pid_t pid = fork();
    if (pid < 0) {
        close(sv[1]);
        wl_client_destroy(vs.client);
        desktop_send("V\tfailed\tno process\n");
        return;
    }
    if (pid == 0) {
        int fd = dup(sv[1]);   /* (without CLOEXEC: wayvnc's) */
        char num[16];
        snprintf(num, sizeof num, "%d", fd);
        setenv("WAYLAND_SOCKET", num, 1);
        setsid();
        char *argv[16];
        int n = 0;
        argv[n++] = "wayvnc";
        argv[n++] = "-C";
        argv[n++] = (char *)conf;
        argv[n++] = "-S";
        argv[n++] = vs.sock;
        argv[n++] = "-R";   /* (the screen is not resized to the viewer's) */
        if (view_only) argv[n++] = "-d";
        if (output && *output) { argv[n++] = "-o"; argv[n++] = (char *)output; }
        argv[n] = NULL;
        execvp(argv[0], argv);
        _exit(127);
    }
    close(sv[1]);
    vs.pid = pid;
    vs.stopping = false;
    char line[700];
    snprintf(line, sizeof line, "V\trunning\t%s\n", vs.sock);
    fprintf(stderr, "osd-compositor: %.1f sharing: wayvnc started%s%s%s\n", comp_uptime(), view_only ? " (view only)" : "",
            output && *output ? " on " : "", output && *output ? output : "");
    desktop_send(line);
}
