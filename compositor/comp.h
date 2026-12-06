/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* osd-compositor's shared structures (osd-compositor.c: the core;
 * desktop.c: the link to Objectspace's desktop process). */
#ifndef OSD_COMP_H
#define OSD_COMP_H

#include <stdbool.h>
#include <stdint.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/xwayland.h>

#include "ui.h"

enum mode { MODE_PASS, MODE_MOVE, MODE_RESIZE, MODE_BUTTON };
/* palette: the Launcher, above; panel: TheBar, along an edge,
 * taken from the usable screen area (v0.2-design 8) */
enum kind { KIND_NORMAL, KIND_DESKTOP, KIND_PALETTE, KIND_PANEL, KIND_NOTICE, KIND_IM };   /* KIND_IM: IBus's candidate window (0.10) */

struct server {
    struct wl_display *display;
    struct wl_event_loop *loop;
    struct wlr_backend *backend;
    struct wlr_session *session;      /* on a console (the Objectspace session): screens and input devices */
    struct wlr_renderer *renderer;
    struct wlr_allocator *allocator;
    struct wlr_scene *scene;
    struct wlr_scene_output_layout *scene_layout;
    struct wlr_scene_tree *layer_desktop, *layer_normal, *layer_palette, *layer_fullscreen;
    struct wlr_scene_rect *background;   /* under everything: a colour until Objectspace's desktop is there */
    struct wlr_output_layout *output_layout;
    struct wl_list outputs;
    struct wl_listener new_output;

    struct wlr_xdg_shell *xdg_shell;
    struct wl_listener new_toplevel, new_popup;
    struct wl_list toplevels;   /* front (focused) first */
    struct wlr_xdg_decoration_manager_v1 *deco_mgr;
    struct wl_listener new_decoration;

    struct wlr_cursor *cursor;
    struct wlr_xcursor_manager *cursor_mgr;
    struct wlr_cursor_shape_manager_v1 *shape_mgr;
    struct wl_listener request_shape;
    struct wl_listener cursor_motion, cursor_motion_absolute, cursor_button, cursor_axis, cursor_frame;
    const char *cursor_image;

    struct wlr_seat *seat;
    struct wl_listener new_input, request_cursor, request_set_selection, request_set_primary;
    struct wl_listener request_start_drag, start_drag, drag_destroy;
    struct wlr_scene_tree *layer_drag;   /* a dragged object's icon, above all windows */
    struct wlr_scene_tree *layer_popup;  /* windows' menus, above every window (the desktop's too) */
    struct wlr_scene_tree *drag_icon;
    struct wl_list keyboards;

    enum mode mode;
    struct toplevel *grabbed;
    double grab_x, grab_y;
    struct wlr_box grab_box;
    uint32_t resize_edges;
    double last_click_ms;
    double press_x, press_y;          /* where a move began */
    struct toplevel *last_click_on;

    struct wlr_keyboard *script_kb;   /* the script's own keyboard state (xkb) */
    struct wlr_xdg_activation_v1 *activation;
    struct wlr_compositor *compositor;
    struct wlr_xwayland *xwayland;    /* X11 programs (lazily started) */
    struct wl_listener new_xsurface, xwayland_ready;
    struct wl_listener request_activate;
    bool focus_window_list;           /* Ctrl+Esc: the Window List takes the keyboard when it shows */
    bool panel_top;                   /* TheBar along the top edge (else the bottom) */
    int panel_h;                      /* its height as placed (0: none shown) */
};

struct output {
    struct wl_list link;
    struct server *server;
    struct wlr_output *wlr_output;
    struct wl_listener frame, request_state, destroy;
    double last_frame_ms;               /* when the last frame was shown */
    struct wl_event_source *pace;       /* a frame that came too soon waits for it */
    struct wlr_scene_output *scene_out; /* its part of the scene (NULL: off) */
};

