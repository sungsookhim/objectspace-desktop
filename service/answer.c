/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Shares that stop answering (0.9 step 7): see answer.h. */
#define _GNU_SOURCE
#include "answer.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <time.h>
#include <unistd.h>

#include "objects.h"

static osdo_loop *loop;
static osd_answer_fn changed_fn;
static long poll_ms = 5000, limit_ms = 10000;

/* one per connected share: its look in flight, since when, and whether
 * it is past the limit (loop thread; hung mirrored under mu for others) */
struct probe {
    char mnt[PATH_MAX];
    char also[PATH_MAX];   /* (a folder there whose look failed: looked at too, till it answers) */
    bool busy, hung, seen;
    double since, last;   /* (ms: the look started; the last one ended) */
};
static struct probe *pr;
static size_t npr;

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char (*hung)[PATH_MAX];   /* the mount points not answering */
static size_t nhung;

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

static bool under(const char *path, const char *mnt)
{
    size_t n = strlen(mnt);
    return !strncmp(path, mnt, n) && (path[n] == 0 || path[n] == '/');
}

bool osd_share_not_answering(const char *path)
{
    if (!path) return false;
    bool r = false;
    pthread_mutex_lock(&mu);
    for (size_t i = 0; i < nhung && !r; i++) r = under(path, hung[i]);
    pthread_mutex_unlock(&mu);
    return r;
}

static void mirror(void)   /* (loop thread) the probes' state for other threads */
{
    pthread_mutex_lock(&mu);
    nhung = 0;
    for (size_t i = 0; i < npr; i++) if (pr[i].hung) nhung++;
    hung = realloc(hung, (nhung + 1) * sizeof *hung);
    nhung = 0;
    for (size_t i = 0; i < npr; i++) if (pr[i].hung) snprintf(hung[nhung++], PATH_MAX, "%s", pr[i].mnt);
    pthread_mutex_unlock(&mu);
}

/* Tests: a server that stops answering. While the file OSD_SHARE_HANG
 * names is there, every look at a share waits (as the kernel's would);
 * if it says "error", the looks at the share's top fail at once with an
 * input/output error instead (as GNOME's do, the owner's VM). */
static bool test_error(void)
{
    const char *h = getenv("OSD_SHARE_HANG");
    char buf[8] = "";
    FILE *f = h && *h ? fopen(h, "r") : NULL;
    if (!f) return false;
    bool e = fgets(buf, sizeof buf, f) && !strncmp(buf, "error", 5);
    fclose(f);
    return e;
}

static void test_hang(void)
{
    const char *h = getenv("OSD_SHARE_HANG");
    if (!h || !*h) return;
    while (access(h, F_OK) == 0 && !test_error()) usleep(50000);
}

/* An error that says the server is not there (GNOME's shares say EIO at
 * once; the kernel's NFS and SMB, the rest) */
static bool server_gone(int err)
{
    return err == EIO || err == ENOTCONN || err == EHOSTDOWN || err == EHOSTUNREACH || err == ENETUNREACH ||
           err == ETIMEDOUT || err == ECONNREFUSED || err == ECONNRESET || err == ECONNABORTED || err == ESTALE;
}

/* ---- looks on threads of their own */

struct own { osdo_task_fn work, done; void *arg; char label[48]; };

static void nothing(void *arg) { (void)arg; }

static void *own_thread(void *p)
{
    struct own *o = p;
    test_hang();
    if (o->work) o->work(o->arg);
    osdo_loop_post(loop, OSDO_Q_RESULTS, o->label, o->done, o->arg);
    free(o);
    return NULL;
}

void osd_share_defer(const char *path, const char *label, osdo_task_fn work, osdo_task_fn done, void *arg)
{
    osd_volume v;
    if (!path || !osd_volume_for_path(path, &v) || !osd_volume_is_net(&v)) { osdo_defer(loop, label, work, done, arg); return; }
    struct own *o = calloc(1, sizeof *o);
    *o = (struct own){ work, done ? done : nothing, arg, "" };
    snprintf(o->label, sizeof o->label, "%s", label);
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&at, 1 << 20);
    pthread_t t;
    if (pthread_create(&t, &at, own_thread, o)) { free(o); osdo_defer(loop, label, work, done, arg); }
    pthread_attr_destroy(&at);
}

/* ---- the looks: the share's top folder, stat and one entry read */

struct look { char mnt[PATH_MAX], also[PATH_MAX]; int err; };

static int look_at(const char *path)   /* stat'd, one entry read: 0 or the error */
{
    struct stat st;
    if (stat(path, &st) != 0) return errno;
    if (!S_ISDIR(st.st_mode)) return 0;
    DIR *d = opendir(path);
    if (!d) return errno;
    errno = 0;
    int err = !readdir(d) && errno ? errno : 0;
    closedir(d);
    return err;
}

