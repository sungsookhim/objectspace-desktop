/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* osdd: The protocol's ops: a handler each, and the table handle() looks them up in. */
#define _GNU_SOURCE
#include "osdd.h"

/* ---- the protocol's ops (a table: handle() below) */

/* ping */
/* "pong", and what this service is: a GUI newer than its service
 * (during an upgrade, before logging out) can tell */
static bool op_ping(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    cbuf b;
    cb_init(&b);
    cb_map(&b, 5);
    cb_text(&b, "id"); cb_int(&b, id);
    cb_text(&b, "ok"); cb_bool(&b, true);
    cb_text(&b, "result"); cb_text(&b, "pong");
    cb_text(&b, "version"); cb_text(&b, OSD_VERSION);
    cb_text(&b, "protocol"); cb_int(&b, OSD_PROTOCOL);
    send_frame(c, &b);
    cb_free(&b);
    return false;
}

/* describe */
static bool op_describe(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    do_describe(c, id, cv_text(msg, "class"));
    return false;
}

/* apps: Other program... (Open With): every installed application
 */
static bool op_apps(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    osd_app *a = malloc(1024 * sizeof *a);
    int n = a ? osd_apps_all(a, 1024) : 0;
    cbuf b;
    cb_init(&b);
    cb_map(&b, 3);
    cb_text(&b, "id"); cb_int(&b, id);
    cb_text(&b, "ok"); cb_bool(&b, true);
    cb_text(&b, "result");
    cb_array(&b, (size_t)n);
    for (int i = 0; i < n; i++) {
        cb_map(&b, 3);
        cb_text(&b, "id"); cb_text(&b, a[i].id);
        cb_text(&b, "name"); cb_text(&b, a[i].name);
        cb_text(&b, "icon"); cb_text(&b, a[i].icon);
    }
    send_frame(c, &b);
    cb_free(&b);
    free(a);
    return false;
}

/* flush, shutdown, sync */
static bool op_flush(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)msg;
    struct simple *s = calloc(1, sizeof *s);
    s->c = c; s->id = id; c->refs++;
    if (op[0] == 'f') osd_objects_flush(flushed, s);
    else if (op[1] == 'h') { work_area_save_all(); osd_objects_flush(shutdown_flushed, s); }   /* (as at a signal) */
    else start_volume_job(s);
    return false;
}

/* find */
static bool op_find(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *folder = cv_text(msg, "folder"), *name = cv_text(msg, "name"), *kind = cv_text(msg, "kind");
    const cv *sub = cv_get(msg, "subfolders");
    int64_t limit = 1000;
    cv_int(msg, "limit", &limit);
    if (!folder || folder[0] != '/' || limit < 1 || limit > 100000) {
        reply_error(c, id, "bad request", "find needs an absolute folder and a sane limit");
        return false;
    }
    osd_find_kind k = !kind || !strcmp(kind, "any") ? OSD_FIND_ANY : !strcmp(kind, "folder") ? OSD_FIND_FOLDER :
                      !strcmp(kind, "file") ? OSD_FIND_FILE : !strcmp(kind, "program") ? OSD_FIND_PROGRAM : (osd_find_kind)-1;
    if ((int)k < 0) {
        reply_error(c, id, "bad request", "find: kind is any, folder, file or program");
        return false;
    }
    const cv *ix = cv_get(msg, "index");
    osd_find_more more = { cv_text(msg, "class"), cv_text(msg, "setting"), cv_text(msg, "value"), !ix || ix->k != CV_BOOL || ix->b };
    c->refs++;   /* until the last batch */
    int64_t fid = osd_find_start2(folder, name ? name : "", sub && sub->k == CV_BOOL && sub->b, k, (size_t)limit, &more, found, c);
    cbuf b;
    cb_init(&b);
    cb_map(&b, 3);
    cb_text(&b, "id"); cb_int(&b, id);
    cb_text(&b, "ok"); cb_bool(&b, true);
    cb_text(&b, "result"); cb_map(&b, 1); cb_text(&b, "find"); cb_int(&b, fid);
    send_frame(c, &b);
    cb_free(&b);
    return false;
}

/* refresh: {folder} (0.8, the owner's): its contents read again; the
 * mounts read again, and with them Network's connections and Drives' drives */
