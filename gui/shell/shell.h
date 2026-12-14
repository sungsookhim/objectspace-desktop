/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* The Objectspace GUI's shell (osd-shell): what its files share - the folder
 * windows' state and every function and variable used across them.
 * Split from osd-shell.c (refactor R1); see each file's top for its part. */
#ifndef SHELL_H
#define SHELL_H


#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "layout.h"
#include "wallpaper.h"
#include "events.h"
#include "winlist.h"
#include "appicons.h"
#include "thebar.h"
#include "notify.h"
#include "messages.h"
#include "findwin.h"
#include "mime.h"
#include "icons.h"
#include "filepick.h"
#include "apppick.h"
#include "fontpal.h"
#include "colorpal.h"
#include "tooltip.h"
#include "session.h"
#include "iconpick.h"
#include "launcher.h"
#include "trays.h"
#include "thumbs.h"
#include "gnome.h"
#include "sound.h"
#include "svc.h"
#include "ui.h"
#include "osd_menu_ids.h"

#define PAGE 256
#define STATUS_H status_h()

enum { P_NONE, P_NAMES, P_DETAILED };

struct row { char *name, *title; ui_kind kind; int64_t size, mtime; bool shadow, in_use, link, tpl; char *target, *icon,
             *icon_open;   /* its own open icon (shown while it is open), or NULL */
             bool open_hatch;   /* hatched while open, over the open icon too */
             float cellh;   /* its icon's cell with the whole title (0: not measured yet) */
             float cellw;   /* ... its width in the free layout (measured with cellh) */
             float freeh, freeh2;   /* (0.12) ... its height in the free layout: the whole title, two lines at most */
             char *noext;   /* its title without the extension (Show file extensions off), made when shown */
             bool shredder; /* (0.10) a Shredder, or a shadow of one: drops on it are deleted for good */ };
struct page { int state; bool requested; struct row rows[PAGE]; };

/* A folder's contents as read from the service, a page at a time. */
/* A content event, kept until the batch it came in is applied. */
struct change { char kind; char *name, *to, *type; uint64_t version; int64_t index; };

struct model {
    struct page **pages;
    size_t npages, total;
    uint64_t version;        /* the service's listing version these rows match (0: unknown) */
    bool complete, growing;
    bool heights_dirty;      /* a title changed: whole-title rows may be taller or shorter */
    int pending;             /* detail pages still awaited before a swap */
};

