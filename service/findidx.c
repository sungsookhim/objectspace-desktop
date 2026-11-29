/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Find's index (findidx.h). */
#define _GNU_SOURCE
#include "findidx.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <sqlite3.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/xattr.h>
#include <time.h>
#include <unistd.h>

#include "attrs.h"
#include "objects.h"

/* ------------------------------------------------- an entry's own facts */

static void add_setting(char **s, size_t *len, const char *cls, const osd_prop *p)
{
    char v[300];
    if (p->type == 's') snprintf(v, sizeof v, "%.*s", (int)(p->len < 290 ? p->len : 290), (const char *)p->val);
    else if (p->type == 'i' && p->len == 8) { int64_t x; memcpy(&x, p->val, 8); snprintf(v, sizeof v, "%lld", (long long)x); }
    else if (p->type == 'b' && p->len >= 1) snprintf(v, sizeof v, "%d", p->val[0] ? 1 : 0);
    else return;
    for (char *q = v; *q; q++) if (*q == '\n') *q = ' ';
    char line[512];
    int n = snprintf(line, sizeof line, "%s.%s=%s\n", cls, p->key, v);
    if (n <= 0 || (size_t)n >= sizeof line) return;
    *s = realloc(*s, *len + (size_t)n + 1);
    memcpy(*s + *len, line, (size_t)n + 1);
    *len += (size_t)n;
}

void osd_find_info_read(const char *path, unsigned char t, osd_find_info *out)
{
    memset(out, 0, sizeof *out);
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t bl = strlen(base);
    bool desktop = bl > 8 && !strcmp(base + bl - 8, ".desktop"), osdobj = bl > 7 && !strcmp(base + bl - 7, ".osdobj");
    snprintf(out->cls, sizeof out->cls, "%s", t == DT_DIR ? "OsdFolder" : desktop ? "OsdProgram" : t == DT_REG ? "OsdDataFile" : "OsdFileSystem");
    if (t == DT_REG && !desktop) {
        struct stat st;
        if (stat(path, &st) == 0 && (st.st_mode & 0111)) snprintf(out->cls, sizeof out->cls, "OsdProgram");
    }
    /* Objectspace's own state only where there is some (one call to know):
     * its attributes, or an abstract object's file */
    char names[2048];
    ssize_t nl = t == DT_LNK ? -1 : llistxattr(path, names, sizeof names);
    bool ours = desktop || osdobj;
    for (ssize_t o = 0; nl > 0 && o < nl && !ours; o += (ssize_t)strlen(names + o) + 1) ours = !strncmp(names + o, OSD_ATTR_PREFIX, strlen(OSD_ATTR_PREFIX));
    if (!ours) return;
    osd_loaded ld;
    osd_load(path, false, &ld);
    if (ld.err) { osd_loaded_free(&ld); return; }
    if (ld.obj_class[0]) snprintf(out->cls, sizeof out->cls, "%s", ld.obj_class);
    if (ld.desk_name[0]) snprintf(out->title, sizeof out->title, "%s", ld.desk_name);
    size_t len = 0;
    for (int i = 0; i < ld.nc; i++) {
        if (!strcmp(ld.c[i].cls, "Objectspace")) {   /* a special folder's class */
            char *v = NULL;
            if (osd_props_str(&ld.c[i].props, "class", &v) && v && *v) snprintf(out->cls, sizeof out->cls, "%s", v);
            free(v);
            continue;
        }
        for (size_t k = 0; k < ld.c[i].props.n; k++) {
            const osd_prop *p = &ld.c[i].props.p[k];
            if (!strcmp(ld.c[i].cls, "OsdObject") && !strcmp(p->key, "title") && p->type == 's')
                snprintf(out->title, sizeof out->title, "%.*s", (int)(p->len < 255 ? p->len : 255), (const char *)p->val);
            add_setting(&out->settings, &len, ld.c[i].cls, p);
        }
    }
    osd_loaded_free(&ld);
}

/* ---------------------------------------------------------- the database */