struct toplevel {
    struct wl_list link;
    struct server *server;
    struct wlr_xdg_toplevel *xdg;     /* a Wayland window, or */
    struct wlr_xwayland_surface *xw;  /* an X11 one (xdg NULL) */
    struct wlr_scene_tree *tree;      /* the whole window, at its position */
    struct wlr_scene_tree *client;    /* the program's surfaces, inside the frame */
    struct wlr_scene_buffer *frame;   /* Objectspace's frame (server side), or disabled */
    struct wlr_xdg_toplevel_decoration_v1 *deco;
    bool ssd;                         /* our frame */
    bool mapped, minimized, maximized, activated;
    bool fullscreen;                  /* the whole screen, no frame, above the rest while active */
    struct wlr_box fs_restore;        /* the window box before it */
    enum kind kind;
    struct wlr_box restore;           /* the frame box before maximizing */
    unsigned id;                      /* for the desktop's Window List */
    char *sent;
    int rep_w, rep_h;          /* the size last told to the desktop */                       /* the last window line sent for it */
    bool listed;                      /* in the desktop's Window List */
    ui_hit hover, pressed;
    int fw, fh;                       /* the frame drawn, its size */
    int pal_w, pal_h;                 /* a palette's size last placed (the Launcher) */
    char *icon_png;                   /* (0.9) its app's icon on its frame, and the PNG it came from */
    cairo_surface_t *icon;
    struct wl_listener map, unmap, commit, destroy, request_move, request_resize, request_maximize,
        request_minimize, request_fullscreen, set_title, set_app_id;
    struct wl_listener deco_request_mode, deco_destroy;
    struct wl_listener associate, dissociate, request_configure, request_activate, set_decorations;   /* X11 */
    int input_src;                    /* (0.10) its input source + 1, kept while it lost the focus (0: none yet: the first) */
};

struct keyboard {
    struct wl_list link;
    struct server *server;
    struct wlr_keyboard *wlr_keyboard;
    struct wl_listener modifiers, key, destroy;
    bool remote;   /* (0.10) a VNC viewer's (wayvnc's): its own keymap, kept */
};

/* What a scene node belongs to (node->data). */
struct tag { int type; struct toplevel *t; };   /* type 1: a frame */

extern struct server server;
extern bool comp_debug;
double comp_uptime(void);   /* seconds since the start, for the log */
#define DBG(...) do { if (comp_debug) { fprintf(stderr, "osd-compositor: %.3f ", comp_uptime()); fprintf(stderr, __VA_ARGS__); } } while (0)

/* osd-compositor.c: a window, Wayland or X11 */
const char *view_title(struct toplevel *t);
const char *view_app(struct toplevel *t);
struct wl_client *view_client(struct toplevel *t);
struct wlr_box view_geo(struct toplevel *t);       /* the program's own size (and its shadow's offset) */
void comp_focus(struct toplevel *t);
void comp_cursor_theme(const char *name);   /* the pointers' theme ("": the system's) */
void comp_minimize(struct toplevel *t, bool on);
void comp_maximize(struct toplevel *t, bool on);
void comp_close(struct toplevel *t);
void comp_redraw_frames(void);
/* The PNG of an app's icon ("" while there is none, or it is being made;
 * the frames are drawn again once it is). */
const char *comp_app_icon(const char *app);
void comp_set_menu_font(ui_font f);   /* its system menu's (the Font Palette's menu font) */
double comp_scale_at(double x, double y);   /* the scale of the screen there */
void comp_panel_edge(bool top);
/* The desktop's next window with this app ID (and title, if one is
 * given) maps at (x, y) (its frame), not centred: a window reopened at
 * login, where it was. */
void comp_place_next(const char *app, const char *title, int x, int y);
/* A window's frame position and client size. */
struct wlr_box comp_window_geometry(struct toplevel *t);   /* the desktop says where TheBar goes */
struct wlr_output *comp_primary(void);   /* the primary screen (GNOME's, else the first) */
struct wlr_box comp_primary_box(void);    /* ... its box in the layout */
void desktop_send(const char *line);       /* desktop.c: a line for the desktop */
/* xscale.c: X11 programs at the screens' scale (sharp) */
extern double comp_xscale;               /* the scale X11 programs draw at (1: none) */
void xscale_init(void);
void xscale_update(void);                /* the screens or their scales changed */
void xscale_set_enabled(bool on);
void xscale_ready(void);                 /* XWayland is up */
void comp_x11_rescaled_from(double old);  /* osd-compositor.c: X11 windows placed again at the new scale */
void desktop_screens(const char *line);   /* desktop.c: the S line (where the screens are), when it changed */
void comp_screens_changed(void);   /* sizes changed: the desktop, Launcher, lock screen fit again */   /* the scheme or font changed */
void comp_before_lock(void);     /* nothing has the keyboard or the pointer */
void comp_after_unlock(void);

