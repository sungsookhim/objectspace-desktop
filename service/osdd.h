/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* osdd, the object service: what its files share - clients, requests,
 * replies, subscriptions and every function and variable used across them.
 * Split from osdd.c (refactor R1); see each file's top for its part. */
#ifndef OSDD_H
#define OSDD_H


#include <errno.h>
#include <pthread.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/un.h>
#include <dirent.h>
#include <unistd.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <ctype.h>
#include <spawn.h>
#include <sys/xattr.h>

#include "cbor.h"
#include "db.h"
#include "env.h"
#include "objects.h"
#include "jobs.h"
#include "findidx.h"
#include "trash.h"
#include "udisks.h"
#include "programs.h"
#include "launch.h"
#include "osd_menu_ids.h"
#include "listing.h"
#include "find.h"
#include "plugins.h"
#include "shadows.h"
#include "OsdShadow.h"
#include "OsdProgram.h"
#include "OsdSystem.h"
#include "OsdScheme.h"
#include "OsdSetup.h"
#include "OsdFontPalette.h"
#include "OsdColorPalette.h"
#include "OsdScreens.h"
#include "OsdFolder.h"
#include "OsdTrashCan.h"
#include "OsdDrive.h"
#include "OsdShare.h"
#include "OsdNetwork.h"
#include "OsdNetConnect.h"
#include "OsdMinWinViewer.h"
#include "OsdRestoreDesktop.h"
#include "OsdCommandPrompt.h"
#include "OsdFind.h"
#include "OsdShredder.h"
#include "OsdMessages.h"
#include "OsdLauncher.h"
#include "OsdTheBar.h"
#include "messages.h"
#include "startup.h"
#include "osd_startup_hook.h"
#include "OsdDataFile.h"
#include "osd_state.h"
#include "tracker.h"
#include "volumes.h"
#include "answer.h"
#include "osdo.h"
#include "osdo_loop.h"
#include "osd_classes.h"
#include "OsdObject.h"

#define MAX_FRAME (1u << 20)
#define MAX_ARGS 16

/* ------------------------------------------------------------- clients */

struct client {
    struct client *next, *prev;   /* all open connections, for shutdown */
    int fd;
    int refs;          /* the connection plus requests in flight */
    bool broken;           /* a send failed: closed by the loop next (not while events are sent) */
    bool dead;
    unsigned char *in;
    size_t inlen, incap;
    unsigned char *out;
    size_t outlen, outoff;
    /* its desktop session, from its last open (for actions: osdd_actions.c) */
    char display[108], x11[24], envs[8][300];
    size_t nenvs;
};
struct drive_req { struct client *c; int64_t id; bool open; char uuid[80], action[16], *pass; };

/* ------------------------------------------------------------ requests */

struct req {
    struct client *c;
    int64_t id;
    cv msg;
    const char *op;
    char target[PATH_MAX];
    osd_loaded tgt;
    osd_loaded shadow_target;    /* a shadow's target, when the target is a shadow */
    char *remote_text;           /* a plug-in's answer, for menus (and its settings pages) */
    bool remote_done, remote_ok; /* a plug-in handled it (menu_select, a setter) */
    char *open_with;             /* a data file's Open With items, made on the worker (menu) */
    int nobj;
    char objpath[MAX_ARGS][PATH_MAX];
    osd_loaded *objs;
};

/* A method implemented by a plug-in: run in its host; reply when it
 * answers, or with the parent's behaviour if it misses its deadline. */
struct remote_ctx { struct req *r; osdo_object *o; };

struct simple { struct client *c; int64_t id; };

struct stats_job { struct client *c; int64_t id; int64_t rows, conflicts; };

/* ---- volumes: scan, attach portable ones, detach vanished ones */

#define MAX_ATTACHED 32

struct vol_job {
    osd_volumes vs;
    struct simple *reply;     /* a "sync" request waiting, or NULL */
    char report[1024];
};

/* ---- subscriptions and events (design: Service API, Events) */

struct sub {
    struct sub *next;
    int64_t id;
    struct client *c;
    char **targets;        /* object IDs, or paths */
    size_t ntargets;
    char **folders;
    size_t nfolders;
    bool jobs;
};