static sqlite3 *h;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;   /* the connection */
static pthread_mutex_t cmu = PTHREAD_MUTEX_INITIALIZER;  /* roots, wake */
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;
static pthread_t th;
static bool running, quit, refresh_now;
static char **roots;
static size_t nroots;
static char **ready;      /* roots whose first pass is done */
static size_t nready;
static char **touched;
static size_t ntouched;
static uint64_t passes;
static int interval = 60;
static int delay = 20;   /* (the first pass a while after osdd starts: a login, a test, is not slowed) */

static void exec(const char *sql)
{
    char *m = NULL;
    if (sqlite3_exec(h, sql, NULL, NULL, &m) != SQLITE_OK) { fprintf(stderr, "osdd: find index: %s\n", m ? m : "?"); sqlite3_free(m); }
}

static bool is_ready(const char *root)
{
    for (size_t i = 0; i < nready; i++) if (!strcmp(ready[i], root)) return true;
    return false;
}

static bool under(const char *path, const char *root)
{
    size_t l = strlen(root);
    return !strncmp(path, root, l) && (path[l] == '/' || !path[l] || (l == 1 && root[0] == '/'));
}

bool osd_findidx_covers(const char *folder)
{
    pthread_mutex_lock(&cmu);
    bool yes = false;
    for (size_t i = 0; i < nroots && !yes; i++) yes = under(folder, roots[i]) && is_ready(roots[i]);
    pthread_mutex_unlock(&cmu);
    return yes;
}

/* ------------------------------------------------------------- a pass */

struct pass { sqlite3_stmt *del_dir, *ins, *dir_get, *dir_put, *subdirs, *del_tree, *del_dirs_tree; int in_tx; };

static void tx_tick(struct pass *p, int n)
{
    p->in_tx += n;
    if (p->in_tx >= 2000) { exec("COMMIT"); exec("BEGIN"); p->in_tx = 0; }
}

