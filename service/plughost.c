/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * osd-plughost - runs one plug-in package's classes outside osdd
 * (design: Plug-in isolation; decided 2026-11-18: never in-process,
 * always sandboxed).
 *
 * Started by osdd with a socketpair on fd 3. Before loading the plug-in it
 * sandboxes itself: no new privileges, an empty network namespace (or,
 * failing that, Landlock TCP rules), and a Landlock filesystem ruleset that
 * allows reading system libraries and the plug-in's own folder, and
 * writing only the plug-in's data folder; where Landlock can (0.9), no
 * connecting to other programs' sockets (the session's D-Bus, the
 * display) nor signalling processes outside. File work beyond that goes
 * through the service, which applies the user's permissions.
 *
 * Protocol (SOCK_SEQPACKET, one CBOR map per message):
 *   host -> osdd   {hello:true, classes:[{name, parent, methods:[{name,sig}],
 *                  overrides:[name], props:[{name, type, ..., flags}],
 *                  events:[name], types:[mime]}], replaces:[{original, replacement}],
 *                  sandbox:{network, filesystem}, error?}
 *   osdd -> host   {call:N, class, method, args:[...], object:{path, id,
 *                  props:{Class:{key:value}}}}
 *   host -> osdd   {reply:N, ok, result, changes:{Class:{key:value|null}}}
 *
 * usage: osd-plughost PLUGIN.so DATA_DIR    (fd 3: the socket to osdd)
 *
 * Preview plug-ins (0.9; sdk/osd_preview.h): one file shown, for the shell:
 *   osd-plughost --preview PLUGIN.so FILE DATA_DIR MAX_W MAX_H   (fd 3: the
 *   socket to the shell; SOCK_SEQPACKET, a line of text per message)
 *   shell -> host  play | pause | seek MS | ack (the last frame drawn)
 *   host -> shell  shm SIZE (with its memfd, once) | frame W H STRIDE (in
 *                  it; the next not before ack) | state PLAYING POS LEN |
 *                  info KEY VALUE | failed WHY
 *   The sandbox as above, and FILE readable; the sound server's socket
 *   (outside the sandbox's files) for sound.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/landlock.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "cbor.h"
#include "osdo.h"
#include "osd_classes.h"
#include "osd_state.h"
#include "OsdFileSystem.h"
#include "OsdObject.h"
#include "osd_preview.h"

static int sock = 3;
static const char *net_mode = "unrestricted", *fs_mode = "unrestricted";

/* ------------------------------------------------------------- sandbox */

static void landlock_allow(int ruleset, const char *path, __u64 access)
{
    int fd = open(path, O_PATH | O_CLOEXEC);
    if (fd < 0) return;
    struct landlock_path_beneath_attr pb = { .allowed_access = access, .parent_fd = fd };
    struct stat st;
    if (fstat(fd, &st) == 0 && !S_ISDIR(st.st_mode))
        pb.allowed_access &= LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_WRITE_FILE |
                             LANDLOCK_ACCESS_FS_TRUNCATE;
    syscall(SYS_landlock_add_rule, ruleset, LANDLOCK_RULE_PATH_BENEATH, &pb, 0);
    close(fd);
}

#ifndef LANDLOCK_ACCESS_FS_RESOLVE_UNIX
#define LANDLOCK_ACCESS_FS_RESOLVE_UNIX (1ULL << 16)
#endif

static void write_file(const char *path, const char *text)
{
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    if (write(fd, text, strlen(text)) < 0) { /* (the user then "nobody" inside) */ }
    close(fd);
}

/* extra: more it may read (a preview's file), NULL-ended, or NULL;
 * sockets: a folder whose sockets it may connect to (the sound server's,
 * for a preview), or NULL. Other programs' sockets (the session's D-Bus,
 * the display) are refused where Landlock can (ABI 9: pathname sockets;
 * 6: abstract ones and signals to processes outside). */
static void sandbox(const char *plugin, const char *data, const char *const *extra, const char *sockets)
{
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    /* No network: an empty network namespace (via an unprivileged user
     * namespace). */
    uid_t uid = getuid();
    gid_t gid = getgid();
    if (unshare(CLONE_NEWUSER | CLONE_NEWNET) == 0) {
        net_mode = "none (empty network namespace)";
        /* the user itself inside (not "nobody"): servers it may reach (the
         * sound server) check who connects */
        char m[64];
        snprintf(m, sizeof m, "%u %u 1", (unsigned)uid, (unsigned)uid);
        write_file("/proc/self/uid_map", m);
        write_file("/proc/self/setgroups", "deny");
        snprintf(m, sizeof m, "%u %u 1", (unsigned)gid, (unsigned)gid);
        write_file("/proc/self/gid_map", m);
    }

    int abi = (int)syscall(SYS_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 1) { fs_mode = "unrestricted (Landlock unavailable)"; return; }
    __u64 read = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR;
    __u64 write = LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
                  LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                  LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                  LANDLOCK_ACCESS_FS_MAKE_SYM;
    if (abi >= 2) write |= LANDLOCK_ACCESS_FS_REFER;
    if (abi >= 3) write |= LANDLOCK_ACCESS_FS_TRUNCATE;
    __u64 unix_ = abi >= 9 ? LANDLOCK_ACCESS_FS_RESOLVE_UNIX : 0;
    struct landlock_ruleset_attr ra = { .handled_access_fs = read | write | unix_ };
#ifdef LANDLOCK_SCOPE_SIGNAL
    if (abi >= 6) ra.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
#endif
    bool tcp = abi >= 4 && strcmp(net_mode, "unrestricted") == 0;
    if (tcp) ra.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
    int rs = (int)syscall(SYS_landlock_create_ruleset, &ra, sizeof ra, 0);
    if (rs < 0) { fs_mode = "unrestricted (ruleset refused)"; return; }
    /* System libraries and the plug-in's own folder: read and execute. */
    /* (0.12: and the fonts' settings and the system's font cache, read: a
     * document's letters in fonts it does not carry) */
    static const char *ro[] = { "/usr", "/lib", "/lib64", "/etc/ld.so.cache", "/proc/self", "/dev/urandom", "/etc/fonts", "/var/cache/fontconfig", NULL };
    for (int i = 0; ro[i]; i++) landlock_allow(rs, ro[i], read);
    char dir[4096];
    snprintf(dir, sizeof dir, "%s", plugin);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0;
    landlock_allow(rs, dir, read);
    /* The plug-in's data folder: read and write. */
    mkdir(data, 0700);
    landlock_allow(rs, data, read | write);
    for (int i = 0; extra && extra[i]; i++) landlock_allow(rs, extra[i], read);
    if (sockets) landlock_allow(rs, sockets, read | unix_);
    if (syscall(SYS_landlock_restrict_self, rs, 0) == 0) {
        fs_mode = unix_ ? "limited to system libraries, the plug-in and its data folder; no other programs' sockets"
                        : "limited to system libraries, the plug-in and its data folder";
        if (tcp) net_mode = "no TCP (Landlock)";
    }
    close(rs);
}

/* ------------------------------------------------------------ messages */

static void send_cbuf(cbuf *b)
{
    if (!b->oom) send(sock, b->d, b->n, MSG_NOSIGNAL);
}

static size_t base_classes;   /* classes registered before the plug-in */

static void hello(const char *error)
{
    size_t n = osdo_class_count(), nplug = 0, nrep = 0;
    for (size_t i = base_classes; i < n; i++) nplug += !osdo_class_at(i)->is_meta;
    for (size_t i = 0; i < base_classes; i++) nrep += osdo_class_at(i)->replaced_by != NULL;
    cbuf b;
    cb_init(&b);
    cb_map(&b, error ? 5 : 4);
    cb_text(&b, "hello"); cb_bool(&b, true);
    cb_text(&b, "classes");
    cb_array(&b, error ? 0 : nplug);
    for (size_t i = base_classes; !error && i < n; i++) {
        osdo_class *c = osdo_class_at(i);
        if (c->is_meta) continue;
        size_t novr = 0;
        for (uint32_t s = 0; s < c->mbase; s++) novr += c->mtab[s] != c->parent->mtab[s];
        cb_map(&b, 8);
        cb_text(&b, "name"); cb_text(&b, c->name);
        char *title = OsdObject_osdclsQueryTitle(c);   /* (its class method: run here, said once) */
        cb_text(&b, "title"); cb_text(&b, title ? title : c->name);
        free(title);
        cb_text(&b, "parent"); cb_text(&b, c->parent->name);
        /* its properties, events and file types (object-properties-design.md 2.7) */
        cb_text(&b, "props");
        cb_array(&b, c->nprops);
        for (size_t k = 0; k < c->nprops; k++) {
            const osdo_property_def *p = &c->props[k];
            const char *f[13][2] = { { "name", p->name }, { "type", p->type }, { "def", p->def }, { "page", p->page },
                                     { "label", p->label }, { "choices", p->choices }, { "get", p->get }, { "set", p->set },
                                     { "show", p->show }, { "store", p->store }, { "options", p->options }, { "backing", p->backing }, { "group", p->group } };
            size_t nf = 1;
            for (int i = 0; i < 13; i++) nf += f[i][1] != NULL;
            cb_map(&b, nf);
            for (int i = 0; i < 13; i++) if (f[i][1]) { cb_text(&b, f[i][0]); cb_text(&b, f[i][1]); }
            cb_text(&b, "flags"); cb_int(&b, p->flags);
        }
        cb_text(&b, "events");
        cb_array(&b, c->nevents);
        for (size_t k = 0; k < c->nevents; k++) cb_text(&b, c->events[k]);
        cb_text(&b, "types");
        cb_array(&b, c->ntypes);
        for (size_t k = 0; k < c->ntypes; k++) cb_text(&b, c->types[k]);
        cb_text(&b, "methods");
        cb_array(&b, c->nmethods);
        for (uint32_t s = c->mbase; s < c->nslots; s++) {
            cb_map(&b, 2);
            cb_text(&b, "name"); cb_text(&b, c->minfo[s]->name);
            cb_text(&b, "sig"); cb_text(&b, c->minfo[s]->sig);
        }
        cb_text(&b, "overrides");
        cb_array(&b, novr);
        for (uint32_t s = 0; s < c->mbase; s++)
            if (c->mtab[s] != c->parent->mtab[s]) cb_text(&b, c->minfo[s]->name);
    }
    cb_text(&b, "replaces");
    cb_array(&b, error ? 0 : nrep);
    for (size_t i = 0; !error && i < base_classes; i++) {
        osdo_class *c = osdo_class_at(i);
        if (!c->replaced_by) continue;
        cb_map(&b, 2);
        cb_text(&b, "original"); cb_text(&b, c->name);
        cb_text(&b, "replacement"); cb_text(&b, c->replaced_by->name);
    }
    cb_text(&b, "sandbox");
    cb_map(&b, 2);
    cb_text(&b, "network"); cb_text(&b, net_mode);
    cb_text(&b, "filesystem"); cb_text(&b, fs_mode);
    if (error) { cb_text(&b, "error"); cb_text(&b, error); }
    send_cbuf(&b);
    cb_free(&b);
}

static void put_value(cbuf *b, const osdo_value *v)
{
    switch (v->type) {
    case 'b': cb_bool(b, v->u.b); break;
    case 'i': cb_int(b, v->u.i); break;
    case 'd': cb_double(b, v->u.d); break;
    case 's': v->u.s ? cb_text(b, v->u.s) : cb_null(b); break;
    default: cb_null(b); break;
    }
}

static void put_prop(cbuf *b, const osd_prop *p)
{
    if (p->type == 's') cb_textn(b, (const char *)p->val, p->len);
    else if (p->type == 'i' && p->len == 8) {
        int64_t v = 0;
        for (int k = 0; k < 8; k++) v |= (int64_t)((uint64_t)p->val[k] << (8 * k));
        cb_int(b, v);
    } else if (p->type == 'b' && p->len == 1) cb_bool(b, p->val[0]);
    else cb_null(b);
}

static void handle_call(const cv *m)
{
    int64_t id = 0;
    cv_int(m, "call", &id);
    const char *clsname = cv_text(m, "class"), *method = cv_text(m, "method");
    const cv *args = cv_get(m, "args"), *object = cv_get(m, "object");
    osdo_class *cls = clsname ? osdo_find_class(clsname) : NULL;
    cbuf b;
    cb_init(&b);
    if (!cls || !method || !object) {
        cb_map(&b, 3);
        cb_text(&b, "reply"); cb_int(&b, id);
        cb_text(&b, "ok"); cb_bool(&b, false);
        cb_text(&b, "result"); cb_text(&b, "bad call");
        send_cbuf(&b);
        cb_free(&b);
        return;
    }
    /* A fresh instance carrying the object's stored state. */
    osdo_object *o = osdo_instantiate(cls);
    const char *path = cv_text(object, "path"), *oid = cv_text(object, "id");
    if (path && osdo_is_a(o, OsdFileSystemClass)) OsdFileSystem_osdSetPath(o, path);
    if (oid) snprintf(OsdObject_data(o)->id, sizeof OsdObject_data(o)->id, "%s", oid);
    const cv *props = cv_get(object, "props");
    for (size_t i = 0; props && props->k == CV_MAP && i < props->n; i++) {
        const cv *cn = &props->items[2 * i], *kv = &props->items[2 * i + 1];
        if (cn->k != CV_TEXT || kv->k != CV_MAP) continue;
        osd_props ps;
        osd_props_init(&ps);
        for (size_t k = 0; k < kv->n; k++) {
            const cv *key = &kv->items[2 * k], *val = &kv->items[2 * k + 1];
            if (key->k != CV_TEXT) continue;
            if (val->k == CV_TEXT) osd_props_set_str(&ps, key->s, val->s);
            else if (val->k == CV_INT) osd_props_set_int(&ps, key->s, val->i);
            else if (val->k == CV_BOOL) osd_props_set_bool(&ps, key->s, val->b);
        }
        osd_state_load(o, cn->s, &ps);
        osd_props_free(&ps);
    }
    OsdObject_osdRestoreProperties(o);
    osdo_value av[16], ret;
    size_t na = 0;
    for (size_t i = 0; args && args->k == CV_ARRAY && i < args->n && na < 16; i++) {
        const cv *a = &args->items[i];
        av[na++] = a->k == CV_BOOL ? osdo_v_bool(a->b) : a->k == CV_INT ? osdo_v_int(a->i) :
                   a->k == CV_FLOAT ? osdo_v_double(a->d) : a->k == CV_TEXT ? osdo_v_string(a->s) : osdo_v_void();
    }
    osdo_status st = osdo_send(o, method, av, na, &ret);
    for (size_t i = 0; i < na; i++) osdo_value_clear(&av[i]);
    /* What the method changed: the touched keys of each class. */
    OsdObject_osdSaveState(o);
    osd_state *bag = OsdObject_data(o)->state;
    size_t nch = 0;
    for (size_t c = 0; bag && c < bag->n; c++) nch += bag->c[c].ntouched > 0;
    cb_map(&b, 4);
    cb_text(&b, "reply"); cb_int(&b, id);
    cb_text(&b, "ok"); cb_bool(&b, st == OSDO_OK);
    cb_text(&b, "result");
    if (st == OSDO_OK) put_value(&b, &ret);
    else cb_text(&b, osdo_strerror(st));
    cb_text(&b, "changes");
    cb_map(&b, nch);
    for (size_t c = 0; bag && c < bag->n; c++) {
        osd_cstate *cs = &bag->c[c];
        if (!cs->ntouched) continue;
        cb_text(&b, cs->cls);
        cb_map(&b, cs->ntouched);
        for (size_t k = 0; k < cs->ntouched; k++) {
            cb_text(&b, cs->touched[k]);
            const osd_prop *p = osd_props_get(&cs->props, cs->touched[k]);
            if (p) put_prop(&b, p);
            else cb_null(&b);   /* removed */
        }
    }
    send_cbuf(&b);
    cb_free(&b);
    osdo_value_clear(&ret);
    osdo_unref(o);
}

/* ------------------------------------------------------------- previews */

struct osd_preview_host {
    pthread_mutex_t lock;
    int maxw, maxh;
    unsigned char *shm;
    bool busy;               /* a frame sent, not yet drawn (ack) */
    unsigned char *pend;     /* (0.12) the last picture sent meanwhile: shown at the ack (a page asked for is never lost) */
    int pend_w, pend_h;
    bool failed;
};
static osd_preview_host phost = { .lock = PTHREAD_MUTEX_INITIALIZER };

static void psend(const char *line)
{
    send(sock, line, strlen(line), MSG_NOSIGNAL);
}

void osd_preview_frame(osd_preview_host *h, int w, int h_, int stride, const void *pixels)
{
    if (!h || !pixels || w <= 0 || h_ <= 0 || stride < w * 4) return;
    pthread_mutex_lock(&h->lock);
    if (h->shm) {
        /* larger than asked: scaled down (the nearest pixel) */
        double s = 1;
        if (w > h->maxw) s = (double)h->maxw / w;
        if (h_ * s > h->maxh) s = (double)h->maxh / h_;
        int ow = (int)(w * s + 0.5), oh = (int)(h_ * s + 0.5);
        if (ow < 1) ow = 1;
        if (oh < 1) oh = 1;
        const unsigned char *src = pixels;
        unsigned char *dst = h->shm;
        if (h->busy) {   /* (the one before not yet drawn: this one waits for its ack) */
            if (!h->pend) h->pend = malloc((size_t)h->maxw * (size_t)h->maxh * 4);
            dst = h->pend;
        }
        if (!dst) { pthread_mutex_unlock(&h->lock); return; }
        for (int y = 0; y < oh; y++) {
            const unsigned char *row = src + (size_t)(s == 1 ? y : (int)(y / s)) * (size_t)stride;
            uint32_t *out = (uint32_t *)(dst + (size_t)y * (size_t)ow * 4);
            if (s == 1) memcpy(out, row, (size_t)ow * 4);
            else for (int x = 0; x < ow; x++) memcpy(out + x, row + (size_t)(int)(x / s) * 4, 4);
        }
        if (dst == h->pend) { h->pend_w = ow; h->pend_h = oh; }
        else {
            char m[64];
            snprintf(m, sizeof m, "frame %d %d %d", ow, oh, ow * 4);
            h->busy = true;
            h->pend_w = 0;
            psend(m);
        }
    }
    pthread_mutex_unlock(&h->lock);
}

void osd_preview_state(osd_preview_host *h, int playing, int64_t pos, int64_t len)
{
    char m[96];
    snprintf(m, sizeof m, "state %d %lld %lld", playing ? 1 : 0, (long long)pos, (long long)len);
    pthread_mutex_lock(&h->lock);
    psend(m);
    pthread_mutex_unlock(&h->lock);
}

void osd_preview_info(osd_preview_host *h, const char *key, const char *value)
{
    char m[512];
    snprintf(m, sizeof m, "info %s %s", key, value ? value : "");
    for (char *q = m; *q; q++) if (*q == '\n') *q = ' ';
    pthread_mutex_lock(&h->lock);
    psend(m);
    pthread_mutex_unlock(&h->lock);
}

void osd_preview_failed(osd_preview_host *h, const char *why)
{
    char m[512];
    snprintf(m, sizeof m, "failed %s", why && *why ? why : "it cannot be shown");
    for (char *q = m; *q; q++) if (*q == '\n') *q = ' ';
    pthread_mutex_lock(&h->lock);
    h->failed = true;
    psend(m);
    pthread_mutex_unlock(&h->lock);
}

/* argv: PLUGIN.so FILE DATA_DIR MAX_W MAX_H */
static int preview_main(char **argv)
{
    char plugin[4096], file[4096];
    if (!realpath(argv[0], plugin)) snprintf(plugin, sizeof plugin, "%s", argv[0]);
    if (!realpath(argv[1], file)) snprintf(file, sizeof file, "%s", argv[1]);
    int mw = atoi(argv[3]), mh = atoi(argv[4]);
    phost.maxw = mw < 16 ? 16 : mw > 2048 ? 2048 : mw;
    phost.maxh = mh < 16 ? 16 : mh > 2048 ? 2048 : mh;
    /* the frames' memory, made before the sandbox and sent once */
    size_t size = (size_t)phost.maxw * (size_t)phost.maxh * 4;
    int mfd = memfd_create("osd-preview", MFD_CLOEXEC);
    if (mfd < 0 || ftruncate(mfd, (off_t)size) != 0) { psend("failed no memory for its pictures"); return 1; }
    phost.shm = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0);
    if (phost.shm == MAP_FAILED) { psend("failed no memory for its pictures"); return 1; }
    char m[64];
    snprintf(m, sizeof m, "shm %zu", size);
    struct iovec io = { m, strlen(m) };
    union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } cb;
    memset(&cb, 0, sizeof cb);
    struct msghdr mh_ = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = cb.b, .msg_controllen = sizeof cb.b };
    struct cmsghdr *c = CMSG_FIRSTHDR(&mh_);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), &mfd, sizeof(int));
    if (sendmsg(sock, &mh_, MSG_NOSIGNAL) < 0) return 1;
    close(mfd);
    /* the file, and the sound server's folder (PulseAudio's clients open it
     * before connecting to its socket; PipeWire's socket needs nothing) */
    char pulse[4096] = "";
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && *rt) snprintf(pulse, sizeof pulse, "%s/pulse", rt);
    const char *extra[] = { file, NULL };
    sandbox(plugin, argv[2], extra, pulse[0] ? pulse : NULL);
    void *dl = dlopen(plugin, RTLD_NOW | RTLD_LOCAL);
    const osd_preview_plugin *pl = dl ? dlsym(dl, "osd_preview_v1") : NULL;
    if (!pl || pl->abi != OSD_PREVIEW_ABI || !pl->open) {
        char e[512];
        snprintf(e, sizeof e, "failed not a preview plug-in: %s", dl ? "no osd_preview_v1 of this version" : dlerror());
        psend(e);
        return 1;
    }
    setenv("OSD_PREVIEW_DATA", argv[2], 1);   /* (where it may write: sdk/osd_preview.h) */
    void *self = pl->open(&phost, file, phost.maxw, phost.maxh);
    if (!self) {
        if (!phost.failed) psend("failed it cannot be shown");
        return 1;
    }
    char buf[256];
    for (;;) {
        ssize_t n = recv(sock, buf, sizeof buf - 1, 0);
        if (n <= 0) break;
        buf[n] = 0;
        if (!strcmp(buf, "ack")) {
            pthread_mutex_lock(&phost.lock);
            phost.busy = false;
            if (phost.pend && phost.pend_w > 0) {   /* (0.12) one sent meanwhile: now */
                char fm[64];
                memcpy(phost.shm, phost.pend, (size_t)phost.pend_w * (size_t)phost.pend_h * 4);
                snprintf(fm, sizeof fm, "frame %d %d %d", phost.pend_w, phost.pend_h, phost.pend_w * 4);
                phost.pend_w = 0;
                phost.busy = true;
                psend(fm);
            }
            pthread_mutex_unlock(&phost.lock);
        } else if (!strcmp(buf, "play")) { if (pl->play) pl->play(self); }
        else if (!strcmp(buf, "pause")) { if (pl->pause) pl->pause(self); }
        else if (!strncmp(buf, "seek ", 5)) { if (pl->seek) pl->seek(self, atoll(buf + 5)); }
    }
    if (pl->close) pl->close(self);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 7 && !strcmp(argv[1], "--preview")) return preview_main(argv + 2);
    if (argc != 3) { fprintf(stderr, "usage: osd-plughost PLUGIN.so DATA_DIR\n"); return 2; }
    char plugin[4096];
    if (!realpath(argv[1], plugin)) snprintf(plugin, sizeof plugin, "%s", argv[1]);
    sandbox(plugin, argv[2], NULL, NULL);
    if (osdo_init() != OSDO_OK || osd_classes_register() != OSDO_OK) return 1;
    base_classes = osdo_class_count();
    char err[512] = "";
    osdo_status st = osdo_load_plugin(plugin, err, sizeof err);
    hello(st == OSDO_OK ? NULL : err);
    if (st != OSDO_OK) return 1;
    static unsigned char buf[1 << 20];
    for (;;) {
        ssize_t n = recv(sock, buf, sizeof buf, 0);
        if (n <= 0) break;
        cv m;
        if (cv_decode(buf, (size_t)n, &m) != 0) continue;
        if (cv_get(&m, "call")) handle_call(&m);
        cv_free(&m);
    }
    return 0;
}