struct folder {
    struct folder *next;
    long id;                 /* replies find their window by ID: it may have closed */
    ui_surface *win;
    ui_container *cont;
    char path[PATH_MAX];
    char title[256];
    struct model m;          /* on screen */
    struct model *sh;        /* being re-read after a change, swapped in when ready */
    unsigned gen, sgen;      /* replies for an older model are dropped */
    bool reload_again;       /* a change came during the re-read */
    int64_t sub;             /* event subscription */
    bool closing;
    bool desktop;            /* the desktop: frameless, full screen, on the wallpaper; never closes */
    size_t vis_first, vis_last;
    struct tnode *troot;     /* tree view */
    struct tnode **tvis;     /* its visible rows */
    size_t ntvis, captvis;
    unsigned tgen;           /* replies for a freed tree are dropped */
    char pending_open[PATH_MAX];   /* the program asked about, if any */
    char rename_new[NAME_MAX + 64];  /* a new object made here: edit its name once it is listed */
    struct change *changes;          /* content events not yet applied (applied together, next turn) */
    size_t nchanges, capchanges;
    bool changes_posted;
    ui_view pending_view;          /* how to open a folder the service names */
    icon_layout *lay;        /* icon view: where each icon is */
    bool lay_started;        /* its grid width is set */
    double want_scroll;      /* where it was scrolled when last closed (0: the top) */
    double open_w, open_h;   /* its size when opened (kept for a maximized one) */
    bool arranged_by_name;   /* the first, unstored arrangement was done */
    int sort_pending;        /* a Sort waiting for every row's details: its key + 1 */
    char **spot_new;         /* new objects whose spots are to be stored (store_spots) */
    size_t nspot_new;
    char error[256];
    /* its Background page (v0.3-design 3), followed by a subscription to
     * the folder object itself */
    int64_t bg_sub;
    char bg_image[PATH_MAX], bg_color[16], bg_img_path[PATH_MAX];
    char title_color[16];    /* its icons' titles' colour ("": the scheme's) */
    char title_bar_color[16];   /* its active title bar's ("": the scheme's) */
    bool work_area, wa_opened;  /* (0.4 step 9) a work area; its group asked back once */
    int wa_state;               /* its window as the compositor last said: 0 not yet, 1 shown, 2 minimized */
    char wa_group[PATH_MAX];    /* the work area it was opened from ("" none): minimized, restored, closed with it */
    int bg_mode;
    bool bg_gnome;
    bool whole_titles;       /* the Icon view page: titles whole (OS/2's) or on two lines */
    int free_layout;         /* the Icon view page's Layout: 1 free (OS/2's), 0 grid; -1 not read yet */
    bool show_hidden;        /* its View page (all folders' by default: class:OsdFolder) */
    bool show_ext;
    bool lock_all;           /* ... Lock positions of all icons */
    char icon_font[128];     /* its own icon font (the Font Palette's), "" the System's */
    char icon_theme[128];    /* its icons' theme (its own, or all folders') */
    int icon_size;           /* its icon set (ui_icon_size; its own, or all folders') */
    char title_font[128];    /* its title bar's, "" all title bars' */
    ui_font font;            /* the one its titles are drawn in */
    cairo_surface_t *bg_img;     /* the picture, decoded */
    /* its details view (v0.3-design 4): the sort (choice 0 none, 1 name,
     * 2 type, 3 size, 4 last write; -1 not read yet) and columns */
    int sort_choice;
    bool sort_desc;
    unsigned cols;
    double col_w[6];
    /* its search field (v0.3-design 6): shown with Ctrl+F, filters its own
     * listing as typed */
    bool find_on, find_focus;
    ui_entry *find_entry;
    char filter[128];
    bool find_x_down;
    int find_place;          /* its View page's Search field: 0 top, 1 bottom, 2 floating */
    bool menubar_on;         /* its View page's Menu bar (0.6 step 3, menubar.c) */
    bool menubar_temp;       /* shown for a moment (Alt, F10) */
    int menubar_open;        /* the bar's menu open (-1: none) */
    int menubar_last;        /* the one opened last (Left and Right in it: its neighbours) */
    int menubar_kbd;         /* the title the keyboard is on (Alt, F10; -1: none) */
    /* The Column view (0.6 step 4, columns.c): the window's own list is
     * the first column (its container in UI_VIEW_LIST); the next ones
     * are panes, folders with no window of their own, drawn in it. */
    struct folder *col_owner;     /* a pane: the window it is a column of (NULL: none) */
    struct folder *panes[16];     /* the window's: its panes, columns 1.. */
    int ncols, col_focus;         /* how many; the column with the keyboard (0: its own list) */
    char col_file[PATH_MAX];      /* a file chosen in the last column: its details beside it */
    size_t col_file_i;            /* (its row there) */
    ui_rect col_area;             /* where the columns and their path are */
    bool show_pictures;           /* its Icon view page's Show pictures (thumbnails, thumbs.c) */
    bool gallery;                 /* the Gallery view: the Icon view as a strip, one shown big above (gallery.c) */
    ui_rect gal_area;             /* (the big one's) */
    unsigned col_details;         /* its Column view page: the more details shown (CD_* bits, columns.c) */
    int col_first;                /* the first column shown (-1: the last ones, as they open) */
    int col_drag;                 /* the scroll bar's thumb dragged: the first column when it was pressed (-1: no) */
    double col_drag_x;
    char msg_last[256];      /* the desktop's: the message its box last showed */
    bool msg_hidden, msg_sticky;
    int arrange_offered;     /* -1 not known yet; 1: its overlapping icons' Arrange offered once already */
    bool lay_placed_in;      /* its stored positions read (got_layout) */
    bool offer_arrange;      /* its status line offers Arrange now (icons overlapping: positions from 0.2) */   /* the desktop's: its message box gone; staying until clicked (an error) */
    /* benchmark */
    double bench_secs, bench_start, bench_next_jump;
    unsigned bench_seed;
    size_t bench_from;
    size_t frames_seen, verified, verify_failed, verify_diff;
};

