/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Find: objects by name under a folder (find.h). */
#define _GNU_SOURCE
#include "find.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "findidx.h"
#include "objects.h"
#include "osdo.h"
#include "OsdObject.h"

#define BATCH 64
#define BATCH_MS 150
#define MAX_DEPTH 64

struct find {
    struct find *next;            /* the running searches (loop thread) */
    int64_t id;
    char folder[PATH_MAX];
    char pattern[256];
    bool subfolders;
    osd_find_kind kind;
    size_t limit;
    osd_find_fn fn;
    void *arg;
    atomic_bool cancel;
    /* 0.8: a class (its subclasses too), a setting (its keys, as
     * "Class.key", from the name or label asked for) and its value */
    char cls[64];
    char **keys;
    size_t nkeys;
    char value[256];
    bool use_index, indexed;
};

struct batch {
    struct find *f;
    char **paths, **titles, **classes, **origs;   /* origs: a central shadow's original's ID (its title, on the loop) */
    const char **types;
    int64_t *sizes, *mtimes;
    size_t n, cap;
    bool done, truncated, indexed;
    uint64_t scanned;
    int err;
};

static osdo_loop *loop;
static struct find *running;
static int64_t next_id = 1;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t idle = PTHREAD_COND_INITIALIZER;
static int threads;               /* search threads still running */

bool osd_find_match(const char *name, const char *pattern)
{
    if (!*pattern) return true;
    if (strpbrk(pattern, "*?[")) return fnmatch(pattern, name, FNM_CASEFOLD | FNM_PERIOD) == 0;
    return strcasestr(name, pattern) != NULL;
}

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* ------------------------------------------------------------ loop side */

static void batch_free(struct batch *b)
{
    for (size_t i = 0; i < b->n; i++) { free(b->paths[i]); free(b->titles[i]); free(b->classes[i]); free(b->origs[i]); }
    free(b->origs);
    free(b->paths);
    free(b->titles);
    free(b->classes);
    free(b->types);
    free(b->sizes);
    free(b->mtimes);
    free(b);
}

static void deliver(void *arg)
{
    struct batch *b = arg;
    struct find *f = b->f;
    /* a central shadow: its original's own title, if it is in memory (as
     * the desktop shows it: "My System - host") */
    for (size_t i = 0; i < b->n; i++) {
        sobj *so = b->origs[i] ? osd_sobj_by_id(b->origs[i]) : NULL;
        char *t = so && so->o ? OsdObject_osdQueryTitle(so->o) : NULL;
        if (t && *t) { free(b->titles[i]); b->titles[i] = t; }
        else free(t);
    }
    osd_found *items = calloc(b->n ? b->n : 1, sizeof *items);
    for (size_t i = 0; i < b->n; i++) items[i] = (osd_found){ b->paths[i], b->types[i], b->sizes[i], b->mtimes[i], b->titles[i], b->classes[i] };
    f->fn(f->arg, f->id, items, b->n, b->done, b->scanned, b->truncated, b->err, b->indexed);
    free(items);
    if (b->done) {
        for (struct find **p = &running; *p; p = &(*p)->next)
            if (*p == f) { *p = f->next; break; }
        for (size_t i = 0; i < f->nkeys; i++) free(f->keys[i]);
        free(f->keys);
        free(f);
    }
    batch_free(b);
}

bool osd_find_cancel(int64_t id)
{
    for (struct find *f = running; f; f = f->next)
        if (f->id == id) { atomic_store(&f->cancel, true); return true; }
    return false;
}

/* ---------------------------------------------------------- the thread */

struct walk {
    struct find *f;
    struct batch *b;
    double last_post;
    uint64_t scanned;
    size_t found;
};

static struct batch *batch_new(struct find *f)
{
    struct batch *b = calloc(1, sizeof *b);
    b->f = f;
    return b;
}

static void post(struct walk *w, bool done)
{
    w->b->scanned = w->scanned;
    w->b->done = done;
    osdo_loop_post(loop, OSDO_Q_RESULTS, "find results", deliver, w->b);
    w->b = done ? NULL : batch_new(w->f);
    w->last_post = now_ms();
}