struct shadow_ids { char ids[32][OSD_ID_LEN + 1]; int n; };

struct field { char key[64], type[16], label[128], value[1024], setter[64], choices[4096], group[64]; };   /* (group: 0.9) */   /* (choices: a file's types need about 900) */

/* ---- list: a page of a folder's entries */

struct list_req { struct client *c; int64_t id; char folder[PATH_MAX]; };

/* ---- from_template: a new object copied from a template */

struct tmpl_job {
    struct client *c;
    int64_t id;
    char src[PATH_MAX], folder[PATH_MAX], title[256], path[PATH_MAX + 300];
    int err;
    osd_loaded ld;
};


/* ---- icon positions: layout, place, arrange (G2: free placement) */

/* {op:"layout", target:FOLDER} -> {positions:{ID:"x,y"}, items:[{name, id, x, y}]}
 * Positions are kept by object ID; the GUI knows items by name, so a
 * worker reads the folder and matches each child's ID (one attribute read
 * per child, and only when the folder has positions at all). */
struct layout_job {
    struct client *c;
    int64_t id;
    char folder[PATH_MAX];
    size_t n;
    char (*ids)[OSD_ID_LEN + 1];
    char **vals;
    char **names;        /* found by the worker, per position */
};

/* {op:"place", folder, items:[{target, x, y}]}: set icon positions. Items
 * get object IDs if they have none (positions are kept by ID). Replies with
 * the IDs, in order. */
struct place_job {
    struct client *c;
    int64_t id;
    char folder[PATH_MAX];
    size_t n;
    char **targets;
    int64_t *x, *y;
    int8_t *lock;        /* per item: -1 as it was, 0 unlock, 1 lock */
    osd_loaded fld, *items;
};


/* ---- vmove: move or copy a central object to another folder */

struct vmove_job {
    struct client *c;
    int64_t id;
    char target[64], dest[PATH_MAX], from_folder[PATH_MAX];
    bool copy, del;         /* del: vdelete, the object is deleted */
    bool trash;             /* vtrash: into the Trash Can, its folder noted (restore) */
    char new_id[OSD_ID_LEN + 1];
    char made[PATH_MAX];    /* into a folder that keeps files: the .osdobj file it became (0.8) */
    bool as_shadow;         /* a share dragged out of Network: a shadow of it made there instead (0.8, the owner's) */
    int err;
};

/* ---- rename: the file or folder itself (decided 2026-11-18, as in OS/2) */

struct rename_job {
    struct client *c;
    int64_t id;
    char path[PATH_MAX], newpath[PATH_MAX + NAME_MAX + 2], name[NAME_MAX + 1];
    int err;
    bool as_title;          /* no permission to rename: keep it as a title */
    osd_loaded ld;
};

/* ---- create: a new object of a class in a folder, never overwriting */

struct create_req {
    struct client *c;
    int64_t id;
    char folder[PATH_MAX], cls[64], title[256], command[1024];
    char path[PATH_MAX + 64];
    int err;
    bool central;
    osd_loaded ld;
};

/* A drive's action through udisks2; for one that unmounts, the volume is
 * let go of first (osdd's database on it closed), and taken up again if
 * the unmount fails. */
struct drive_call { char uuid[80], action[16], mount[PATH_MAX], *pass; osd_udisks_fn done; void *arg; };

/* ---- the Trash Can: putting an item back (v0.2-design 4) */
struct restore_job { struct client *c; int64_t id; char path[PATH_MAX], out[PATH_MAX], from[PATH_MAX]; char new_id[OSD_ID_LEN + 1]; int err; };

/* ---- Empty trash: its central objects (trashed shadows) deleted, then a
 * delete job for its files */
struct empty_job { struct client *c; int64_t id; char files[PATH_MAX]; char (*gone)[OSD_ID_LEN + 1]; size_t ngone; };