struct bg_load { long folder; char path[PATH_MAX]; };

/* Which model and generation a reply belongs to. */
struct pctx { long id; unsigned gen; bool shadow; };
#define NSETUP 13
#define TIMING(f, fmt, ...) do { if ((f)->desktop && getenv("OSD_DEBUG_TIMING")) \
    fprintf(stderr, "timing: %7.0f ms: " fmt "\n", since_start(), ##__VA_ARGS__); } while (0)

/* The re-read model replaces the one on screen, keeping the scroll
 * position, the selection and the cursor (by name). */
/* What the user has in a window (selection, cursor, a name being edited),
 * kept by name across a change of its rows. */
struct keep { char **sel; size_t k; char *cur, *ren; size_t ren_i; };

/* Changes in a batch beyond this are cheaper as one read of the folder. */
#define MAX_FOLLOW 64


/* -------------------------------------------------------------- tree view */

/* The tree view shows folders only, as in OS/2. Each node's subfolders are
 * read when it is first expanded, sorted by name, and kept when it is
 * collapsed. An expanded node is watched for changes. */
struct tnode {
    struct tnode *parent;
    char *name, *path;
    int depth;
    bool expanded, loaded, loading;
    struct tnode **kids;
    size_t nkids;
    char **pending;          /* subfolder names while a read streams in */
    size_t npending, cappending;
    int64_t sub;
};

struct tctx { long folder; unsigned tgen; struct tnode *n; size_t offset; };

struct tsub { long folder; unsigned tgen; struct tnode *n; };

/* A program another user owns: show its command and ask (the service
 * never runs it unconfirmed). */
struct confirm_ctx { long folder; char target[PATH_MAX]; };

/* ------------------------------------------------------------ properties */

/* An object's settings notebook. Replies find it by ID: it may have
 * closed. The title field renames (the service renames files, titles the
 * rest), so the target path can change while it is open. */
struct props {
    struct props *next;
    long id;
    char target[PATH_MAX];
    char title[256];
    int64_t changes;
    ui_notebook *nb;
    size_t want_page;        /* reopened at login: the page it showed */
    char cls[64], cls_title[64];   /* its class (Class... opens all of them) */
    bool makes;                    /* a template making that class (no type menu) */
    bool icon_editing;             /* (0.9) its icon in the Icon Editor: read again when the object changes */
};

/* An icon made from an image (dropped, or chosen in the picker): the
 * object's icon now. */
struct icon_req { long props; char key[64]; };

/* Menus: the service gives the items; the GUI carries out the well-known
 * ones and sends the rest back. */
/* Where a new or dropped object lands (placed at x, y in icon view). */
struct land { long folder; char dest[PATH_MAX]; int64_t x, y; bool place; };

struct menu_ctx {
    long folder; size_t item; double x, y; uint32_t serial;
    char **tpl, **tpl_title;   /* New > (a background menu): the templates' addresses and titles */
    size_t ntpl;
    bool from_bar;             /* opened from the folder's menu bar (Left, Right: its other menus) */
};

/* ---- Drives (v0.2-design 5): their menu's actions, the passphrase */

struct drive_ctx { long folder; char target[PATH_MAX], action[16]; bool reopen; ui_dialog *dlg; };


/* ---------------------------------------------------------- drag and drop */

#define MIME_OSD "application/x-objectspace-objects"
#define MIME_URIS "text/uri-list"

/* What this program is dragging now (for refusing a folder dropped into
 * itself before the data is read). */
struct dragging {
    char **paths;
    bool *tpl;               /* templates: dropping one makes a new object */
    size_t n;
    char src_folder[PATH_MAX];
    char *osd, *uris;        /* the data in both formats */
    double *dx, *dy;         /* each icon's offset from the grab point (icon view) */
    unsigned gen;            /* (this drag, for replies that come after it ends) */
    int shred;               /* (0.10) over a Shredder: 0 not asked, 1 asking, 2 some may go, -1 none may (refused) */
};

/* Jobs started by drops: progress in the target window, decisions asked. */
struct jobtrack {
    struct jobtrack *next;
    int64_t job;
    long folder;
    char kind[8];
    bool asking;
    char dest[PATH_MAX];   /* where the objects go */
    int64_t bytes_total;   /* (0.9) measured before it started (the room check), 0: not known */
};

struct xfer {
    long folder;
    char kind[8], dest[PATH_MAX], from[PATH_MAX];
    char **names;
    int64_t *x, *y;          /* where each lands (if place) */
    bool place;
    size_t n;
    int64_t sel;             /* (the selection, once made: room checked before the job) */
    int64_t need;            /* (0.9) its size, from the room check (0: not known) */
};

enum { DROP_MOVE, DROP_COPY, DROP_SHADOW };

/* Where dropped items land: on the window's own folder's background in icon
 * view, at the drop point (in list coordinates), each keeping its offset in
 * the drag; elsewhere (onto a folder icon, other views) wherever is free. */
struct drop_at { bool place; double lx, ly; };

/* The compositor said "ask" (Alt in GNOME): a menu at the drop point. */
struct ask_ctx { long folder; char dest[PATH_MAX]; char *mime, *data; struct drop_at at; };

struct another {
    long folder;
    char dir[PATH_MAX], cls[32], what[32], name[NAME_MAX + 32], tpl[PATH_MAX];
    ui_dialog *dlg;
};

struct decide_ctx { int64_t job; };

struct del {
    long folder;
    bool permanent;
    char parent[PATH_MAX];   /* the folder the files are in */
    char **names;            /* files and folders there */
    size_t n;
    char **vobjs;            /* central objects ("vobj:ID"): deleted outright */
    size_t nv;
    struct del *next;        /* the same request's files in another folder (a tree's selection) */
};

/* ------------------------------------------------------------------ window */

/* ---- the search field (v0.3-design 6): a row under the title bar, shown
 * with Ctrl+F; what is typed filters the window's own listing (osdd's:
 * names containing it, any case); Esc or x: all again, the row gone. */

#define FIND_H 30
#define OFFER_TEXT "Some icons overlap (placed by an older version):"   /* the Arrange offer's words (a link after them) */

struct rec { char *buf; size_t len, cap; };

/* ---- variables */

extern ui_app *app;
extern struct folder *folders;
extern long next_folder_id;
extern double opt_bench;
extern ui_view opt_view;
extern char folders_font[128];
extern char titles_font[128];
extern char setup_ids[NSETUP][64];
extern char setup_cls[NSETUP][32];
extern ui_dialog *last_dialog;
extern int reloads;
extern struct props *props_open;
extern void (*menu_hook)(struct menu_ctx *m, const ui_menu_item *items, size_t n);
extern char setup_folder[PATH_MAX];
extern struct dragging *cur_drag;
extern struct jobtrack *jobs;
extern ui_dialog *last_dialog;
extern struct another *another_now;
extern bool confirm_delete, confirm_folder_delete, confirm_shred;
/* remote.c (0.10): the Remote Desktop object, sharing the session by VNC */
void remote_setup_begin(void);
void remote_setting(const char *key, const char *val);
void remote_setup_end(void);
void remote_vnc_line(char **f, int k);
void remote_set_password(void);
void remote_quit(void);
void setup_write(const char *cls, const char *key, const char *val);
void props_info_changed(const char *cls);   /* (properties.c) */   /* a settings object's value (setup.c) */
extern bool net_keyring;   /* (netconnect.c: the System's "Remember passwords in the keyring") */
extern bool hatch_open_all;   /* the System's: every open icon hatched behind too */
/* Whether target's Properties notebook is open (its icon hatched). */
bool props_is_open(const char *target);
/* (0.9) An object changed (its icon saved by the Icon Editor): its
 * Properties window, if it started the editor, reads its values again. */
void props_object_changed(const char *path);
extern const ui_container_src folder_src;
extern const ui_surface_ops win_ops;
extern double next_w, next_h;
extern bool restore_windows;
extern char ev_buf[8192];
extern size_t ev_len;

/* ---- functions */

double status_h(void);
struct folder *folder_by_id(long id);
void *as_arg(struct folder *f);
const char *row_shown(struct folder *f, struct row *r);
struct folder *from_arg(void *arg);
void head_clicked(void *ctx, int col);
void cols_resized(void *ctx, const double *w);
void bg_read(struct folder *f);
void folder_font(struct folder *f);
void bg_follow(struct folder *f);
struct page *page_at(struct model *m, size_t p);
void model_free(struct model *m);
const char *model_name(struct model *m, size_t i);
const char *view_name(ui_view v);
void update_title(struct folder *f);
void damage_status(struct folder *f);
void *page_arg(struct folder *f, bool shadow);
double since_start(void);
ssize_t model_find(struct model *m, const char *name);
struct row *row_ptr(struct model *m, size_t i);
void row_stale(struct model *m, size_t i);
void changes_clear(struct folder *f);
void got_page(void *arg, const cv *reply);
void request_more(struct folder *f, bool shadow);
void fetch_visible(struct folder *f, size_t first, size_t last);
void reload(struct folder *f);
void refresh_folder(struct folder *f);   /* Refresh (0.8): the service reads it (and the mounts) again, then the window */
void on_event(void *arg, const cv *ev);
void got_sub(void *arg, const cv *reply);
void tree_rebuild(struct folder *f, struct tnode *keep);
void tree_expand(struct folder *f, struct tnode *n, bool expand);
bool tree_event(struct folder *f, int64_t sub);
void tree_start(struct folder *f);
void tree_free(struct folder *f);
bool is_tree(struct folder *f);
void notify_in_use(const char *path);
size_t src_count(void *ctx);
void appicons_ready(void);
void src_item(void *ctx, size_t i, ui_item *out);
void src_visible(void *ctx, size_t first, size_t last);
void src_expand(void *ctx, size_t i, bool expand);
const char *row_name(struct folder *f, size_t i);
void target_of(struct folder *f, size_t i, char *out, size_t n);
void ignore_reply(void *arg, const cv *reply);
void opened(void *arg, const cv *reply);
/* workarea.c: Work Area folders (0.4 step 9) */
void workarea_act(struct folder *f, const char *act);   /* open, close, minimize, restore */
void workarea_settings(struct folder *f, bool on);
void workarea_window(const char *title, bool minimized);
const char *workarea_group_of(struct folder *f);   /* the work area f is (or is in, or was opened from), NULL none */
void workarea_join(struct folder *f, const char *group);
bool osd_command_event(const cv *ev);   /* the osd command's ask, selection, show (0.4.1) */
void workarea_focused(struct folder *f);
struct row *row_at(struct folder *f, size_t i);
void open_item(struct folder *f, size_t i, ui_view view);
void src_activate(void *ctx, size_t i);
const char *lay_name(void *ctx, size_t i);
double lay_h(void *ctx, size_t i);
double lay_w(void *ctx, size_t i);
int cols_now(struct folder *f);
/* Its icon set (its container's). */
const ui_icon_set *folder_icons(struct folder *f);
/* Icon positions are stored in the Small set's units (0.3's cell, 100 by
 * 80) and shown in the folder's set's, so an arrangement keeps its shape
 * when the size changes: these store positions shown in f. */
void folder_place(struct folder *f, const char *dest, const char *const *targets, const int64_t *x, const int64_t *y, size_t n, svc_fn fn, void *arg);
void folder_place_lock(struct folder *f, const char *target, int64_t x, int64_t y, bool lock, svc_fn fn, void *arg);
/* A position shown in f as stored, and back. */
void folder_pos_stored(struct folder *f, int64_t *x, int64_t *y);
void folder_pos_shown(struct folder *f, int64_t *x, int64_t *y);
/* Its icon set changed (got_bg): cells, layout and positions again. */
void folder_icons_changed(struct folder *f);
void layout_follow(struct folder *f, bool full);
void got_layout(void *arg, const cv *reply);
void placed_reply(void *arg, const cv *reply);
void arrange(struct folder *f);
void sort_icons(struct folder *f, int key);
void props_set(void *ctx, const char *key, ui_field_kind kind, const ui_value *v);
bool open_properties(const char *target);
void open_with_chosen(long owner, const char *target, const char *app_id, bool always);
void menu_chosen(void *arg, int64_t id);
void unlock_ask(struct folder *f, const char *target, bool reopen);
void drives_changed_event(void);
bool is_trash_dir(const char *p);
bool is_startup_dir(const char *p);
bool scheme_editor_run(const char *a1, const char *a2, const char *a3);   /* (menus.c; up to three arguments, NULL ends) */
bool is_schemes_dir(const char *p);   /* (menus.c) System Setup's Schemes folder */
const char *scheme_in_use(void);      /* (setup.c) the Scheme Palette's choice */
void startup_at_login(void);
void restore_items(struct folder *f, size_t i);
void lock_items(struct folder *f, size_t i);
void src_menu(void *ctx, size_t i, double x, double y, uint32_t serial);
void src_rename(void *ctx, size_t i, const char *name);
void uri_append(char **buf, size_t *len, size_t *cap, const char *path);
void src_drag(void *ctx, size_t i, uint32_t serial);
void shell_drag_paths(ui_surface *win, uint32_t serial, const char *const *paths, size_t n, ui_kind kind);
uint32_t win_drag_motion(ui_surface *s, double x, double y, const char *const *mimes, size_t n, uint32_t src_actions, unsigned mods, const char **mime);
void win_drag_leave(ui_surface *s);
void set_status(long folder, const char *msg);
/* The jobs' progress windows (progress.c, 0.9 step 6): each job event's
 * numbers; a window once the job is 2 s old; gone when it ends. */
void progress_update(int64_t job, const char *kind, const char *dest, int64_t bytes_total, const char *state, int64_t done,
                     int64_t total, int64_t bytes, const char *current);
void progress_end(int64_t job);
bool progress_window_shown(int64_t job);
ui_surface *progress_window(int64_t job);
void clear_status_if(long folder, const char *prefix);
/* undo (undo.c): the menu item's words ("" nothing to undo), kept as the service tells */
extern char undo_label[300];
void undo_refresh(void);
bool undo_event(const cv *ev);
void undo_do(long folder);
void raise_in(struct folder *f, const char *name, const char *object, const char *cls);
void report_error(long folder, const char *msg);
ui_dialog *ask(const char *title, const char *msg, const char *const *buttons, size_t n, int def, ui_dialog_fn fn, void *ctx);
void got_sel(void *arg, const cv *reply);
char *uri_path(const char *u);
bool reposition(struct folder *f, double x, double y);
int drop_how(uint32_t action, uint32_t start_action, unsigned mods);
uint32_t win_drop(ui_surface *s, double x, double y, const char *mime, const char *data, size_t len, uint32_t action, uint32_t start_action, unsigned mods);
void rename_new_now(struct folder *f);
void create_another(struct folder *f, size_t i);
void made_new(void *arg, const cv *reply);
void decided(void *arg, int choice);
void full_decided(void *arg, int choice);   /* no room: Retry, Skip, Cancel */
void load_system_conf(void);
void delete_request(struct folder *f, size_t i, bool permanent);
bool dragged_onto_itself(struct folder *f, size_t item);
void startup_dropped(struct folder *f, const char *mime, const char *data);
void trash_dropped(struct folder *f, const char *mime, const char *data);
void shred_dropped(struct folder *f, const char *mime, const char *data);   /* (0.10) on a Shredder: deleted for good */
void on_job_event(const cv *st);
void find_focus(struct folder *f, bool on);
void win_draw(ui_surface *s, cairo_t *cr, ui_rect clip);
void layout(struct folder *f);
void win_resized(ui_surface *s, double w, double h);
void win_pointer(ui_surface *s, const ui_pointer_event *e);
void set_view(struct folder *f, ui_view v);
void win_key(ui_surface *s, const ui_key_event *e);
void win_focus(ui_surface *s, bool on);
void free_folder(struct folder *f);
void win_close(ui_surface *s);
void selftest_chosen(void *arg, int64_t id);
void win_frame(ui_surface *s, double now);
void report(struct folder *f);
void got_title(void *arg, const cv *reply);
void lp_props(const char *addr);
const char *setup_addr(const char *cls);
void font_apply(const char *what, const char *spec);
void font_dropped_dialogs(const char *spec, unsigned mods);
void font_dropped_wc(const char *spec);
/* The Colour Palette's (colorpal.h): its samples kept; a colour for the
 * scheme in use ("title_active", "bar": a title bar, TheBar or
 * the Launcher dropped on). */
void color_apply(const char *what, const char *hex);
void color_dropped_bar(const char *hex);
void templates_dir(char *out, size_t n);
bool open_view(const char *v);
void got_setup(void *arg, const cv *reply);
void gnome_set_osd(const char *cls, const char *key, const char *value);
void gnome_font(void);
bool setup_event(const cv *ev);
void toolkit_action(const char *name, ui_surface *s, ui_rect at);
/* A folder opened as it was last closed (its place, size, scroll; with
 * VIEW_LAST its view too); the window comes once its properties are read
 * (NULL then; the window if it was open already). open_window: at once. */
#define VIEW_LAST ((ui_view)-1)
#define VIEW_GALLERY ((ui_view)-2)   /* the Gallery view (the Icon view, a strip, one shown big) */
struct folder *open_folder(const char *path, ui_view view);
struct folder *open_folder_from(struct folder *from, const char *path, ui_view view);
void folder_window_save(struct folder *f);
/* The desktop's status line (0.4 step 5): its message (f->error) in a box
 * at the bottom of its usable area for a few seconds, an error until
 * clicked; desktop_say: a message of its own there (sticky: until clicked). */
void desktop_status(struct folder *f);
void desktop_say(const char *text, bool sticky);

/* This process is the desktop (one per session; the others show folders). */
extern bool shell_desktop;
/* A GTK 3 theme from the scheme (gtktheme.c, 0.7): its name for a scheme
 * ("Objectspace-dark"), its stylesheet (caller frees), written and set in
 * the Objectspace session (the desktop's), GNOME's own back inside GNOME. */
void gtktheme_name(const char *scheme, char *out, size_t n);
char *gtktheme_css(void);
void gtktheme_update(void);
void gtktheme_gnome_back(void);
void cursors_set(bool objectspace);
void othericons_set(bool objectspace);
char *qtpalette_conf(bool qt6);   /* qt5ct's or qt6ct's colour scheme from the scheme now (caller frees) */
void qtpalette_update(void);   /* the System's other programs' icons: Objectspace's or the system's */   /* the System's pointers: Objectspace's or the system's */

/* Connect to a share (netconnect.c, 0.8): the address asked for; a
 * remembered share's password asked for (its object's target). */
void netconnect_open(void);
void netconnect_open_at(const char *start, const char *folder);   /* (a template's: a shadow there once connected) */
void netconnect_password(const char *target);
extern char netconnect_sent[600];
ui_dialog *netconnect_form_for(const char *address, const char *title);   /* (self-tests) */   /* (self-tests: the form as sent, never the password) */

/* The Screens object (screens.c, 0.7): the compositor's M lines read;
 * its notebook (inside GNOME: GNOME's Settings, Displays). */
void screens_line(char **f, int k);
void screens_open(void);
bool screens_is_open(void);
bool screens_asking(void);
void desktop_messages_enable(bool on);   /* the Messages object's setting */
/* Icons placed (by 0.2, for two-line titles) over each other: Arrange
 * offered once in the status line (nothing moves unasked). */
void arrange_offer_check(struct folder *f);
void folder_scroll_restore(struct folder *f);
void launcher_open_folder(const char *path);
void desk_backdrop(void *ctx, cairo_t *cr, ui_rect clip);
void desk_wallpaper_changed(void *ctx);
void user_dir(const char *key, const char *fallback, char *out, size_t n);
void windows_at_login(void);
struct folder *open_desktop(const char *path);
int desktop_arrange_hold(void);   /* the desktop's first arrangement: 1 waits for the first start, 2 again as its shadows come */
void desktop_keep_corner(struct folder *f);
int desktop_screens(ui_rect *out, int max);       /* the screens' usable areas in the desktop's window (0: one, the window) */
void desktop_screens_line(char **f, int k);       /* the compositor's S line */
void desktop_fit(struct folder *f, int64_t *x, int64_t *y);   /* a place kept on a screen */
ui_rect desktop_primary(struct folder *f);       /* the primary screen's usable area */   /* the Trash Can's corner kept through it */
struct folder *open_window(const char *path, ui_view view, bool desktop);

/* A folder window's menu bar (menubar.c). */
double menubar_h(void);
bool menubar_shown(const struct folder *f);
ui_rect menubar_rect(struct folder *f);   /* the bar's area on its window */
void menubar_draw(struct folder *f, cairo_t *cr);
void menubar_open(struct folder *f, int i);
bool menubar_pointer(struct folder *f, const ui_pointer_event *e);
bool menubar_key(struct folder *f, const ui_key_event *e);
void menubar_closed(struct folder *f);

/* The Gallery view (gallery.c). */
void gallery_set(struct folder *f, bool on);
ui_rect gallery_layout(struct folder *f, ui_rect area);   /* the strip's place (the rest: the big one) */
void gallery_draw(struct folder *f, cairo_t *cr, ui_rect clip);
void gallery_damage(struct folder *f);
const char *folder_view_name(struct folder *f);

/* The Column view (columns.c). */
bool is_columns(const struct folder *f);          /* a window showing the Column view */
void columns_start(struct folder *f);
void columns_stop(struct folder *f);
void columns_layout(struct folder *f, ui_rect area);
void columns_draw(struct folder *f, cairo_t *cr, ui_rect clip);
bool columns_pointer(struct folder *f, const ui_pointer_event *e);
struct folder *columns_focused(struct folder *f);   /* the column with the keyboard (f itself, or a pane) */
struct folder *columns_at(struct folder *f, double x, double y);   /* the column at x, y (f itself, or a pane) */
bool columns_key(struct folder *f, const ui_key_event *e);
void win_key_on(struct folder *f, const ui_key_event *e);   /* window.c: a folder's own keys (its list's) */
void columns_follow(struct folder *f);              /* a column's choice changed: the next columns follow */
unsigned columns_detail_bit(const char *key);       /* a Column view page setting (cd_...): its bit in col_details */
void columns_pane_changed(struct folder *p);        /* a pane's title or contents changed */
struct folder *pane_open(struct folder *owner, const char *path);   /* desktop.c */
void menubar_side(void *ctx, int dir);   /* Left or Right in a menu of the bar: the next menu */
void src_menu_bar(struct folder *f, size_t i, double x, double y);   /* menus.c: a pop-up menu, from the bar */
int main(int argc, char **argv);

#endif