static void add2(struct walk *w, const char *path, const char *type, int64_t size, int64_t mtime, const char *title, const char *cls)
{
    struct batch *b = w->b;
    if (b->n == b->cap) {
        b->cap = b->cap ? b->cap * 2 : BATCH;
        b->paths = realloc(b->paths, b->cap * sizeof *b->paths);
        b->titles = realloc(b->titles, b->cap * sizeof *b->titles);
        b->classes = realloc(b->classes, b->cap * sizeof *b->classes);
        b->origs = realloc(b->origs, b->cap * sizeof *b->origs);
        b->types = realloc(b->types, b->cap * sizeof *b->types);
        b->sizes = realloc(b->sizes, b->cap * sizeof *b->sizes);
        b->mtimes = realloc(b->mtimes, b->cap * sizeof *b->mtimes);
    }
    b->paths[b->n] = strdup(path);
    b->titles[b->n] = title && *title ? strdup(title) : NULL;
    b->classes[b->n] = cls && *cls ? strdup(cls) : NULL;
    b->origs[b->n] = NULL;
    b->sizes[b->n] = size;
    b->mtimes[b->n] = mtime;
    b->types[b->n++] = type;
    w->found++;
    if (b->n >= BATCH) post(w, false);
}

static bool stopped(struct walk *w)
{
    if (atomic_load(&w->f->cancel)) return true;
    if (w->found >= w->f->limit) { w->b->truncated = true; return true; }
    return false;
}

/* ---- what matches (the walk, the index and central objects alike) */

static bool is_sub(const char *have, const char *want)
{
    osdo_class *h = osdo_find_class(have), *w = osdo_find_class(want);
    if (!h || !w) return !strcasecmp(have, want);
    return osdo_subclass_of(h, w);
}

static bool truthy_eq(const char *have, const char *want)
{
    if (!strcasecmp(have, want)) return true;
    bool on = !strcasecmp(want, "yes") || !strcasecmp(want, "on") || !strcasecmp(want, "true");
    bool off = !strcasecmp(want, "no") || !strcasecmp(want, "off") || !strcasecmp(want, "false");
    return (on && !strcmp(have, "1")) || (off && !strcmp(have, "0"));
}

/* "Class.key=value" lines: one of the keys asked for, with the value (any, if none asked) */
static bool setting_ok(struct find *f, const char *settings)
{
    if (!f->nkeys) return true;
    for (const char *l = settings ? settings : "", *n; *l; l = n + 1) {
        n = strchr(l, '\n');
        if (!n) n = l + strlen(l);
        const char *dot = memchr(l, '.', (size_t)(n - l)), *eq = memchr(l, '=', (size_t)(n - l));
        if (dot && eq && dot < eq) {
            for (size_t k = 0; k < f->nkeys; k++) {
                size_t kl = strlen(f->keys[k]);
                if ((size_t)(eq - dot - 1) != kl || strncasecmp(dot + 1, f->keys[k], kl)) continue;
                char v[300];
                snprintf(v, sizeof v, "%.*s", (int)(n - eq - 1), eq + 1);
                if (!f->value[0] || truthy_eq(v, f->value)) return true;
            }
        }
        if (!*n) break;
    }
    return false;
}

static bool deep(struct find *f) { return f->cls[0] || f->nkeys || f->kind == OSD_FIND_PROGRAM; }

/* type: folder file link mount other object; cls, title, settings may be NULL (unknown yet) */
static bool rest_ok(struct find *f, const char *type, const char *cls, const char *settings)
{
    if (f->kind == OSD_FIND_FOLDER && strcmp(type, "folder") && strcmp(type, "mount")) return false;
    if (f->kind == OSD_FIND_FILE && strcmp(type, "file")) return false;
    if (f->kind == OSD_FIND_PROGRAM && !(cls && is_sub(cls, "OsdProgram"))) return false;
    if (f->cls[0] && !(cls && is_sub(cls, f->cls))) return false;
    return setting_ok(f, settings);
}

static bool named(struct find *f, const char *name, const char *title)
{
    if (!f->pattern[0]) return true;
    return (name && osd_find_match(name, f->pattern)) || (title && *title && osd_find_match(title, f->pattern));
}