/* What is under `path` forgotten (a folder gone). */
static void forget_tree(struct pass *p, const char *path)
{
    char hi[PATH_MAX + 2];
    snprintf(hi, sizeof hi, "%s0", path);   /* ('0' follows '/') */
    char lo[PATH_MAX + 2];
    snprintf(lo, sizeof lo, "%s/", path);
    sqlite3_bind_text(p->del_tree, 1, lo, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(p->del_tree, 2, hi, -1, SQLITE_TRANSIENT);
    sqlite3_step(p->del_tree);
    sqlite3_reset(p->del_tree);
    sqlite3_bind_text(p->del_dirs_tree, 1, path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(p->del_dirs_tree, 2, lo, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(p->del_dirs_tree, 3, hi, -1, SQLITE_TRANSIENT);
    sqlite3_step(p->del_dirs_tree);
    sqlite3_reset(p->del_dirs_tree);
}

static void put_entry(struct pass *p, const char *dir, const char *name, unsigned char t, const struct stat *st)
{
    char path[PATH_MAX];
    if ((size_t)snprintf(path, sizeof path, "%s/%s", strcmp(dir, "/") ? dir : "", name) >= sizeof path) return;
    osd_find_info fi;
    osd_find_info_read(path, t, &fi);
    sqlite3_bind_text(p->ins, 1, path, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(p->ins, 2, dir, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(p->ins, 3, name, -1, SQLITE_TRANSIENT);
    /* (a folder another file system is mounted on: "mount", listed, not walked into) */
    const char *ty = t == DT_DIR ? "folder" : t == DT_REG ? "file" : t == DT_LNK ? "link" : st && S_ISDIR(st->st_mode) ? "mount" : "other";
    sqlite3_bind_text(p->ins, 4, ty, -1, SQLITE_STATIC);
    sqlite3_bind_int64(p->ins, 5, st ? (int64_t)st->st_size : 0);
    sqlite3_bind_int64(p->ins, 6, st ? (int64_t)st->st_mtime : 0);
    sqlite3_bind_text(p->ins, 7, fi.title, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(p->ins, 8, fi.cls, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(p->ins, 9, fi.settings ? fi.settings : "", -1, SQLITE_TRANSIENT);
    sqlite3_step(p->ins);
    sqlite3_reset(p->ins);
    free(fi.settings);
    tx_tick(p, 1);
}

static bool want_quit(void)
{
    pthread_mutex_lock(&cmu);
    bool q = quit;
    pthread_mutex_unlock(&cmu);
    return q;
}

/* A folder: read again if its modification time changed (or never read);
 * then its subfolders, as the index knows them. */
static void pass_dir(struct pass *p, const char *dir, int depth)
{
    if (depth > 64 || want_quit()) return;
    struct stat st;
    if (lstat(dir, &st) < 0 || !S_ISDIR(st.st_mode)) { forget_tree(p, dir); return; }
    int64_t mt = (int64_t)st.st_mtim.tv_sec * 1000000000 + st.st_mtim.tv_nsec, known = -1;
    sqlite3_bind_text(p->dir_get, 1, dir, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(p->dir_get) == SQLITE_ROW) known = sqlite3_column_int64(p->dir_get, 0);
    sqlite3_reset(p->dir_get);
    char **subs = NULL;
    size_t nsubs = 0;
    if (known != mt) {
        /* its entries again: the old ones out, folders gone forgotten with
         * what was in them */
        sqlite3_bind_text(p->subdirs, 1, dir, -1, SQLITE_TRANSIENT);
        char **old = NULL;
        size_t nold = 0;
        while (sqlite3_step(p->subdirs) == SQLITE_ROW) {
            old = realloc(old, (nold + 1) * sizeof *old);
            old[nold++] = strdup((const char *)sqlite3_column_text(p->subdirs, 0));
        }
        sqlite3_reset(p->subdirs);
        sqlite3_bind_text(p->del_dir, 1, dir, -1, SQLITE_TRANSIENT);
        sqlite3_step(p->del_dir);
        sqlite3_reset(p->del_dir);
        DIR *d = opendir(dir);
        struct dirent *e;
        while (d && (e = readdir(d))) {
            if (e->d_name[0] == '.') continue;   /* hidden names: not indexed (a search for one walks) */
            unsigned char t = e->d_type;
            struct stat es;
            bool have = fstatat(dirfd(d), e->d_name, &es, AT_SYMLINK_NOFOLLOW) == 0;
            if (t == DT_UNKNOWN && have) t = S_ISDIR(es.st_mode) ? DT_DIR : S_ISREG(es.st_mode) ? DT_REG : S_ISLNK(es.st_mode) ? DT_LNK : DT_UNKNOWN;
            if (t == DT_DIR && have && es.st_dev != st.st_dev) t = DT_UNKNOWN;   /* (another file system mounted here: not walked into) */
            put_entry(p, dir, e->d_name, t, have ? &es : NULL);
            if (t == DT_DIR) {
                subs = realloc(subs, (nsubs + 1) * sizeof *subs);
                char sp[PATH_MAX];
                snprintf(sp, sizeof sp, "%s/%s", strcmp(dir, "/") ? dir : "", e->d_name);
                subs[nsubs++] = strdup(sp);
            }
        }
        if (d) closedir(d);
        for (size_t i = 0; i < nold; i++) {
            bool still = false;
            for (size_t k = 0; k < nsubs && !still; k++) still = !strcmp(old[i], subs[k]);
            if (!still) forget_tree(p, old[i]);
            free(old[i]);
        }
        free(old);
        sqlite3_bind_text(p->dir_put, 1, dir, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(p->dir_put, 2, mt);
        sqlite3_step(p->dir_put);
        sqlite3_reset(p->dir_put);
        tx_tick(p, 1);
    } else {
        sqlite3_bind_text(p->subdirs, 1, dir, -1, SQLITE_TRANSIENT);
        while (sqlite3_step(p->subdirs) == SQLITE_ROW) {
            subs = realloc(subs, (nsubs + 1) * sizeof *subs);
            subs[nsubs++] = strdup((const char *)sqlite3_column_text(p->subdirs, 0));
        }
        sqlite3_reset(p->subdirs);
    }
    for (size_t i = 0; i < nsubs; i++) {
        pass_dir(p, subs[i], depth + 1);
        free(subs[i]);
    }
    free(subs);
}

static void prepare(struct pass *p)
{
    sqlite3_prepare_v2(h, "DELETE FROM entries WHERE dir=?", -1, &p->del_dir, NULL);
    sqlite3_prepare_v2(h, "INSERT OR REPLACE INTO entries(path,dir,name,type,size,mtime,title,cls,settings) VALUES(?,?,?,?,?,?,?,?,?)",
                       -1, &p->ins, NULL);
    sqlite3_prepare_v2(h, "SELECT mtime FROM dirs WHERE path=?", -1, &p->dir_get, NULL);
    sqlite3_prepare_v2(h, "INSERT OR REPLACE INTO dirs(path,mtime) VALUES(?,?)", -1, &p->dir_put, NULL);
    sqlite3_prepare_v2(h, "SELECT path FROM entries WHERE dir=? AND type='folder'", -1, &p->subdirs, NULL);
    sqlite3_prepare_v2(h, "DELETE FROM entries WHERE path>=? AND path<?", -1, &p->del_tree, NULL);
    sqlite3_prepare_v2(h, "DELETE FROM dirs WHERE path=? OR (path>=? AND path<?)", -1, &p->del_dirs_tree, NULL);
}

static void finalize(struct pass *p)
{
    sqlite3_finalize(p->del_dir);
    sqlite3_finalize(p->ins);
    sqlite3_finalize(p->dir_get);
    sqlite3_finalize(p->dir_put);
    sqlite3_finalize(p->subdirs);
    sqlite3_finalize(p->del_tree);
    sqlite3_finalize(p->del_dirs_tree);
}

/* Entries touched (their settings changed): read again. */
static void do_touched(struct pass *p)
{
    pthread_mutex_lock(&cmu);
    char **t = touched;
    size_t n = ntouched;
    touched = NULL;
    ntouched = 0;
    pthread_mutex_unlock(&cmu);
    for (size_t i = 0; i < n; i++) {
        struct stat st;
        char dir[PATH_MAX];
        snprintf(dir, sizeof dir, "%s", t[i]);
        char *sl = strrchr(dir, '/');
        const char *name = sl ? sl + 1 : dir;
        if (sl && sl != dir) *sl = 0;
        else if (sl) snprintf(dir, sizeof dir, "/");
        bool in = false;
        pthread_mutex_lock(&cmu);
        for (size_t r = 0; r < nroots && !in; r++) in = under(t[i], roots[r]);
        pthread_mutex_unlock(&cmu);
        if (in && name[0] != '.' && lstat(t[i], &st) == 0) {
            unsigned char ty = S_ISDIR(st.st_mode) ? DT_DIR : S_ISREG(st.st_mode) ? DT_REG : S_ISLNK(st.st_mode) ? DT_LNK : DT_UNKNOWN;
            put_entry(p, dir, sl ? sl + 1 : t[i], ty, &st);
        }
        free(t[i]);
    }
    free(t);
}

static void *thread_main(void *arg)
{
    (void)arg;
    /* the lowest priority: CPU (nice 19) and disk (the idle class) */
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 19);
    syscall(SYS_ioprio_set, 1 /* IOPRIO_WHO_PROCESS */, 0, (3 << 13) /* IOPRIO_CLASS_IDLE */);
    if (delay > 0) {
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += delay;
        pthread_mutex_lock(&cmu);
        while (!quit && pthread_cond_timedwait(&wake, &cmu, &until) != ETIMEDOUT) {}
        pthread_mutex_unlock(&cmu);
    }
    for (;;) {
        pthread_mutex_lock(&cmu);
        if (quit) { pthread_mutex_unlock(&cmu); break; }
        char **rs = calloc(nroots ? nroots : 1, sizeof *rs);
        size_t nr = nroots;
        for (size_t i = 0; i < nr; i++) rs[i] = strdup(roots[i]);
        refresh_now = false;
        pthread_mutex_unlock(&cmu);
        pthread_mutex_lock(&mu);
        struct pass p = { 0 };
        prepare(&p);
        exec("BEGIN");
        do_touched(&p);
        for (size_t i = 0; i < nr; i++) pass_dir(&p, rs[i], 0);
        /* what is no longer under a root: forgotten */
        if (!want_quit()) {
            sqlite3_stmt *s;
            if (sqlite3_prepare_v2(h, "SELECT path FROM dirs", -1, &s, NULL) == SQLITE_OK) {
                char **drop = NULL;
                size_t nd = 0;
                while (sqlite3_step(s) == SQLITE_ROW) {
                    const char *d = (const char *)sqlite3_column_text(s, 0);
                    bool in = false;
                    for (size_t i = 0; i < nr && !in; i++) in = under(d, rs[i]);
                    if (!in) { drop = realloc(drop, (nd + 1) * sizeof *drop); drop[nd++] = strdup(d); }
                }
                sqlite3_finalize(s);
                for (size_t i = 0; i < nd; i++) {
                    forget_tree(&p, drop[i]);
                    sqlite3_stmt *x;
                    if (sqlite3_prepare_v2(h, "DELETE FROM entries WHERE dir=?", -1, &x, NULL) == SQLITE_OK) {
                        sqlite3_bind_text(x, 1, drop[i], -1, SQLITE_TRANSIENT);
                        sqlite3_step(x);
                        sqlite3_finalize(x);
                    }
                    free(drop[i]);
                }
                free(drop);
            }
        }
        exec("COMMIT");
        finalize(&p);
        pthread_mutex_unlock(&mu);
        pthread_mutex_lock(&cmu);
        if (!quit)
            for (size_t i = 0; i < nr; i++)
                if (!is_ready(rs[i])) { ready = realloc(ready, (nready + 1) * sizeof *ready); ready[nready++] = strdup(rs[i]); }
        passes++;
        for (size_t i = 0; i < nr; i++) free(rs[i]);
        free(rs);
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += interval;
        while (!quit && !refresh_now && !ntouched) {
            if (pthread_cond_timedwait(&wake, &cmu, &until) == ETIMEDOUT) break;
        }
        pthread_mutex_unlock(&cmu);
    }
    return NULL;
}

void osd_findidx_init(const char *state_dir)
{
    const char *iv = getenv("OSD_FIND_INDEX_SECS");
    if (iv && atoi(iv) > 0) interval = atoi(iv);
    const char *dv = getenv("OSD_FIND_INDEX_DELAY");
    if (dv) delay = atoi(dv);
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/find-index.db", state_dir);
    if (sqlite3_open_v2(p, &h, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, NULL) != SQLITE_OK) {
        fprintf(stderr, "osdd: find index: cannot open %s\n", p);
        sqlite3_close(h);
        h = NULL;
        return;
    }
    exec("PRAGMA journal_mode=WAL");
    exec("PRAGMA synchronous=OFF");   /* (rebuilt from the files if lost) */
    exec("CREATE TABLE IF NOT EXISTS entries (path TEXT PRIMARY KEY, dir TEXT, name TEXT, type TEXT, size INTEGER, mtime INTEGER,"
         " title TEXT, cls TEXT, settings TEXT);"
         "CREATE INDEX IF NOT EXISTS entries_dir ON entries(dir);"
         "CREATE TABLE IF NOT EXISTS dirs (path TEXT PRIMARY KEY, mtime INTEGER);");
    running = pthread_create(&th, NULL, thread_main, NULL) == 0;
}

void osd_findidx_shutdown(void)
{
    if (!running) return;
    pthread_mutex_lock(&cmu);
    quit = true;
    pthread_cond_broadcast(&wake);
    pthread_mutex_unlock(&cmu);
    pthread_join(th, NULL);
    running = false;
    sqlite3_close(h);
    h = NULL;
}

void osd_findidx_roots(const char *const *rs, size_t n)
{
    pthread_mutex_lock(&cmu);
    bool same = n == nroots;
    for (size_t i = 0; i < n && same; i++) same = !strcmp(rs[i], roots[i]);
    if (!same) {
        for (size_t i = 0; i < nroots; i++) free(roots[i]);
        free(roots);
        roots = calloc(n ? n : 1, sizeof *roots);
        for (size_t i = 0; i < n; i++) roots[i] = strdup(rs[i]);
        nroots = n;
        refresh_now = true;
        pthread_cond_broadcast(&wake);
    }
    pthread_mutex_unlock(&cmu);
}

void osd_findidx_refresh(void)
{
    pthread_mutex_lock(&cmu);
    refresh_now = true;
    pthread_cond_broadcast(&wake);
    pthread_mutex_unlock(&cmu);
}

void osd_findidx_touch(const char *path)
{
    if (!path || path[0] != '/') return;
    pthread_mutex_lock(&cmu);
    bool in = false;
    for (size_t r = 0; r < nroots && !in; r++) in = under(path, roots[r]);
    if (in && ntouched < 10000) {
        touched = realloc(touched, (ntouched + 1) * sizeof *touched);
        touched[ntouched++] = strdup(path);
        pthread_cond_broadcast(&wake);
    }
    pthread_mutex_unlock(&cmu);
}

size_t osd_findidx_each(const char *folder, bool subfolders, bool (*fn)(const osd_idx_row *r, void *user), void *user)
{
    if (!h) return 0;
    sqlite3_stmt *s;
    size_t n = 0;
    char lo[PATH_MAX + 2], hi[PATH_MAX + 2];
    bool root = !strcmp(folder, "/");
    snprintf(lo, sizeof lo, "%s/", root ? "" : folder);
    snprintf(hi, sizeof hi, "%s0", root ? "" : folder);
    /* (a reader of its own: WAL lets it read while the pass writes) */
    sqlite3 *r = NULL;
    if (sqlite3_open_v2(sqlite3_db_filename(h, "main"), &r, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, NULL) != SQLITE_OK) { sqlite3_close(r); return 0; }
    const char *sql = subfolders ? "SELECT path,type,size,mtime,title,cls,settings FROM entries WHERE path>=? AND path<? ORDER BY dir, name"
                                 : "SELECT path,type,size,mtime,title,cls,settings FROM entries WHERE dir=? ORDER BY name";
    if (sqlite3_prepare_v2(r, sql, -1, &s, NULL) == SQLITE_OK) {
        if (subfolders) {
            sqlite3_bind_text(s, 1, lo, -1, SQLITE_STATIC);
            sqlite3_bind_text(s, 2, hi, -1, SQLITE_STATIC);
        } else sqlite3_bind_text(s, 1, folder, -1, SQLITE_STATIC);
        while (sqlite3_step(s) == SQLITE_ROW) {
            n++;
            osd_idx_row row = { (const char *)sqlite3_column_text(s, 0), (const char *)sqlite3_column_text(s, 1),
                                (const char *)sqlite3_column_text(s, 4), (const char *)sqlite3_column_text(s, 5),
                                (const char *)sqlite3_column_text(s, 6), sqlite3_column_int64(s, 2), sqlite3_column_int64(s, 3) };
            if (!fn(&row, user)) break;
        }
        sqlite3_finalize(s);
    }
    sqlite3_close(r);
    return n;
}

void osd_findidx_status(char *out, size_t n)
{
    int64_t entries = 0, dirs = 0;
    if (h) {
        sqlite3 *r = NULL;
        if (sqlite3_open_v2(sqlite3_db_filename(h, "main"), &r, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK) {
            sqlite3_stmt *s;
            if (sqlite3_prepare_v2(r, "SELECT (SELECT count(*) FROM entries), (SELECT count(*) FROM dirs)", -1, &s, NULL) == SQLITE_OK) {
                if (sqlite3_step(s) == SQLITE_ROW) { entries = sqlite3_column_int64(s, 0); dirs = sqlite3_column_int64(s, 1); }
                sqlite3_finalize(s);
            }
        }
        sqlite3_close(r);
    }
    pthread_mutex_lock(&cmu);
    size_t o = (size_t)snprintf(out, n, "roots=");
    for (size_t i = 0; i < nroots && o < n; i++) o += (size_t)snprintf(out + o, n - o, "%s%s%s", i ? ";" : "", roots[i], is_ready(roots[i]) ? "" : " (building)");
    if (o < n) snprintf(out + o, n - o, " entries=%lld folders=%lld passes=%llu", (long long)entries, (long long)dirs, (unsigned long long)passes);
    pthread_mutex_unlock(&cmu);
}