static bool op_refresh(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *f = cv_text(msg, "folder");
    if (f && *f) osd_listing_invalidate(f);
    start_volume_job(NULL);
    drives_changed();
    network_changed();
    struct simple *s = calloc(1, sizeof *s);
    s->c = c; s->id = id; c->refs++;
    reply_simple_ok(s, "refreshing");
    return false;
}

/* find_index: {act:"status"|"refresh"} -> status text (0.8) */
static bool op_find_index(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *act = cv_text(msg, "act");
    if (act && !strcmp(act, "refresh")) osd_findidx_refresh();
    char st[PATH_MAX + 256];
    osd_findidx_status(st, sizeof st);
    struct simple *s = calloc(1, sizeof *s);
    s->c = c; s->id = id; c->refs++;
    reply_simple_ok(s, st);
    return false;
}

/* find_cancel */
static bool op_find_cancel(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    int64_t fid = 0;
    cv_int(msg, "find", &fid);
    if (osd_find_cancel(fid)) {
        struct simple *s = calloc(1, sizeof *s);
        s->c = c; s->id = id; c->refs++;
        reply_simple_ok(s, "cancelled");
    } else {
        reply_error(c, id, "no such find", "it ended, or never was");
    }
    return false;
}

/* list */
static bool op_list(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *folder = cv_text(msg, "target");
    int64_t off = 0, cnt = 100;
    cv_int(msg, "offset", &off);
    cv_int(msg, "count", &cnt);
    const cv *det = cv_get(msg, "details");
    if (!folder || off < 0 || cnt < 0 || cnt > 100000) {
        reply_error(c, id, "bad request", "list needs a target folder and a sane range");
        return false;
    }
    struct list_req *r = calloc(1, sizeof *r);
    r->c = c; c->refs++;
    r->id = id;
    snprintf(r->folder, sizeof r->folder, "%s", folder);
    const cv *hid = cv_get(msg, "hidden");   /* (false: without dot names) */
    osd_listing_request_v(folder, cv_text(msg, "filter"), hid && hid->k == CV_BOOL && !hid->b, (size_t)off, (size_t)cnt,
                          det && det->k == CV_BOOL && det->b, list_reply, r);
    return false;
}

/* create */
static bool op_create(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *folder = cv_text(msg, "folder"), *clsname = cv_text(msg, "class");
    const char *title = cv_text(msg, "title"), *command = cv_text(msg, "command");
    osdo_class *cls = clsname ? osdo_find_class(clsname) : NULL;
    if (!folder || !cls || cls->is_meta || !osdo_subclass_of(cls, OsdObjectClass) || osdo_subclass_of(cls, OsdShadowClass)) {
        reply_error(c, id, "bad request", "create needs a folder and an object class (shadows: use shadow)");
        return false;
    }
    start_create(c, id, folder, clsname, title, command);
    return false;
}

/* shadow */
static bool op_shadow(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "target"), *f = cv_text(msg, "folder");
    if (!t || !f) { reply_error(c, id, "bad request", "shadow needs target and folder"); return false; }
    struct simple *s = calloc(1, sizeof *s);
    s->c = c; s->id = id; c->refs++;
    /* An ID of an object we hold: use where it is now. */
    sobj *known = strncmp(t, "id:", 3) == 0 ? osd_sobj_by_id(t + 3) : NULL;
    osd_shadow_create(known ? known->path : t, f, shadow_made, s);
    return false;
}

/* scan */
static bool op_scan(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    struct simple *s = calloc(1, sizeof *s);
    s->c = c; s->id = id; c->refs++;
    osd_tracker_scan(scanned, s);
    return false;
}

/* stats */
static bool op_stats(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    struct stats_job *j = calloc(1, sizeof *j);
    j->c = c; j->id = id; c->refs++;
    osdo_defer(loop, "stats", stats_work, stats_done, j);
    return false;
}

/* drive */
static bool op_drive(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *uuid = cv_text(msg, "uuid"), *action = cv_text(msg, "action"), *pass = cv_text(msg, "pass");
    const char *target = cv_text(msg, "target");
    if ((!uuid && !target) || !action) { reply_error(c, id, "bad request", "drive needs uuid (or target) and action"); return false; }
    struct drive_req *q = calloc(1, sizeof *q);
    q->c = c; c->refs++;
    q->id = id;
    if (uuid) drive_call(uuid, action, pass, drive_done, q);
    else {   /* a drive object (or its shadow): its UUID first */
        snprintf(q->uuid, sizeof q->uuid, "%.79s", target);
        snprintf(q->action, sizeof q->action, "%s", action);
        q->pass = pass ? strdup(pass) : NULL;
        if (strlen(target) >= sizeof q->uuid) { drive_done(q, EINVAL, "bad target", NULL); return false; }
        osdo_defer(loop, "drive target", drive_target_work, drive_target_done, q);
    }
    return false;
}