static void walk_dir(struct walk *w, const char *dir, int depth)
{
    DIR *d = opendir(dir);
    if (!d) {
        if (!depth) w->b->err = errno;
        return;
    }
    struct find *f = w->f;
    bool hidden_too = f->pattern[0] == '.';
    /* Subfolders after the folder's own entries: nearer matches first. */
    char **subs = NULL;
    size_t nsubs = 0, capsubs = 0;
    struct dirent *e;
    while ((e = readdir(d)) && !stopped(w)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (e->d_name[0] == '.' && !hidden_too) continue;
        w->scanned++;
        unsigned char t = e->d_type;
        struct stat st;
        bool have_st = false;
        if (t == DT_UNKNOWN && fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
            have_st = true;
            t = S_ISDIR(st.st_mode) ? DT_DIR : S_ISREG(st.st_mode) ? DT_REG : S_ISLNK(st.st_mode) ? DT_LNK : DT_UNKNOWN;
        }
        char path[PATH_MAX];
        if ((size_t)snprintf(path, sizeof path, "%s/%s", strcmp(dir, "/") ? dir : "", e->d_name) >= sizeof path) continue;
        const char *type = t == DT_DIR ? "folder" : t == DT_REG ? "file" : t == DT_LNK ? "link" : "other";
        bool by_name = named(f, e->d_name, NULL);
        /* its title, class and settings: when asked for, or its title may match */
        osd_find_info fi = { 0 };
        bool info = deep(f) || (!by_name && f->pattern[0]);
        if (info) osd_find_info_read(path, t, &fi);
        if ((by_name || named(f, NULL, fi.title)) && (info ? rest_ok(f, type, fi.cls, fi.settings) : rest_ok(f, type, NULL, NULL))) {
            if (!have_st) have_st = fstatat(dirfd(d), e->d_name, &st, AT_SYMLINK_NOFOLLOW) == 0;
            add2(w, path, type, have_st ? (int64_t)st.st_size : 0, have_st ? (int64_t)st.st_mtime : 0, fi.title, info ? fi.cls : NULL);
        }
        free(fi.settings);
        if (f->subfolders && t == DT_DIR && depth < MAX_DEPTH) {
            if (nsubs == capsubs) {
                capsubs = capsubs ? capsubs * 2 : 16;
                subs = realloc(subs, capsubs * sizeof *subs);
            }
            subs[nsubs++] = strdup(path);
        }
        if (w->b->n && now_ms() - w->last_post > BATCH_MS) post(w, false);
    }
    closedir(d);
    for (size_t i = 0; i < nsubs; i++) {
        if (!stopped(w)) walk_dir(w, subs[i], depth + 1);
        free(subs[i]);
    }
    free(subs);
}

/* ---- from the index (0.8): no walk */

static bool idx_one(const osd_idx_row *r, void *user)
{
    struct walk *w = user;
    struct find *f = w->f;
    if (stopped(w)) return false;
    w->scanned++;
    const char *base = strrchr(r->path, '/');
    base = base ? base + 1 : r->path;
    /* (a constant: the row's own text goes with the next row) */
    const char *type = !strcmp(r->type, "folder") || !strcmp(r->type, "mount") ? "folder" : !strcmp(r->type, "file") ? "file"
                       : !strcmp(r->type, "link") ? "link" : "other";
    if (named(f, base, r->title) && rest_ok(f, r->type, r->cls, r->settings))
        add2(w, r->path, type, r->size, r->mtime, r->title, r->cls);
    if (w->b->n && now_ms() - w->last_post > BATCH_MS) post(w, false);
    return true;
}

/* ---- central objects (no file: a shadow on the desktop, a connection):
 * those of the folders searched, by their titles */

static osd_db *fdb;

struct cwalk { struct walk *w; char (*fid)[OSD_ID_LEN + 1]; char **fpath; size_t n; };

static const char *folder_path(struct cwalk *c, const char *folder_id)
{
    for (size_t i = 0; i < c->n; i++) if (!strcmp(c->fid[i], folder_id)) return c->fpath[i];
    char t[OSD_ID_LEN + 8];
    snprintf(t, sizeof t, "id:%s", folder_id);
    osd_loaded ld;
    osd_load(t, false, &ld);
    c->fid = realloc(c->fid, (c->n + 1) * sizeof *c->fid);
    c->fpath = realloc(c->fpath, (c->n + 1) * sizeof *c->fpath);
    snprintf(c->fid[c->n], OSD_ID_LEN + 1, "%s", folder_id);
    c->fpath[c->n] = strdup(!ld.err && !ld.central ? ld.path : "");
    osd_loaded_free(&ld);
    return c->fpath[c->n++];
}