/* ---- the desktop's first start (v0.2-design 2): what a new desktop gets,
 * in versioned steps, each done once for the user (<config>/desktop-made:
 * "version N"; 0.1 wrote it without a version: 1). The desktop asks each
 * time it opens ({op:"first_start", desktop}); a step the user undid (a
 * deleted shadow) is not redone. Steps:
 *   1 (0.1's): a shadow of the Templates folder, one of System Setup;
 *   2 (0.2's): (the System folder, Programs, Trash Can: v0.2 steps 2-5);
 *   7: Templates in System, as on OS/2 (the desktop's shadows of it move
 *      there); the desktop puts the Trash Can in its lower right corner;
 *   8: Restore Desktop in System;
 *   9 (0.3): the home folder in Computer (a shadow);
 *  10 (0.3): titles (the owner's): System "My System - <host name>",
 *      Computer "My Storages" (unless titled already);
 *  11 (0.4): Prevent delete on Objectspace's own objects;
 *  12 (0.5): Command Prompt in System;
 *  13 (0.6): Find in System; TheBar's trays: the Trays folder (shown in
 *      System) and its first tray, Default (My System, Programs, Command
 *      Prompt, Find).
 *  14 (0.8): Network in Storages;
 *  15 (0.8): Connect to a share, in Network;
 *  16 (0.10): the Shredder on the desktop.
 * After it, the default objects in place are noted (restore_defaults). */
#define FIRST_START_VERSION 16

struct first_start {
    struct client *c;
    int64_t id;
    char desk[PATH_MAX];
    int from;
    char gone[8][OSD_ID_LEN + 1];   /* the desktop's shadows of System Setup, removed */
    int ngone;
    char viewer[OSD_ID_LEN + 1];    /* the Minimized Window Viewer, made */
    char restorer[OSD_ID_LEN + 1];  /* Restore Desktop, made (step 8) */
    char prompter[OSD_ID_LEN + 1];  /* Command Prompt, made (step 12) */
    char finder[OSD_ID_LEN + 1];    /* Find, made (step 13) */
    char connector[OSD_ID_LEN + 1]; /* Connect to a share, made in Network (step 15) */
    char shredder[OSD_ID_LEN + 1];  /* the Shredder, made on the desktop (step 16) */
    char prompt_id[OSD_ID_LEN + 1]; /* step 13: Command Prompt in System (made now or before) */
    char trays[PATH_MAX];           /* step 13: the Trays folder, its first tray made */
    char sys[PATH_MAX], autostart[PATH_MAX];
    osd_loaded asld;                /* the autostart folder (titled Startup) */
    osd_loaded sysld, compld;       /* step 10: System and Computer, titled */
    char trash[PATH_MAX];           /* the Trash Can: the home trash's files folder */
    char programs[PATH_MAX];        /* Programs (step 6) */
    char tpl_moved[8][OSD_ID_LEN + 1];   /* step 7: the desktop's Templates shadows */
    char tpl_new[8][OSD_ID_LEN + 1];     /* each one's ID in System ("": deleted, one was there) */
    int ntpl;
    bool tpl_in_system;             /* System has one already */
    bool scan_sys;
    osd_loaded tld;
};

/* The first start's shadows, made one after another: the desktop places
 * new icons in the order they appear, so a new desktop is always laid out
 * the same (concurrently, My System and Programs swapped places at random). */
struct fs_shadow { char target[PATH_MAX], folder[PATH_MAX]; bool keep; int64_t x; struct fs_shadow *next; };   /* keep: Prevent delete on it; x >= 0: its place (a tray's order) */
#define NSETUP 11
#define SETUP_IN_SYSTEM 8   /* setup_classes from this one on (the Launcher, TheBar, Messages) */

/* ---- the default objects (0.2): System, Programs and the Trash Can on the
 * desktop; Templates, Startup, the Minimized Window Viewer, Restore
 * Desktop and Command Prompt in System; the settings objects where they belong. Each is
 * noted by ID once it is in place (locator "osd-defaults", class Objectspace, one
 * prop per object), so {op:"restore_defaults", desktop} can put back the
 * very object the user moved or deleted (a central object moved gets a
 * new ID: noted again), or make one if it is gone for good; missing
 * default folders are made again. Each desktop open notes the ones in
 * place ({op:"first_start"}). */