/* drives */
static bool op_drives(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    osd_drive_info *ds = NULL;
    size_t n = osd_udisks_list(&ds);
    cbuf b;
    cb_init(&b);
    cb_map(&b, 4);
    cb_text(&b, "id"); cb_int(&b, id);
    cb_text(&b, "ok"); cb_bool(&b, true);
    cb_text(&b, "udisks"); cb_bool(&b, osd_udisks_available());
    cb_text(&b, "result"); cb_array(&b, n);
    for (size_t i = 0; i < n; i++) put_drive(&b, &ds[i]);
    send_frame(c, &b);
    cb_free(&b);
    free(ds);
    return false;
}

/* restore */
static bool op_restore(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "target");
    struct restore_job *j = calloc(1, sizeof *j);
    j->c = c; c->refs++;
    j->id = id;
    snprintf(j->path, sizeof j->path, "%s", t ? t : "");
    osdo_defer(loop, "restore", restore_work, restore_done, j);
    return false;
}

/* empty_trash */
static bool op_empty_trash(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    struct empty_job *j = calloc(1, sizeof *j);
    j->c = c; c->refs++;
    j->id = id;
    osd_trash_home(j->files, sizeof j->files);
    strncat(j->files, "/files", sizeof j->files - strlen(j->files) - 1);
    osdo_defer(loop, "empty trash", empty_work, empty_done, j);
    return false;
}

/* startup_add */
static bool op_startup_add(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "target");
    if (!t) { reply_error(c, id, "bad request", "startup_add needs a target"); return false; }
    struct startup_job *j = calloc(1, sizeof *j);
    j->c = c; c->refs++;
    j->id = id;
    sobj *known = strncmp(t, "id:", 3) == 0 ? osd_sobj_by_id(t + 3) : NULL;
    snprintf(j->target, sizeof j->target, "%s", known ? known->path : t);
    osdo_defer(loop, "startup", startup_work, startup_done, j);
    return false;
}

/* msg_add */
static bool op_msg_add(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    int64_t mid = osd_messages_add(msg);
    reply_int(c, id, mid);
    messages_broadcast(mid);
    return false;
}

/* say: {text, stay?} - shown on the desktop (its status line) */
static bool op_say(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "text");
    if (!t || !*t) { reply_error(c, id, "bad request", "missing text"); return false; }
    const cv *st = cv_get(msg, "stay");
    char one[512];
    snprintf(one, sizeof one, "%.*s", (int)strcspn(t, "\n"), t);   /* (one line) */
    say_broadcast(one, st && st->k == CV_BOOL && st->b);
    reply_int(c, id, 0);
    return false;
}

/* The osd command's questions for the desktop (0.4.1 step 14):
 *   {op:"ask", text, buttons?, kind?, details?}  a dialog (kind: info, question,
 *                               warning, error); replies {value: the button, "" closed}
 *   {op:"selection"}            the active folder window's; replies {paths: [...]}
 *   {op:"show", target}         a folder's window (osd open on a folder)
 *   {op:"answer", ask, value? | paths?}   the desktop's answer
 * The first desktop to answer wins; a question with no desktop to ask
 * fails at once. */
struct pending_ask { struct pending_ask *next; int64_t ask, id; struct client *c; };
static struct pending_ask *asks;
static int64_t next_ask = 1;

static bool ask_desktop(struct client *c, int64_t id, const char *kind, const char *text, const cv *buttons, const cv *msg)
{
    int64_t ask = next_ask++;
    if (!desktop_broadcast(kind, ask, text, buttons, msg)) {
        reply_error(c, id, "no desktop", "the Objectspace desktop is not running");
        return false;
    }
    struct pending_ask *p = calloc(1, sizeof *p);
    p->ask = ask;
    p->id = id;
    p->c = c;
    c->refs++;
    p->next = asks;
    asks = p;
    return false;
}

static bool op_ask(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "text");
    if (!t || !*t) { reply_error(c, id, "bad request", "missing text"); return false; }
    return ask_desktop(c, id, "ask", t, cv_get(msg, "buttons"), msg);
}