static void look_work(void *arg)
{
    struct look *l = arg;
    if (test_error()) { l->err = EIO; return; }
    l->err = look_at(l->mnt);
    if (!l->err && l->also[0]) {
        int e = look_at(l->also);
        if (e != ENOENT) l->err = e;   /* (gone since: no matter) */
    }
}

static void not_answering(struct probe *p, int err)   /* (loop thread) */
{
    if (p->hung) return;
    p->hung = true;
    fprintf(stderr, "osdd: network: %s is not answering%s%s\n", p->mnt, err ? ": " : "", err ? strerror(err) : "");
    mirror();
    if (changed_fn) changed_fn(p->mnt, false);
}

bool osd_share_failed(const char *path, int err)
{
    if (!path || !server_gone(err)) return false;
    for (size_t i = 0; i < npr; i++)
        if (under(path, pr[i].mnt)) {
            if (strcmp(path, pr[i].mnt)) snprintf(pr[i].also, sizeof pr[i].also, "%s", path);
            not_answering(&pr[i], err);
            return true;
        }
    return false;
}

static void look_done(void *arg)   /* (loop thread) it came back: answering, unless with the server gone */
{
    struct look *l = arg;
    for (size_t i = 0; i < npr; i++) {
        if (strcmp(pr[i].mnt, l->mnt)) continue;
        pr[i].busy = false;
        pr[i].last = now_ms();
        if (server_gone(l->err)) not_answering(&pr[i], l->err);
        else if (pr[i].hung) {
            pr[i].also[0] = 0;
            pr[i].hung = false;
            fprintf(stderr, "osdd: network: %s answers again\n", pr[i].mnt);
            mirror();
            if (changed_fn) changed_fn(pr[i].mnt, true);
        }
    }
    free(l);
}

static void on_tick(int fd, short rev, void *arg)
{
    (void)rev; (void)arg;
    uint64_t n;
    if (read(fd, &n, sizeof n) != sizeof n) return;
    osd_volumes vs;
    osd_volumes_snapshot(&vs);
    for (size_t i = 0; i < npr; i++) pr[i].seen = false;
    for (size_t k = 0; k < vs.n; k++) {
        if (!osd_volume_is_net(&vs.v[k])) continue;
        struct probe *p = NULL;
        for (size_t i = 0; i < npr && !p; i++) if (!strcmp(pr[i].mnt, vs.v[k].mnt)) p = &pr[i];
        if (!p) {
            pr = realloc(pr, (npr + 1) * sizeof *pr);
            p = &pr[npr++];
            *p = (struct probe){ .last = -1e12 };
            snprintf(p->mnt, sizeof p->mnt, "%s", vs.v[k].mnt);
        }
        p->seen = true;
    }
    osd_volumes_free(&vs);
    double t = now_ms();
    bool flipped = false;
    size_t keep = 0;
    for (size_t i = 0; i < npr; i++) {
        struct probe *p = &pr[i];
        if (!p->seen) { flipped |= p->hung; continue; }   /* gone (disconnected): forgotten (a look in flight finds none) */
        if (p->busy && !p->hung && t - p->since > limit_ms) not_answering(p, 0);
        if (!p->busy && t - p->last >= poll_ms) {
            struct look *l = calloc(1, sizeof *l);
            snprintf(l->mnt, sizeof l->mnt, "%s", p->mnt);
            snprintf(l->also, sizeof l->also, "%s", p->also);
            p->busy = true;
            p->since = t;
            osd_share_defer(p->mnt, "share look", look_work, look_done, l);
        }
        pr[keep++] = *p;
    }
    npr = keep;
    if (flipped) mirror();
}

void osd_answer_init(osdo_loop *l, osd_answer_fn changed)
{
    loop = l;
    changed_fn = changed;
    const char *e = getenv("OSD_NET_POLL_MS"), *m = getenv("OSD_SHARE_LIMIT_MS");
    if (e && atol(e) > 0) poll_ms = atol(e);
    if (m && atol(m) > 0) limit_ms = atol(m);
    int fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd < 0) return;
    long tick = poll_ms < 1000 ? poll_ms : 1000;   /* (the limit checked every second) */
    struct itimerspec its = { .it_value = { tick / 1000, (tick % 1000) * 1000000L }, .it_interval = { tick / 1000, (tick % 1000) * 1000000L } };
    timerfd_settime(fd, 0, &its, NULL);
    osdo_loop_watch_fd(loop, fd, POLLIN, on_tick, NULL);
}