#define DEFAULTS_LOC "osd-defaults"
#define NDEFAULTS 12

struct defobj {
    const char *name, *title;
    const char *cls;            /* a central object of this class; NULL: a shadow of target */
    char target[PATH_MAX], folder[PATH_MAX];
};

struct defaults_job {
    struct client *c;
    int64_t id;
    bool restore;
    osd_loaded sysld, compld;   /* their titles, if made anew */
    char desk[PATH_MAX];
    struct { char folder[PATH_MAX], id[OSD_ID_LEN + 1], old_folder[PATH_MAX], old_id[OSD_ID_LEN + 1]; } ev[24];
    int nev;
    const char *put_back[32];   /* titles, for the reply */
    int nput;
    bool made_programs, made_trash, made_computer;
    bool no_desktop;            /* none named, none known */
};

struct def_match { const char *tid, *cls; char found[OSD_ID_LEN + 1]; };

/* {op:"setup"} -> {folder, objects:{<class>:{address, settings:{key:value}}}} */
struct setup_req {
    struct client *c;
    int64_t id;
    char folder[PATH_MAX];
    osd_loaded ld[NSETUP];
    osd_loaded sch[32];      /* the schemes */
    size_t nsch;
};

struct shadow_reply { struct simple *s; char link[PATH_MAX]; };

/* ---- Startup (startup.h) */

struct startup_job {
    struct client *c;
    int64_t id;
    char target[PATH_MAX], made[PATH_MAX], dir[PATH_MAX];
    int err;
};

struct op_def { const char *name; bool (*fn)(struct client *c, int64_t id, const char *op, cv *msg); };

#define DRIVES_PARKED "00000000-0000-4000-8000-0000000d15c0"

struct drive_obj { char id[OSD_ID_LEN + 1], uuid[80], title[256], autotitle[256]; int where; bool seen; };
struct drive_event { char folder[PATH_MAX]; char id[OSD_ID_LEN + 1]; char kind; };

struct drives_sync {
    osd_drive_info *ds;
    size_t n;
    char comp[PATH_MAX], drives[PATH_MAX + 8];
    char vol[OSD_VOLID_MAX], cid[OSD_ID_LEN + 1], did[OSD_ID_LEN + 1];
    struct drive_obj *objs;
    size_t nobjs;
    int collecting;   /* where the objects being listed are: 0 Drives, 1 Computer, 2 parked */
    struct drive_event *ev;
    size_t nev;
    bool changed;
};

/* ---- variables */

extern osd_env env;
extern osd_db *db;
extern osdo_loop *loop;
extern bool quitting;
extern struct client *clients;
extern struct sub *subs;
extern int64_t next_sub;
extern char known_desktop[PATH_MAX];

/* ---- functions */

void do_props(struct req *r, osdo_object *o);   /* osdd_props.c */
void props_init(void);
/* osdd_backing.c: properties Linux keeps; a type's programs (mimeapps). */
void backing_init(void);
char *mimeapps_options(const char *mime);
char *mimeapps_get(const char *mime);
bool mimeapps_set(const char *mime, const char *name);
/* A property kept per file type (mimeapps, previews): whether the backing
 * is one; its value, options (caller frees; NULL: none for this type) and
 * setting, for a type. */
bool backing_by_type(const char *backing);
char *backing_type_get(const char *backing, const char *mime);
char *backing_type_options(const char *backing, const char *mime);
bool backing_type_set(const char *backing, const char *mime, const char *v);
/* A setup string ("key=value;...") applied to o, in order; false (and why
 * in err) at the first refused. */
bool apply_setup(osdo_object *o, const char *setup, char *err, size_t en);
/* osdd_actions.c: an event's actions on o (object-properties-design.md
 * 2.4) run; its sound returned: NULL if none is set (the Sound object's),
 * "" for none, else the sound. Caller frees. */
char *fire_event(osdo_object *o, const char *path, const char *event, const char *display, const char *x11,
                 const char *const *envs, size_t nenvs);