static bool op_selection(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    return ask_desktop(c, id, "selection", "", NULL, NULL);
}

static bool op_show(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "target");
    if (!t || t[0] != '/') { reply_error(c, id, "bad request", "show needs a folder's path"); return false; }
    if (!desktop_broadcast("show", 0, t, NULL, NULL)) { reply_error(c, id, "no desktop", "the Objectspace desktop is not running"); return false; }
    reply_int(c, id, 0);
    return false;
}

static bool op_answer(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    int64_t ask = 0;
    cv_int(msg, "ask", &ask);
    struct pending_ask *p = NULL;
    for (struct pending_ask **pp = &asks; *pp; pp = &(*pp)->next)
        if ((*pp)->ask == ask) { p = *pp; *pp = p->next; break; }
    reply_int(c, id, p ? 0 : -1);   /* (another desktop answered first: -1) */
    if (!p) return false;
    if (!p->c->dead) {
        const char *v = cv_text(msg, "value");
        const cv *paths = cv_get(msg, "paths");
        cbuf b;
        cb_init(&b);
        cb_map(&b, 3);
        cb_text(&b, "id"); cb_int(&b, p->id);
        cb_text(&b, "ok"); cb_bool(&b, true);
        cb_text(&b, "result");
        cb_map(&b, 1);
        if (paths && paths->k == CV_ARRAY) {
            cb_text(&b, "paths");
            cb_array(&b, paths->n);
            for (size_t i = 0; i < paths->n; i++) cb_text(&b, paths->items[i].k == CV_TEXT ? paths->items[i].s : "");
        } else {
            cb_text(&b, "value"); cb_text(&b, v ? v : "");
        }
        send_frame(p->c, &b);
        cb_free(&b);
    }
    client_unref(p->c);
    free(p);
    return false;
}

/* msg_list */
static bool op_msg_list(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    cbuf b;
    cb_init(&b);
    cb_map(&b, 3);
    cb_text(&b, "id"); cb_int(&b, id);
    cb_text(&b, "ok"); cb_bool(&b, true);
    cb_text(&b, "result");
    cb_map(&b, 2);
    cb_text(&b, "unread"); cb_uint(&b, osd_messages_unread());
    cb_text(&b, "messages"); osd_messages_encode(&b);
    send_frame(c, &b);
    cb_free(&b);
    return false;
}

/* msg_set, msg_delete, msg_closed */
static bool op_msg_set(struct client *c, int64_t id, const char *op, cv *msg)
{
    const cv *all = cv_get(msg, "all"), *rd = cv_get(msg, "read"), *cl = cv_get(msg, "closed");
    bool everything = all && all->k == CV_BOOL && all->b;
    size_t n;
    if (op[4] == 'd') n = osd_messages_delete(cv_get(msg, "ids"), everything);
    else if (op[4] == 's') n = osd_messages_set(cv_get(msg, "ids"), everything, rd && rd->k == CV_BOOL ? rd->b : -1,
                                               cl && cl->k == CV_BOOL ? cl->b : -1);
    else {
        int64_t nid = 0;
        cv_int(msg, "nid", &nid);
        n = osd_messages_closed(nid, cv_text(msg, "sender"));
    }
    reply_int(c, id, (int64_t)n);
    if (n) messages_broadcast(0);
    return false;
}

/* first_start */
static bool op_first_start(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *d = cv_text(msg, "desktop");
    struct first_start *j = calloc(1, sizeof *j);
    j->c = c; c->refs++;
    j->id = id;
    if (d && d[0] == '/') snprintf(j->desk, sizeof j->desk, "%s", d);
    char real[PATH_MAX];   /* (renamed by its title only from now on) */
    if (d && d[0] == '/') snprintf(known_desktop, sizeof known_desktop, "%s", realpath(d, real) ? real : d);
    osdo_defer(loop, "first start", first_start_work, first_start_done, j);
    return false;
}

/* restore_defaults */
static bool op_restore_defaults(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *d = cv_text(msg, "desktop");   /* (none: the one last opened) */
    char real[PATH_MAX];
    if (d && !realpath(d, real)) {
        reply_error(c, id, "bad request", "no such desktop folder");
        return false;
    }
    defaults_start(c, id, d ? real : "", true);
    return false;
}

/* setup */
static bool op_setup(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op; (void)msg;
    struct setup_req *r = calloc(1, sizeof *r);
    r->c = c; c->refs++;
    r->id = id;
    osdo_defer(loop, "settings objects", setup_req_work, setup_req_done, r);
    return false;
}