static void central_one(const char *vol, const char *id, const char *folder_id, void *user)
{
    (void)vol;
    struct cwalk *c = user;
    struct walk *w = c->w;
    struct find *f = w->f;
    if (stopped(w) || f->kind == OSD_FIND_FOLDER || f->kind == OSD_FIND_FILE) return;
    const char *fp = folder_path(c, folder_id);
    size_t rl = strlen(f->folder);
    if (!fp[0]) return;
    bool in = f->subfolders ? !strncmp(fp, f->folder, rl) && (fp[rl] == '/' || !fp[rl] || !strcmp(f->folder, "/")) : !strcmp(fp, f->folder);
    if (!in) return;
    w->scanned++;
    char t[OSD_ID_LEN + 8];
    snprintf(t, sizeof t, "vobj:%s", id);
    osd_loaded ld;
    osd_load(t, false, &ld);
    if (ld.err) { osd_loaded_free(&ld); return; }
    char title[256] = "", *settings = NULL;
    size_t sl = 0;
    for (int i = 0; i < ld.nc; i++) {
        if (!strcmp(ld.c[i].cls, "Objectspace")) continue;
        for (size_t k = 0; k < ld.c[i].props.n; k++) {
            const osd_prop *p = &ld.c[i].props.p[k];
            if (!strcmp(ld.c[i].cls, "OsdObject") && !strcmp(p->key, "title") && p->type == 's')
                snprintf(title, sizeof title, "%.*s", (int)(p->len < 255 ? p->len : 255), (const char *)p->val);
            if (p->type != 's' && p->type != 'i' && p->type != 'b') continue;
            char v[300], line[512];
            if (p->type == 's') snprintf(v, sizeof v, "%.*s", (int)(p->len < 290 ? p->len : 290), (const char *)p->val);
            else if (p->type == 'i' && p->len == 8) { int64_t x; memcpy(&x, p->val, 8); snprintf(v, sizeof v, "%lld", (long long)x); }
            else snprintf(v, sizeof v, "%d", p->len && p->val[0] ? 1 : 0);
            int n = snprintf(line, sizeof line, "%s.%s=%s\n", ld.c[i].cls, p->key, v);
            if (n > 0 && (size_t)n < sizeof line) { settings = realloc(settings, sl + (size_t)n + 1); memcpy(settings + sl, line, (size_t)n + 1); sl += (size_t)n; }
        }
    }
    if (!title[0] && ld.shadow_of[0]) {   /* a shadow: titled as its original */
        char o[OSD_ID_LEN + 8];
        snprintf(o, sizeof o, "id:%s", ld.shadow_of);
        osd_loaded orig;
        osd_load(o, false, &orig);
        /* one of Objectspace's own folders (the Trash Can, ...): its class's title */
        char *sc = NULL;
        for (int i = 0; !orig.err && i < orig.nc && !sc; i++)
            if (!strcmp(orig.c[i].cls, "Objectspace")) osd_props_str(&orig.c[i].props, "class", &sc);
        osdo_class *k = sc ? osdo_find_class(sc) : NULL;
        char *ct = k ? OsdObject_osdclsQueryTitle(k) : NULL;
        if (ct && *ct) snprintf(title, sizeof title, "%s", ct);
        else if (!orig.err && orig.path[0]) { const char *b = strrchr(orig.path, '/'); snprintf(title, sizeof title, "%s", b ? b + 1 : orig.path); }
        free(ct);
        free(sc);
        osd_loaded_free(&orig);
    }
    if (named(f, NULL, title[0] ? title : NULL) && rest_ok(f, "object", ld.obj_class, settings)) {
        char path[PATH_MAX + 64];
        snprintf(path, sizeof path, "%s/\x01vobj:%s", fp, id);   /* (its folder, and its address after \x01) */
        add2(w, path, "object", 0, 0, title, ld.obj_class);
        if (ld.shadow_of[0]) w->b->origs[w->b->n - 1] = strdup(ld.shadow_of);
    }
    free(settings);
    osd_loaded_free(&ld);
}