/* ... in the session client c last opened something in (NULL: none). */
char *fire_event_for(struct client *c, osdo_object *o, const char *path, const char *event);
/* Prevent delete (its General page, no_delete): true if `target` (a path
 * or vobj:ID) has it on, with a message naming it in `why`. */
bool no_delete_of(const char *target, char *why, size_t n);
/* The same for every object of a selection (the first one found). */
bool no_delete_in(int64_t selection, char *why, size_t n);
void client_note_session(struct client *c, const char *display, const char *x11, const char *const *envs, size_t nenvs);
char *scheme_titles(void);   /* osdd_setup.c */
void props_broadcast(const char *scope);   /* osdd_props.c: defaults_changed */
bool is_schemes_path(const char *folder);
bool is_schemes_folder(const char *folder_id);
bool do_scope(struct client *c, int64_t id, const char *op, cv *msg, const char *target);

void log_msg(const char *fmt, ...);
void client_unref(struct client *c);
void client_close(struct client *c);
void client_flush(struct client *c);
void send_frame(struct client *c, cbuf *b);
void reply_error(struct client *c, int64_t id, const char *error, const char *message);
void put_object(cbuf *b, osdo_object *o);
void prepare_work(void *arg)    /* worker */;
void reply_ok_object(struct req *r, osdo_object *o, const osdo_value *result);
void reply_ok_object_sound(struct req *r, osdo_object *o, const osdo_value *result, const char *sound);
void prepare_done(void *arg)    /* loop */;
void do_describe(struct client *c, int64_t id, const char *name);
void reply_simple_ok(struct simple *s, const char *result);
void flushed(void *arg);
void stats_work(void *arg);
void stats_done(void *arg);
void volume_release(const char *mnt);
void volume_unrelease_all(void);
void start_volume_job(struct simple *reply);
void on_mounts(int fd, short rev, void *arg);
void scanned(void *arg, const char *report);
void subs_drop_client(struct client *c);
void event_head(cbuf *b, const char *name, int64_t sub, size_t extra);
void messages_broadcast(int64_t added);
void say_broadcast(const char *text, bool stay);   /* osdctl say: a message on the desktop */
void terminal_from_system(osdo_object *o);
void on_object_changed(osdo_object *o);
void on_layout_changed(const char *folder);
void on_central_change(const char *folder, const char *id, char kind);
void on_fs_event(char kind, const char *from, const char *path);
void on_in_use(const char *path, bool in_use);
void on_job(int64_t jid);
void on_volumes_changed(const char *report);
void strlist(const cv *a, char ***out, size_t *n);
void put_menu(cbuf *b, const char *text, const char *parent);
void put_settings(cbuf *b, osdo_object *o, const char *text, const char *icon_shown);
typedef void (*origin_fn)(void *ctx, const char *key, bool *own, char *from, size_t fn);
void put_settings_with(cbuf *b, const char *text, const char *icon_shown, origin_fn of, void *ctx);
char *call_text(osdo_object *o, const char *method, const char *arg);
char *settings_text(osdo_object *o);
const char *apply_settings(osdo_object *o, const cv *values, const char *pages_text);
char *settings_text_with(osdo_object *o, char *t);
bool settings_setter_of(osdo_object *o, const char *pages_text, const char *key, char *out, size_t n);
void reply_value_cbor(struct client *c, int64_t id, cbuf *val);
void reply_int(struct client *c, int64_t id, int64_t v);
bool handle_jobs(struct client *c, int64_t id, const char *op, cv *msg);
void list_reply(void *arg, const osd_page *pg);
void do_open(struct req *r, osdo_object *o);
void tmpl_work(void *arg);
void tmpl_done(void *arg);
void do_layout(struct req *r, osdo_object *o);
void do_arrange(struct req *r, osdo_object *o);
/* osdd_workarea.c: Work Area folders (0.4 step 9) */
bool work_area_of(const char *path, char *out, size_t n);   /* the nearest work area holding path */
void work_area_opened(const char *group, const char *opened, const char *tracked, pid_t pid);
void work_area_in_use(const char *path, bool in_use);
void work_area_save_all(void);
size_t desktop_broadcast(const char *kind, int64_t ask, const char *text, const cv *buttons, const cv *msg);   /* osdd_events.c */   /* at the end: each group's open objects kept on its folder */
void do_work_area(struct req *r, osdo_object *o);
void job_placed(const char *dest, char **paths, int64_t *x, int64_t *y, size_t n);
void start_place(struct client *c, int64_t id, const cv *msg);
void vmove_work(void *arg);
void vmove_done(void *arg);
bool is_desktop(const char *path);
bool osd_folder(const char *path);
void do_rename(struct req *r, osdo_object *o);
void do_from_template(struct req *r, osdo_object *o);
void start_create(struct client *c, int64_t id, const char *folder, const char *cls, const char *title, const char *command);
void builtin_templates_work(void *arg);
void put_drive(cbuf *b, const osd_drive_info *d);
void drive_call(const char *uuid, const char *action, const char *pass, osd_udisks_fn done, void *arg);
void drive_done(void *arg, int err, const char *msg, const char *mount);
void drive_target_work(void *arg);
void drive_target_done(void *arg);
bool drive_query(const char *uuid, osd_drive_state *st, bool details);
void restore_work(void *arg);
void restore_done(void *arg);
void empty_work(void *arg);
void empty_done(void *arg);
void first_start_work(void *arg);
void first_start_done(void *arg);
void data_dir(const char *name, char *out, size_t n);
void system_dir(char *out, size_t n);
void setup_dir(char *out, size_t n);
void system_folder_init(void);
void builtin_templates_done(void *arg);
void autostart_dir(char *out, size_t n);
void defaults_start(struct client *c, int64_t id, const char *desk, bool restore);
void setup_req_work(void *arg);
void setup_req_done(void *arg);
void shadow_made(void *arg, const char *link, const char *error);
void quit_after_flush(void *arg);
void shutdown_flushed(void *arg);
void found(void *arg, int64_t find, const osd_found *items, size_t n, bool done, uint64_t scanned, bool truncated, int err, bool indexed);
void findidx_from_system(osdo_object *o);   /* (osdd_events.c: the System's Find page) */
void startup_work(void *arg);
void startup_done(void *arg);
bool startup_query(osdo_object *o, bool *on);
bool startup_set(osdo_object *o, bool on);
void client_io(int fd, short rev, void *arg);
void on_accept(int fd, short rev, void *arg);
void on_signal(int fd, short rev, void *arg);
void on_watchdog(const char *label, double ms, void *user);
int main(int argc, char **argv);
void computer_dirs(char *comp, size_t cn, char *drives, size_t dn);
void drive_event(struct drives_sync *j, int where, const char *id, char kind);
void drives_changed(void);
void drives_broadcast(void);
void human_size(uint64_t v, char *out, size_t n);   /* every window: the drives' icons again */
/* Network (0.8, osdd_network.c) */
void network_dir(char *out, size_t n);
void network_changed(void);
void network_init(void);
bool share_query(const char *uuid, osd_drive_state *st, bool details);
/* the keyring used for shares' passwords (the System's Network page) */
void share_keyring_use(bool on);
bool share_keyring_on(void);
void network_from_system(osdo_object *o);
bool op_share(struct client *c, int64_t id, const char *op, cv *msg);
bool op_connect(struct client *c, int64_t id, const char *op, cv *msg);
void share_gone(const char *target, bool deleted);   /* (worker: a share trashed or deleted: disconnected) */
/* undo (osdd_undo.c): the history kept, and undone */
bool op_undo(struct client *c, int64_t id, const char *op, cv *msg);
void central_after_move(const char *kind, const char *src, const char *dest, char **done, size_t n);   /* (osdd_layout.c, 0.8) */
void undo_record(const char *kind, const char *src, const char *dest, char **done, size_t n);
void undo_record_one(const char *kind, const char *from, const char *to);   /* rename (old, new); made (NULL, made) */
void on_undo_changed(const char *label);   /* (osdd_events.c: told to subscribers to jobs) */
void share_open_connect(struct client *c, int64_t id, const char *address);

#endif