/* vtrash: a central object (a shadow, ...) into the Trash Can, restorable
 */
/* A central object's actions before it goes (on:object.trash, .delete). */
static void fire_central(struct client *c, const char *target, const char *event)
{
    osd_loaded ld;
    osd_load(target, false, &ld);
    osdo_object *o = ld.err ? NULL : osd_object_from_loaded(&ld);   /* (borrowed) */
    osd_loaded_free(&ld);
    if (o) free(fire_event_for(c, o, NULL, event));
}

static bool op_vtrash(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "target");
    if (!t || strncmp(t, "vobj:", 5) || strlen(t) != 5 + OSD_ID_LEN) {
        reply_error(c, id, "bad request", "vtrash needs a central object (vobj:ID)");
        return false;
    }
    char why[600];
    if (no_delete_of(t, why, sizeof why)) { reply_error(c, id, "protected", why); return false; }
    struct vmove_job *j = calloc(1, sizeof *j);
    j->c = c; c->refs++;
    j->id = id;
    j->trash = true;
    snprintf(j->target, sizeof j->target, "%s", t);
    fire_central(c, t, "object.trash");
    osd_trash_home(j->dest, sizeof j->dest);
    strncat(j->dest, "/files", sizeof j->dest - strlen(j->dest) - 1);
    osd_mkdirs(j->dest, 0700);
    osdo_defer(loop, "trash central object", vmove_work, vmove_done, j);
    return false;
}

/* vdelete */
static bool op_vdelete(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "target");
    if (!t || strncmp(t, "vobj:", 5) || strlen(t) != 5 + OSD_ID_LEN) {
        reply_error(c, id, "bad request", "vdelete needs a central object (vobj:ID)");
        return false;
    }
    char why[600];
    if (no_delete_of(t, why, sizeof why)) { reply_error(c, id, "protected", why); return false; }
    struct vmove_job *j = calloc(1, sizeof *j);
    j->c = c; c->refs++;
    j->id = id;
    j->del = true;
    snprintf(j->target, sizeof j->target, "%s", t);
    fire_central(c, t, "object.delete");
    osdo_defer(loop, "delete central object", vmove_work, vmove_done, j);
    return false;
}

/* shred_check (0.10): {targets: [path or vobj:ID]} -> {refused: [{target,
 * why}]}: what the Shredder may not delete - Prevent delete on (the
 * desktop's own objects), a drive's top folder, the Trash Can itself, a
 * file in a folder this user cannot change; the rest are deleted. */
static bool shred_refused(const char *t, char *why, size_t n)
{
    if (no_delete_of(t, why, n)) return true;
    if (!strncmp(t, "vobj:", 5)) return false;
    const char *b = strrchr(t, '/');
    const char *name = b && b[1] ? b + 1 : t;
    struct stat st, ps;
    char parent[PATH_MAX];
    snprintf(parent, sizeof parent, "%s", t);
    char *sl = strrchr(parent, '/');
    if (t[0] != '/' || !sl || !strcmp(t, "/")) { snprintf(why, n, "%s is a drive's top folder", t); return true; }
    if (sl == parent) sl[1] = 0; else *sl = 0;
    if (lstat(t, &st) != 0) { snprintf(why, n, "%s is not there any more", name); return true; }
    if (S_ISDIR(st.st_mode) && stat(parent, &ps) == 0 && ps.st_dev != st.st_dev) {
        snprintf(why, n, "%s is a drive's top folder", name);
        return true;
    }
    if (S_ISDIR(st.st_mode) && osd_is_trash_files_dir(t)) { snprintf(why, n, "%s is the Trash Can", name); return true; }
    bool ro = access(parent, W_OK) != 0;
    if (!ro && stat(parent, &ps) == 0 && (ps.st_mode & S_ISVTX) && st.st_uid != geteuid() && ps.st_uid != geteuid())
        ro = true;   /* (a shared folder's, as /tmp: only its owner's to delete) */
    if (ro) { snprintf(why, n, "%s is in a read-only folder", name); return true; }
    if (!S_ISLNK(st.st_mode) && access(t, W_OK) != 0) { snprintf(why, n, "%s is read-only", name); return true; }   /* (OS/2's read-only attribute) */
    return false;
}

