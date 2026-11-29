/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Undo for jobs (0.8 step 5; v0.8-design 3). Each job the user does is
 * kept in the database's undo history (the last 20, across logins), with
 * what each of its items did: a move or copy (jobs.c: the old path and the
 * new), putting in the Trash Can (the old path and the trash's), a rename
 * (osdd_layout.c), an object made from a template (osdd_open.c).
 *
 *   {op:"undo_peek"} -> {label, count}   (label: "" when there is nothing)
 *   {op:"undo"} -> {label, job, left:[paths]}
 *
 * An undo takes the newest: a move's items moved back under their old
 * names, a copy's copies into the Trash Can (both as jobs, with progress
 * and name clashes as any job's, and not undone in their turn), the
 * Trash Can's items put back, a rename's old name back, a made object
 * into the Trash Can. What changed since (moved again, renamed, deleted)
 * is left, and named. Subscribers to jobs hear {event:"undo", label} when
 * the history changes (the Edit menu's item says what it undoes).
 */
#define _GNU_SOURCE
#include "osdd.h"

#include <sys/stat.h>

static const char *base(const char *p)
{
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static void label_for(const char *kind, const char *src, const char *dest, char **done, size_t n, char *out, size_t on)
{
    char what[300];
    if (n == 1) {
        const char *tab = strchr(done[0], '\t');
        char first[PATH_MAX];
        snprintf(first, sizeof first, "%.*s", tab ? (int)(tab - done[0]) : (int)strlen(done[0]), done[0]);
        snprintf(what, sizeof what, "%s", !strcmp(kind, "made") ? base(tab ? tab + 1 : done[0]) : base(first));
    } else {
        snprintf(what, sizeof what, "%zu objects", n);
    }
    (void)src;
    if (!strcmp(kind, "move") && osd_is_trash_files_dir(dest)) snprintf(out, on, "putting %s in the Trash Can", what);   /* (dragged there) */
    else if (!strcmp(kind, "move")) snprintf(out, on, "move of %s to %s", what, base(dest));
    else if (!strcmp(kind, "copy")) snprintf(out, on, "copy of %s to %s", what, base(dest));
    else if (!strcmp(kind, "trash")) snprintf(out, on, "putting %s in the Trash Can", what);
    else if (!strcmp(kind, "rename")) {
        const char *tab = strchr(done[0], '\t');
        snprintf(out, on, "rename of %s to %s", what, tab ? base(tab + 1) : "");
    } else snprintf(out, on, "making %s", what);
}

static void tell(void)
{
    osd_undo_row r;
    bool any = osd_db_undo_top(db, &r);
    on_undo_changed(any ? r.label : "");
    if (any) free(r.items);
}

void undo_record(const char *kind, const char *src, const char *dest, char **done, size_t n)
{
    if (!n) return;
    size_t len = 1;
    for (size_t i = 0; i < n; i++) len += strlen(done[i]) + 1;
    char *items = malloc(len), *p = items;
    for (size_t i = 0; i < n; i++) p += sprintf(p, "%s\n", done[i]);
    *p = 0;
    char label[300];
    label_for(kind, src, dest, done, n, label, sizeof label);
    osd_db_undo_push(db, kind, label, src, dest, items);
    free(items);
    tell();
}

void undo_record_one(const char *kind, const char *from, const char *to)
{
    char line[2 * PATH_MAX + 2];
    snprintf(line, sizeof line, "%s\t%s", from ? from : "", to);
    char *done[] = { line };
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", to);
    char *sl = strrchr(dir, '/');
    if (sl) *sl = 0;
    if (!strncmp(to, "vobj:", 5)) {   /* a central object (a shadow in a folder keeping none as files) */
        osd_db_undo_push(db, kind, "making a shadow", "", "", line);
        tell();
        return;
    }
    undo_record(kind, dir, dir, done, 1);
}

/* ---- an undo */

struct undo_req {
    struct client *c;
    int64_t id;
    osd_undo_row r;
    bool none;
    /* a job to start (loop): items of `jfolder` (by name) to `jdest` (move) or the Trash Can */
    char jkind[8], jfolder[PATH_MAX], jdest[PATH_MAX];
    char **names, **as;   /* (as: the old names, a move's) */
    size_t nnames;
    char **left;
    size_t nleft;
    char **gone, **gone_from;   /* central objects deleted (loop: forgotten, their folders told) */
    size_t ngone;
    int failed;
};

static void push(char ***arr, size_t *n, const char *s)
{
    *arr = realloc(*arr, (*n + 1) * sizeof **arr);
    (*arr)[(*n)++] = strdup(s);
}

static void parent_of(const char *p, char *out, size_t n)
{
    snprintf(out, n, "%s", p);
    char *s = strrchr(out, '/');
    if (s) *s = 0;
}

static void undo_work(void *arg)
{
    struct undo_req *q = arg;
    if (!osd_db_undo_top(db, &q->r)) { q->none = true; return; }
    const char *k = q->r.kind;
    for (char *l = q->r.items, *nl; l && *l; l = nl + 1) {
        nl = strchr(l, '\n');
        if (nl) *nl = 0;
        char *tab = strchr(l, '\t');
        if (tab) {
            *tab = 0;
            const char *from = l, *to = tab + 1;
            struct stat st;
            bool there = lstat(to, &st) == 0;
            if (!strcmp(k, "move") || !strcmp(k, "copy")) {
                /* (the job: the items now in one folder, the new ones' folder) */
                char dir[PATH_MAX];
                parent_of(to, dir, sizeof dir);
                char back[PATH_MAX];
                parent_of(from, back, sizeof back);
                if (!there || (q->nnames && strcmp(dir, q->jfolder))) push(&q->left, &q->nleft, to);
                else if (!strcmp(k, "move") && lstat(back, &st) != 0) push(&q->left, &q->nleft, to);   /* (its folder gone) */
                else {
                    snprintf(q->jkind, sizeof q->jkind, "%s", !strcmp(k, "move") ? "move" : "trash");
                    snprintf(q->jfolder, sizeof q->jfolder, "%s", dir);
                    snprintf(q->jdest, sizeof q->jdest, "%s", !strcmp(k, "move") ? back : "");
                    push(&q->names, &q->nnames, base(to));
                    q->as = realloc(q->as, q->nnames * sizeof *q->as);
                    q->as[q->nnames - 1] = strdup(base(from));
                }
            } else if (!strcmp(k, "trash")) {
                char out[PATH_MAX];
                if (!there || osd_trash_restore(to, out, sizeof out) != 0) push(&q->left, &q->nleft, from);
            } else if (!strcmp(k, "rename")) {
                if (!there || lstat(from, &st) == 0 || renameat2(AT_FDCWD, to, AT_FDCWD, from, RENAME_NOREPLACE) != 0)
                    push(&q->left, &q->nleft, to);
            } else if (!strcmp(k, "made") && !strncmp(to, "vobj:", 5)) {
                osd_loaded ld, from;
                osd_load(to, false, &ld);
                if (ld.err || !ld.central) push(&q->left, &q->nleft, to);
                else {
                    char fid[OSD_ID_LEN + 8];
                    snprintf(fid, sizeof fid, "id:%s", ld.folder_id);
                    osd_load(fid, false, &from);
                    if (osd_central_delete(ld.id) != 0) push(&q->left, &q->nleft, to);
                    else {
                        push(&q->gone, &q->ngone, to + 5);
                        q->gone_from = realloc(q->gone_from, q->ngone * sizeof *q->gone_from);
                        q->gone_from[q->ngone - 1] = strdup(from.err ? "" : from.path);
                    }
                    osd_loaded_free(&from);
                }
                osd_loaded_free(&ld);
            } else if (!strcmp(k, "made")) {
                char out[PATH_MAX];
                if (!there || osd_trash(to, out, sizeof out) != 0) push(&q->left, &q->nleft, to);
            }
        }
        if (!nl) break;
    }
    osd_db_undo_drop(db, q->r.seq);
}

static void undo_done(void *arg)
{
    struct undo_req *q = arg;
    int64_t jid = -1;
    char err[128] = "";
    for (size_t i = 0; i < q->ngone; i++) {
        osd_central_forget(q->gone[i]);
        if (q->gone_from[i][0]) on_central_change(q->gone_from[i], q->gone[i], 'd');
        free(q->gone[i]);
        free(q->gone_from[i]);
    }
    free(q->gone);
    free(q->gone_from);
    if (q->nnames) {
        int64_t sel = osd_select(q->jfolder, false, (const char *const *)q->names, q->nnames);
        if (sel >= 0)
            jid = osd_job_start_undo(q->jkind, sel, q->jdest, (const char *const *)q->names, (const char *const *)q->as,
                                     !strcmp(q->jkind, "move") ? q->nnames : 0, true, err, sizeof err);
        if (jid < 0) for (size_t i = 0; i < q->nnames; i++) {
            char p[PATH_MAX * 2];
            snprintf(p, sizeof p, "%s/%s", q->jfolder, q->names[i]);
            push(&q->left, &q->nleft, p);
        }
    }
    if (!q->c->dead) {
        if (q->none) reply_error(q->c, q->id, "nothing", "There is nothing to undo.");
        else {
            cbuf b;
            cb_init(&b);
            cb_map(&b, 3);
            cb_text(&b, "id"); cb_int(&b, q->id);
            cb_text(&b, "ok"); cb_bool(&b, true);
            cb_text(&b, "result");
            cb_map(&b, 5);
            cb_text(&b, "label"); cb_text(&b, q->r.label);
            cb_text(&b, "job"); cb_int(&b, jid);
            cb_text(&b, "kind"); cb_text(&b, jid >= 0 ? q->jkind : "");
            cb_text(&b, "dest"); cb_text(&b, jid >= 0 ? q->jdest : "");
            cb_text(&b, "left"); cb_array(&b, q->nleft);
            for (size_t i = 0; i < q->nleft; i++) cb_text(&b, q->left[i]);
            send_frame(q->c, &b);
            cb_free(&b);
        }
    }
    if (!q->none) tell();
    for (size_t i = 0; i < q->nnames; i++) { free(q->names[i]); free(q->as[i]); }
    for (size_t i = 0; i < q->nleft; i++) free(q->left[i]);
    free(q->names);
    free(q->as);
    free(q->left);
    free(q->r.items);
    client_unref(q->c);
    free(q);
}

static bool undo_busy;   /* (one at a time: two at once would take the same) */

static void undo_done_once(void *arg)
{
    undo_busy = false;
    undo_done(arg);
}

bool op_undo(struct client *c, int64_t id, const char *op, cv *msg)
{
    (void)msg;
    if (!strcmp(op, "undo_peek")) {
        osd_undo_row r;
        bool any = osd_db_undo_top(db, &r);
        cbuf b;
        cb_init(&b);
        cb_map(&b, 3);
        cb_text(&b, "id"); cb_int(&b, id);
        cb_text(&b, "ok"); cb_bool(&b, true);
        cb_text(&b, "result");
        cb_map(&b, 2);
        cb_text(&b, "label"); cb_text(&b, any ? r.label : "");
        cb_text(&b, "count"); cb_int(&b, osd_db_undo_count(db));
        send_frame(c, &b);
        cb_free(&b);
        if (any) free(r.items);
        return false;
    }
    if (undo_busy) { reply_error(c, id, "busy", "An undo is under way."); return false; }
    undo_busy = true;
    struct undo_req *q = calloc(1, sizeof *q);
    q->c = c; c->refs++;
    q->id = id;
    osdo_defer(loop, "undo", undo_work, undo_done_once, q);
    return false;
}