static void *thread_main(void *arg)
{
    struct find *f = arg;
    struct walk w = { .f = f, .b = batch_new(f), .last_post = now_ms() };
    /* from the index where it has the folder (not for a hidden name: it has none) */
    if (f->use_index && f->pattern[0] != '.' && osd_findidx_covers(f->folder)) {
        f->indexed = true;
        osd_findidx_each(f->folder, f->subfolders, idx_one, &w);
    } else {
        walk_dir(&w, f->folder, 0);
    }
    if (fdb && !stopped(&w)) {
        struct cwalk c = { &w, NULL, NULL, 0 };
        osd_db_vobj_folders(fdb, central_one, &c);
        for (size_t i = 0; i < c.n; i++) free(c.fpath[i]);
        free(c.fid);
        free(c.fpath);
    }
    w.b->indexed = f->indexed;
    post(&w, true);
    pthread_mutex_lock(&mu);
    if (--threads == 0) pthread_cond_broadcast(&idle);
    pthread_mutex_unlock(&mu);
    return NULL;
}

int64_t osd_find_start(const char *folder, const char *pattern, bool subfolders, osd_find_kind kind, size_t limit,
                       osd_find_fn fn, void *arg)
{
    return osd_find_start2(folder, pattern, subfolders, kind, limit, NULL, fn, arg);
}

/* A setting asked for by its name or its label ("view", "Default view"):
 * the property names it may be, from every class (loop thread: the
 * registry) */
static void resolve_keys(struct find *f, const char *term)
{
    f->keys = calloc(1, sizeof *f->keys);
    f->keys[f->nkeys++] = strdup(term);
    for (size_t c = 0; c < osdo_class_count(); c++) {
        osdo_class *k = osdo_class_at(c);
        for (size_t i = 0; k && i < k->nprops; i++) {
            const osdo_property_def *p = &k->props[i];
            if (!p->label || strcasecmp(p->label, term)) continue;
            bool have = false;
            for (size_t j = 0; j < f->nkeys && !have; j++) have = !strcmp(f->keys[j], p->name);
            if (!have) { f->keys = realloc(f->keys, (f->nkeys + 1) * sizeof *f->keys); f->keys[f->nkeys++] = strdup(p->name); }
        }
    }
}

int64_t osd_find_start2(const char *folder, const char *pattern, bool subfolders, osd_find_kind kind, size_t limit,
                        const osd_find_more *more, osd_find_fn fn, void *arg)
{
    struct find *f = calloc(1, sizeof *f);
    f->use_index = !more || more->use_index;
    if (more && more->cls && *more->cls) snprintf(f->cls, sizeof f->cls, "%s", more->cls);
    if (more && more->setting && *more->setting) resolve_keys(f, more->setting);
    if (more && more->value) snprintf(f->value, sizeof f->value, "%s", more->value);
    f->id = next_id++;
    snprintf(f->folder, sizeof f->folder, "%s", folder);
    snprintf(f->pattern, sizeof f->pattern, "%s", pattern ? pattern : "");
    f->subfolders = subfolders;
    f->kind = kind;
    f->limit = limit ? limit : 1000;
    f->fn = fn;
    f->arg = arg;
    atomic_init(&f->cancel, false);
    f->next = running;
    running = f;
    pthread_t th;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_mutex_lock(&mu);
    threads++;
    pthread_mutex_unlock(&mu);
    if (pthread_create(&th, &at, thread_main, f)) {
        pthread_mutex_lock(&mu);
        threads--;
        pthread_mutex_unlock(&mu);
        /* no thread: the search ends at once, empty */
        struct batch *b = batch_new(f);
        b->done = true;
        b->err = EAGAIN;
        osdo_loop_post(loop, OSDO_Q_RESULTS, "find results", deliver, b);
    }
    pthread_attr_destroy(&at);
    return f->id;
}

void osd_find_init(osdo_loop *l, osd_db *d) { loop = l; fdb = d; }

void osd_find_shutdown(void)
{
    for (struct find *f = running; f; f = f->next) atomic_store(&f->cancel, true);
    pthread_mutex_lock(&mu);
    while (threads) pthread_cond_wait(&idle, &mu);
    pthread_mutex_unlock(&mu);
}