/* What the question names: its title (a shadow's, its original's), or its name. */
static void shred_title(const char *t, char *out, size_t n)
{
    const char *b = strrchr(t, '/');
    snprintf(out, n, "%s", b && b[1] ? b + 1 : t);
    osd_loaded ld;
    osd_load(t, false, &ld);
    osdo_object *o = ld.err ? NULL : osd_object_from_loaded(&ld);   /* (borrowed) */
    char orig[OSD_ID_LEN + 8] = "";
    if (!ld.err && ld.shadow_of[0]) snprintf(orig, sizeof orig, "id:%s", ld.shadow_of);
    osd_loaded_free(&ld);
    const char *ti = o && osdo_is_a(o, OsdObjectClass) ? OsdObject_data(o)->title : NULL;
    if ((!ti || !*ti) && orig[0]) {
        osd_load(orig, false, &ld);
        osdo_object *so = ld.err ? NULL : osd_object_from_loaded(&ld);
        if (so && osdo_is_a(so, OsdObjectClass)) ti = OsdObject_data(so)->title;
        if ((!ti || !*ti) && !ld.err && ld.path[0]) ti = strrchr(ld.path, '/') + 1;
        if (ti && *ti) snprintf(out, n, "%s", ti);
        osd_loaded_free(&ld);
        return;
    }
    if (ti && *ti && !strncmp(t, "vobj:", 5)) snprintf(out, n, "%s", ti);   /* (a file's title is its name) */
}

static bool op_shred_check(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const cv *ts = cv_get(msg, "targets");
    if (!ts || ts->k != CV_ARRAY) { reply_error(c, id, "bad request", "shred_check needs targets"); return false; }
    size_t nr = 0;
    char (*why)[600] = calloc(ts->n ? ts->n : 1, sizeof *why);
    bool *refused = calloc(ts->n ? ts->n : 1, sizeof *refused);
    for (size_t i = 0; i < ts->n; i++)
        if (ts->items[i].k == CV_TEXT && strlen(ts->items[i].s) < PATH_MAX && shred_refused(ts->items[i].s, why[i], sizeof why[i])) {
            refused[i] = true;
            nr++;
        }
    cbuf b;
    cb_init(&b);
    cb_map(&b, 2);
    cb_text(&b, "titles");   /* (each target's, in order) */
    cb_array(&b, ts->n);
    for (size_t i = 0; i < ts->n; i++) {
        char t[300];
        if (ts->items[i].k == CV_TEXT) shred_title(ts->items[i].s, t, sizeof t);
        else t[0] = 0;
        cb_text(&b, t);
    }
    cb_text(&b, "refused");
    cb_array(&b, nr);
    for (size_t i = 0; i < ts->n; i++) {
        if (!refused[i]) continue;
        cb_map(&b, 2);
        cb_text(&b, "target"); cb_text(&b, ts->items[i].s);
        cb_text(&b, "why"); cb_text(&b, why[i]);
    }
    reply_value_cbor(c, id, &b);
    cb_free(&b);
    free(why);
    free(refused);
    return false;
}

/* vmove */
static bool op_vmove(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    const char *t = cv_text(msg, "target"), *dest = cv_text(msg, "folder");
    const cv *cp = cv_get(msg, "copy");
    if (!t || strncmp(t, "vobj:", 5) || strlen(t) != 5 + OSD_ID_LEN || !dest) {
        reply_error(c, id, "bad request", "vmove needs a central object (vobj:ID) and a folder");
        return false;
    }
    char why[600];
    if ((!cp || cp->k != CV_BOOL || !cp->b) && osd_is_trash_files_dir(dest) && no_delete_of(t, why, sizeof why)) {
        reply_error(c, id, "protected", why);
        return false;
    }
    struct vmove_job *j = calloc(1, sizeof *j);
    j->c = c; c->refs++;
    j->id = id;
    snprintf(j->target, sizeof j->target, "%s", t);
    snprintf(j->dest, sizeof j->dest, "%s", dest);
    j->copy = cp && cp->k == CV_BOOL && cp->b;
    osdo_defer(loop, "move central object", vmove_work, vmove_done, j);
    return false;
}

/* place */
static bool op_place(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    start_place(c, id, msg);
    return false;
}