/* lock.c: the lock screen */
/* keymap.c: GNOME's keyboard layouts, followed while the session runs */
void keymap_init(void);
void keymap_fini(void);
struct xkb_keymap *keymap_new(void);
void keymap_cycle(int dir);      /* Super+Space: the next layout (-1: the previous) */
void keymap_select(int i);       /* the desktop's keyboard part: input source i */
void keymap_report(void);        /* the current source to the desktop (I line) */
void share_init(void);   /* (0.10) sharing the session by VNC: wayvnc (share.c) */
void share_start(const char *conf, bool view_only, const char *output);
void share_stop(void);
bool share_running(void);
bool share_global_visible(const struct wl_client *client, const struct wl_global *g);
bool xscale_global_visible(const struct wl_client *client, const struct wl_global *g);
void comp_add_remote_input(struct wlr_input_device *dev);   /* wayvnc's keyboard or pointer */
void imwatch_start(void);                 /* (0.10) where the text is, for IBus's candidate window */
bool imwatch_text(struct wlr_box *out);   /* the text's rectangle on the screen; false: none known */
bool imwatch_logging(void);               /* (OSD_DEBUG_IM, and the tests) */
void comp_im_text_moved(void);            /* the text moved: IBus's candidate window follows */
void comp_im_mode(const char *sym, const char *label, bool changed);   /* (0.12) the engine's own mode ("" none): TheBar, the tag at the text; changed: by the engine (UpdateProperty), not told as it is (RegisterProperties) */
void comp_im_mode_tag(bool on);           /* (0.12) the tag at the text when the mode changes (the System's Keyboard page) */
struct toplevel *comp_keyboard_window(void);   /* the window that has the keyboard, or NULL */
void keymap_per_window(bool on); /* (0.10) each window its own input source (GNOME's per-window) */
void keymap_focus(struct toplevel *to);   /* the keyboard moves to it: the last one's source kept, its own back */
void keymap_forget(struct toplevel *t);  /* (it is gone) */

/* idle.c: screens off and the lock after idle time, idle inhibitors, logind */
void idle_init(void);
void idle_fini(void);
bool idle_activity(void);        /* input came; true if it woke the screens (then not passed on) */

bool lock_screen(void);          /* false: it cannot lock (no PAM) */
bool lock_active(void);
void lock_key(uint32_t sym, const char *utf8);
void lock_layout(void);          /* the screens changed */
struct toplevel *comp_toplevel_of(struct wlr_surface *s);

/* Start a program (sh -c COMMAND, or argv) apart from the compositor: a
 * double fork, so it is never the compositor's child (no zombies, and
 * SIGCHLD stays as it is: XWayland, which wlroots starts, needs it).
 * prepare runs in the program's process before it starts (or NULL).
 * Returns false if it could not be started. */
bool comp_spawn(char *const argv[], void (*prepare)(void *), void *arg);

/* desktop.c: Objectspace's desktop process, started and followed as the GNOME
 * extension does (the same lines on its standard input and output). */
void desktop_start(const char *command);
bool desktop_is(struct wl_client *c);               /* the desktop process's connection */
void desktop_window(struct toplevel *t, const char *change);   /* "add", "change", "remove" */
void desktop_event(struct toplevel *t, const char *name);     /* window.open, .close, ... */
bool desktop_key(const char *what);                 /* "window-list" (Ctrl+Esc) */
void desktop_input_source(int index, int count, bool ibus, const char *name);   /* I line */
void desktop_input_mode(const char *sym, const char *label);   /* J line (0.12) */
void desktop_stop(void);

#endif