/* subscribe */
static bool op_subscribe(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    struct sub *x = calloc(1, sizeof *x);
    x->id = next_sub++;
    x->c = c;
    strlist(cv_get(msg, "objects"), &x->targets, &x->ntargets);
    strlist(cv_get(msg, "folders"), &x->folders, &x->nfolders);
    const cv *j = cv_get(msg, "jobs");
    x->jobs = j && j->k == CV_BOOL && j->b;
    for (size_t i = 0; i < x->nfolders; i++) osd_tracker_watch(x->folders[i]);   /* in view now */
    x->next = subs;
    subs = x;
    reply_int(c, id, x->id);
    return false;
}

/* unsubscribe */
static bool op_unsubscribe(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)op;
    int64_t sid = -1;
    cv_int(msg, "sub", &sid);
    bool found = false;
    for (struct sub **pp = &subs; *pp; pp = &(*pp)->next)
        if ((*pp)->id == sid && (*pp)->c == c) {
            struct sub *x = *pp;
            *pp = x->next;
            for (size_t i = 0; i < x->ntargets; i++) free(x->targets[i]);
            for (size_t i = 0; i < x->nfolders; i++) free(x->folders[i]);
            free(x->targets); free(x->folders); free(x);
            found = true;
            break;
        }
    if (found) reply_int(c, id, sid);
    else reply_error(c, id, "not found", "no such subscription");
    return false;
}

/* resolve, call, menu, menu_select, settings, settings_set, open, from_template, rename, layout, arrange */
static bool op_resolve(struct client *c, int64_t id, const char *op, cv *msg)
{
    const char *target = cv_text(msg, "target");
    if (!target) { reply_error(c, id, "bad request", "missing target"); return false; }
    /* a class's or a type's settings (class:NAME, type:MIME): no object */
    if (!strncmp(target, "class:", 6) || !strncmp(target, "type:", 5)) return do_scope(c, id, op, msg, target);
    struct req *r = calloc(1, sizeof *r);
    r->c = c; c->refs++;
    r->id = id;
    r->msg = *msg;     /* takes ownership */
    r->op = cv_text(&r->msg, "op");
    /* An ID of an object we already hold: use where it is now. */
    sobj *known = strncmp(target, "id:", 3) == 0 ? osd_sobj_by_id(target + 3) : NULL;
    snprintf(r->target, sizeof r->target, "%s", known ? known->path : target);
    const cv *args = cv_get(&r->msg, "args");
    for (size_t i = 0; args && args->k == CV_ARRAY && i < args->n; i++) {
        const char *p = cv_text(&args->items[i], "obj");
        if (p && r->nobj < MAX_ARGS) snprintf(r->objpath[r->nobj++], PATH_MAX, "%s", p);
    }
    r->objs = calloc((size_t)r->nobj + 1, sizeof *r->objs);
    bool hung = osd_share_not_answering(r->target);   /* (0.9: on a share not answering: refused at once) */
    for (int i = 0; i < r->nobj && !hung; i++) hung = osd_share_not_answering(r->objpath[i]);
    if (hung) {
        reply_error(c, id, "not answering", "Not answering");
        client_unref(c);
        cv_free(&r->msg);
        free(r->objs);
        free(r);
        return true;
    }
    osd_share_defer(r->target, op, prepare_work, prepare_done, r);   /* (on a share: a thread of its own) */
    return true;   /* the request keeps msg */
}

static const struct op_def ops[] = {
    { "ping", op_ping },
    { "describe", op_describe },
    { "apps", op_apps },
    { "flush", op_flush },
    { "shutdown", op_flush },
    { "sync", op_flush },
    { "find", op_find },
    { "find_cancel", op_find_cancel },
    { "list", op_list },
    { "create", op_create },
    { "shadow", op_shadow },
    { "scan", op_scan },
    { "stats", op_stats },
    { "drive", op_drive },
    { "share", op_share },   /* (0.8: Disconnect, Forget) */
    { "connect", op_connect },
    { "undo", op_undo },
    { "find_index", op_find_index },
    { "refresh", op_refresh },
    { "undo_peek", op_undo },   /* (0.8: Connect to a share) */
    { "drives", op_drives },
    { "restore", op_restore },
    { "empty_trash", op_empty_trash },
    { "startup_add", op_startup_add },
    { "msg_add", op_msg_add },
    { "msg_list", op_msg_list },
    { "say", op_say },
    { "ask", op_ask },
    { "selection", op_selection },
    { "show", op_show },
    { "answer", op_answer },
    { "msg_set", op_msg_set },
    { "msg_delete", op_msg_set },
    { "msg_closed", op_msg_set },
    { "first_start", op_first_start },
    { "restore_defaults", op_restore_defaults },
    { "setup", op_setup },
    { "vtrash", op_vtrash },
    { "vdelete", op_vdelete },
    { "shred_check", op_shred_check },
    { "vmove", op_vmove },
    { "place", op_place },
    { "subscribe", op_subscribe },
    { "unsubscribe", op_unsubscribe },
    { "resolve", op_resolve },
    { "call", op_resolve },
    { "menu", op_resolve },
    { "menu_select", op_resolve },
    { "settings", op_resolve },
    { "settings_set", op_resolve },
    { "get", op_resolve },
    { "set", op_resolve },
    { "props", op_resolve },
    { "reset", op_resolve },
    { "open", op_resolve },
    { "from_template", op_resolve },
    { "rename", op_resolve },
    { "layout", op_resolve },
    { "arrange", op_resolve },
    { "work_area", op_resolve },
};

static void handle(struct client *c, cv *msg)
{
    int64_t id = 0;
    cv_int(msg, "id", &id);
    const char *op = cv_text(msg, "op");
    if (!op) { reply_error(c, id, "bad request", "missing op"); cv_free(msg); return; }

    for (size_t i = 0; i < sizeof ops / sizeof *ops; i++)
        if (!strcmp(op, ops[i].name)) {
            if (!ops[i].fn(c, id, op, msg)) cv_free(msg);
            return;
        }
    if (!(handle_jobs(c, id, op, msg))) reply_error(c, id, "bad request", "unknown op");
    cv_free(msg);
}

void client_io(int fd, short rev, void *arg)
{
    struct client *c = arg;
    if (c->broken) { client_close(c); return; }   /* (a send failed: closed here, from the loop) */
    if (rev & POLLOUT) client_flush(c);
    if (c->dead || !(rev & (POLLIN | POLLHUP | POLLERR))) return;
    for (;;) {
        if (c->inlen == c->incap) {
            size_t ncap = c->incap ? c->incap * 2 : 4096;
            if (ncap > MAX_FRAME + 4) ncap = MAX_FRAME + 4;
            if (ncap == c->incap) { client_close(c); return; }   /* frame too big */
            unsigned char *n = realloc(c->in, ncap);
            if (!n) { client_close(c); return; }
            c->in = n;
            c->incap = ncap;
        }
        ssize_t r = recv(fd, c->in + c->inlen, c->incap - c->inlen, MSG_DONTWAIT);
        if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) { client_close(c); return; }
        if (r < 0) break;
        c->inlen += (size_t)r;
    }
    size_t o = 0;
    c->refs++;   /* keep c alive while dispatching */
    while (!c->dead && c->inlen - o >= 4) {
        uint32_t n = (uint32_t)c->in[o] << 24 | (uint32_t)c->in[o + 1] << 16 | (uint32_t)c->in[o + 2] << 8 | c->in[o + 3];
        if (n > MAX_FRAME) { client_close(c); break; }
        if (c->inlen - o - 4 < n) break;
        cv msg;
        if (cv_decode(c->in + o + 4, n, &msg) == 0) handle(c, &msg);
        else reply_error(c, 0, "bad request", "malformed message");
        o += 4 + n;
    }
    if (!c->dead && o) {
        memmove(c->in, c->in + o, c->inlen - o);
        c->inlen -= o;
    }
    client_unref(c);
}

void on_accept(int fd, short rev, void *arg)
{
    (void)rev; (void)arg;
    int cfd = accept4(fd, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (cfd < 0) return;
    struct client *c = calloc(1, sizeof *c);
    c->fd = cfd;
    c->refs = 1;
    c->next = clients;
    if (clients) clients->prev = c;
    clients = c;
    osdo_loop_watch_fd(loop, cfd, POLLIN, client_io, c);
}

void on_signal(int fd, short rev, void *arg)
{
    (void)rev; (void)arg;
    struct signalfd_siginfo si;
    ssize_t r = read(fd, &si, sizeof si);
    (void)r;
    log_msg("signal %u: writing pending changes and stopping", si.ssi_signo);
    work_area_save_all();   /* (logout: what the work areas had open, kept with the rest) */
    osd_objects_flush(quit_after_flush, NULL);
}

void on_watchdog(const char *label, double ms, void *user)
{
    (void)user;
    log_msg("watchdog: \"%s\" held the loop for %.1f ms", label, ms);
}
