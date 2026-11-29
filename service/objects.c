/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
#define _GNU_SOURCE
#include "objects.h"
#include "osd_magic.h"
#include "osd_classes.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/timerfd.h>
#include <sys/xattr.h>
#include <unistd.h>

#include "OsdDataFile.h"
#include "OsdFileSystem.h"
#include "OsdFolder.h"
#include "OsdObject.h"
#include "shadows.h"
#include "tracker.h"
#include "OsdShadow.h"
#include "OsdAbstract.h"
#include "OsdProgram.h"
#include "osd_state.h"

#define LOCK_WAIT_MS 200

static const osd_env *env;
static osd_db *db;
static osdo_loop *loop;
static int save_delay_ms;

/* ------------------------------------------------------------- volumes */

static pthread_mutex_t vol_mu = PTHREAD_MUTEX_INITIALIZER;
static osd_volumes vols;

void osd_volumes_replace(osd_volumes *vs)
{
    pthread_mutex_lock(&vol_mu);
    osd_volumes_free(&vols);
    vols = *vs;
    vs->v = NULL;
    vs->n = 0;
    pthread_mutex_unlock(&vol_mu);
}

bool osd_volume_for_path(const char *path, osd_volume *out)
{
    pthread_mutex_lock(&vol_mu);
    const osd_volume *v = osd_volumes_of_path(&vols, path);
    if (v) *out = *v;
    pthread_mutex_unlock(&vol_mu);
    return v != NULL;
}

bool osd_path_without_xattrs(const char *path)
{
    char probe[1];
    if (lgetxattr(path, "user.osd.probe", probe, 0) < 0 && errno == ENOTSUP) return true;
    osd_volume v;   /* (tests: a share stood in for by a plain folder; as in osd_load) */
    return getenv("OSD_NET_NO_XATTR") && osd_volume_for_path(path, &v) && osd_volume_is_net(&v);
}

void osd_volumes_snapshot(osd_volumes *out)
{
    pthread_mutex_lock(&vol_mu);
    out->n = vols.n;
    out->v = vols.n ? malloc(vols.n * sizeof *out->v) : NULL;
    if (out->v) memcpy(out->v, vols.v, vols.n * sizeof *out->v);
    else out->n = 0;
    pthread_mutex_unlock(&vol_mu);
}

bool osd_volume_for_uuid(const char *uuid, osd_volume *out)
{
    pthread_mutex_lock(&vol_mu);
    const osd_volume *v = osd_volumes_by_uuid(&vols, uuid);
    if (v) *out = *v;
    pthread_mutex_unlock(&vol_mu);
    return v != NULL;
}

/* ------------------------------------------------------------- objects */

/* Records of file-backed objects. A linear table is enough for M2/M3;
 * M4 replaces it with an index (design: Scale). */
static sobj **objs;
static size_t nobjs, capobjs;
static size_t inflight;          /* saves being written by workers */

struct flush_waiter { void (*done)(void *); void *arg; struct flush_waiter *next; };
static struct flush_waiter *waiters;

static int timer_fd = -1;
static bool timer_armed;

static sobj *by_object(osdo_object *o)
{
    for (size_t i = 0; i < nobjs; i++)
        if (objs[i]->o == o) return objs[i];
    return NULL;
}

static sobj *by_inode(dev_t dev, ino_t ino)
{
    for (size_t i = 0; i < nobjs; i++)
        if (objs[i]->dev == dev && objs[i]->ino == ino) return objs[i];
    return NULL;
}

size_t osd_objects_count(void) { return nobjs; }
size_t osd_sobj_count(void) { return nobjs; }
sobj *osd_sobj_at(size_t i) { return i < nobjs ? objs[i] : NULL; }
sobj *osd_sobj_of(osdo_object *o) { return by_object(o); }
void (*osd_on_saved)(sobj *s);

sobj *osd_sobj_by_path(const char *path)
{
    if (!path || !path[0]) return NULL;   /* central objects have no path */
    for (size_t i = 0; i < nobjs; i++)
        if (strcmp(objs[i]->path, path) == 0) return objs[i];
    return NULL;
}

static sobj *by_central(const char *id)
{
    for (size_t i = 0; i < nobjs; i++)
        if (objs[i]->central && !strcmp(OsdObject_data(objs[i]->o)->id, id)) return objs[i];
    return NULL;
}

sobj *osd_sobj_by_id(const char *id)
{
    for (size_t i = 0; i < nobjs; i++)
        if (id[0] && strcmp(OsdObject_data(objs[i]->o)->id, id) == 0) return objs[i];
    return NULL;
}

/* ---- excluded paths */

static char **excluded;
static size_t nexcluded;

static void excluded_load(void)
{
    static const char *defaults[] = { ".git", "node_modules", "/nix/store", "~/.cache", ".osd", NULL };
    const char *home = getenv("HOME");
    char line[PATH_MAX], path[PATH_MAX + 32];
    for (int i = 0; defaults[i]; i++) {
        excluded = realloc(excluded, (nexcluded + 1) * sizeof *excluded);
        if (defaults[i][0] == '~' && home) {
            snprintf(line, sizeof line, "%s%s", home, defaults[i] + 1);
            excluded[nexcluded++] = strdup(line);
        } else {
            excluded[nexcluded++] = strdup(defaults[i]);
        }
    }
    snprintf(path, sizeof path, "%s/excluded", env->config_dir);
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == '#') continue;
        excluded = realloc(excluded, (nexcluded + 1) * sizeof *excluded);
        excluded[nexcluded++] = strdup(line);
    }
    if (f) fclose(f);
}

static bool root_session;
void osd_set_root_session(bool on) { root_session = on; }

bool osd_path_untracked(const char *path)
{
    if (osd_path_excluded(path)) return true;
    if (!root_session) return false;
    /* Root never follows other users' homes on its own; it may still open
     * something there explicitly. */
    return !strncmp(path, "/home/", 6) || !strcmp(path, "/home") || !strncmp(path, "/var/home/", 10);
}

/* A pattern with a slash is a path prefix; otherwise it matches any one
 * path component ("node_modules" excludes every node_modules folder). */
bool osd_path_excluded(const char *path)
{
    for (size_t i = 0; i < nexcluded; i++) {
        const char *x = excluded[i];
        size_t l = strlen(x);
        if (strchr(x, '/')) {
            if (strncmp(path, x, l) == 0 && (path[l] == '/' || path[l] == 0)) return true;
            continue;
        }
        for (const char *p = path; (p = strstr(p, x)); p += l)
            if ((p == path || p[-1] == '/') && (p[l] == '/' || p[l] == 0)) return true;
    }
    return false;
}

size_t osd_objects_pending(void)
{
    size_t n = inflight;
    for (size_t i = 0; i < nobjs; i++) n += objs[i]->queued;
    return n;
}

const char *osd_object_path(osdo_object *o)
{
    sobj *s = by_object(o);
    return s && !s->central ? s->path : NULL;
}

/* ------------------------------------------------------- loading (worker) */

static void handle_hex(const char *path, char *out, size_t n)
{
    _Alignas(struct file_handle) unsigned char buf[sizeof(struct file_handle) + MAX_HANDLE_SZ];
    struct file_handle *fh = (struct file_handle *)buf;
    const unsigned char *bytes = buf + offsetof(struct file_handle, f_handle);
    int mid;
    fh->handle_bytes = MAX_HANDLE_SZ;
    out[0] = 0;
    if (name_to_handle_at(AT_FDCWD, path, fh, &mid, 0) < 0) return;
    size_t o = (size_t)snprintf(out, n, "fh:%x:", fh->handle_type);
    for (unsigned i = 0; i < fh->handle_bytes && o + 3 < n; i++)
        o += (size_t)snprintf(out + o, n - o, "%02x", bytes[i]);
}

static osd_props *class_props(osd_loaded *ld, const char *cls)
{
    for (int i = 0; i < ld->nc; i++)
        if (strcmp(ld->c[i].cls, cls) == 0) return &ld->c[i].props;
    if (ld->nc == OSD_MAX_CLASSES) return NULL;
    snprintf(ld->c[ld->nc].cls, sizeof ld->c[ld->nc].cls, "%s", cls);
    osd_props_init(&ld->c[ld->nc].props);
    return &ld->c[ld->nc++].props;
}

static void overlay_prop(const char *cls, const char *prop, char type, const void *val, uint32_t len, void *user)
{
    osd_props *p = class_props(user, cls);
    if (p) osd_props_set(p, prop, type, val, len);
}

void osd_loaded_free(osd_loaded *ld)
{
    for (int i = 0; i < ld->nc; i++) osd_props_free(&ld->c[i].props);
    ld->nc = 0;
}

static bool ends_with(const char *s, const char *suffix)
{
    size_t a = strlen(s), b = strlen(suffix);
    return a >= b && strcmp(s + a - b, suffix) == 0;
}

/* The first matching "Key=value" line within the given [group]. */
static bool ini_value(const char *text, const char *group, const char *key, char *out, size_t n)
{
    bool in = false;
    size_t kl = strlen(key);
    for (const char *line = text; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
        const char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) : strlen(line);
        if (line[0] == '[') { in = len == strlen(group) && strncmp(line, group, len) == 0; continue; }
        if (in && len > kl && strncmp(line, key, kl) == 0 && line[kl] == '=') {
            snprintf(out, n, "%.*s", (int)(len - kl - 1), line + kl + 1);
            return true;
        }
    }
    return false;
}

/* A desktop entry's Name in the user's language (Name[ko_KR], Name[ko]),
 * else Name. */
static bool ini_localized(const char *text, const char *key, char *out, size_t n)
{
    const char *lang = getenv("LC_ALL");
    if (!lang || !*lang) lang = getenv("LC_MESSAGES");
    if (!lang || !*lang) lang = getenv("LANG");
    if (lang && *lang && strcmp(lang, "C") && strcmp(lang, "POSIX")) {
        char l[64], k[96];
        snprintf(l, sizeof l, "%s", lang);
        l[strcspn(l, ".@")] = 0;   /* ko_KR.UTF-8 -> ko_KR */
        for (int pass = 0; pass < 2; pass++) {
            if (pass) { char *u = strchr(l, '_'); if (!u) break; *u = 0; }   /* then ko */
            snprintf(k, sizeof k, "%s[%s]", key, l);
            if (ini_value(text, "[Desktop Entry]", k, out, n) && *out) return true;
        }
    }
    return ini_value(text, "[Desktop Entry]", key, out, n);
}

static void read_object_file(osd_loaded *ld)
{
    bool desk = ends_with(ld->path, ".desktop"), osdobj = ends_with(ld->path, ".osdobj");
    if (!desk && !osdobj) return;
    char buf[32768];   /* (entries with many languages) */
    int fd = open(ld->path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n < 0) return;
    buf[n] = 0;
    if (desk) {
        char type[64] = "";
        ini_value(buf, "[Desktop Entry]", "Type", type, sizeof type);
        if (strcmp(type, "Application") != 0) return;   /* links and directories stay data files */
        snprintf(ld->obj_class, sizeof ld->obj_class, "OsdProgram");
        ini_localized(buf, "Name", ld->desk_name, sizeof ld->desk_name);
        ini_value(buf, "[Desktop Entry]", "Exec", ld->desk_exec, sizeof ld->desk_exec);
    } else if (!ini_value(buf, "[Objectspace Object]", "Class", ld->obj_class, sizeof ld->obj_class)) {
        snprintf(ld->obj_class, sizeof ld->obj_class, "OsdAbstract");
    } else if (!strcmp(ld->obj_class, "OsdShadow")) {
        char id[OSD_ID_LEN + 8] = "";
        ini_value(buf, "[Objectspace Object]", "Target", id, sizeof id);
        if (strlen(id) == OSD_ID_LEN) memcpy(ld->shadow_of, id, OSD_ID_LEN + 1);
        ini_value(buf, "[Objectspace Object]", "TargetPath", ld->link_target, sizeof ld->link_target);
    }
}

void osd_object_filename(const char *folder, const char *cls, const char *title, int n, char *out, size_t len)
{
    char safe[NAME_MAX - 16];
    snprintf(safe, sizeof safe, "%s", title && *title ? title : cls);
    for (char *p = safe; *p; p++)
        if (*p == '/' || (unsigned char)*p < 0x20) *p = '-';
    if (safe[0] == '.') safe[0] = '_';
    osdo_class *c = osdo_find_class(cls);
    const char *ext = !c ? "" : osdo_subclass_of(c, OsdProgramClass) ? ".desktop" :
                      osdo_subclass_of(c, OsdAbstractClass) ? ".osdobj" : "";
    if (n <= 1) snprintf(out, len, "%s/%s%s", folder, safe, ext);
    else snprintf(out, len, "%s/%s (%d)%s", folder, safe, n, ext);
}

int osd_object_file_create(const char *path, const char *cls, const char *title)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);   /* never overwrite */
    if (fd < 0) return errno;
    osdo_class *c = osdo_find_class(cls);
    if (c && osdo_subclass_of(c, OsdProgramClass))
        dprintf(fd, "[Desktop Entry]\nType=Application\nName=%s\nExec=\n", title ? title : "Program");
    else if (c && osdo_subclass_of(c, OsdAbstractClass))
        dprintf(fd, "[Objectspace Object]\nVersion=1\nClass=%s\n", cls);
    close(fd);
    return 0;
}

/* Keep a program's .desktop file in step with its title and command, in
 * place (same inode, so its attributes stay). */
static void update_desktop_file(const char *path, const char *name, const char *exec)
{
    char buf[16384];
    int fd = open(path, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    ssize_t n = read(fd, buf, sizeof buf - 1);
    if (n < 0) { close(fd); return; }
    buf[n] = 0;
    char out[sizeof buf + 2048];
    size_t o = 0;
    bool in = false, did_name = false, did_exec = false;
    for (char *line = buf; line && *line;) {
        char *end = strchr(line, '\n');
        size_t len = end ? (size_t)(end - line) : strlen(line);
        if (line[0] == '[') in = strncmp(line, "[Desktop Entry]", len) == 0 && len == 15;
        if (in && name && !did_name && strncmp(line, "Name=", 5) == 0) {
            o += (size_t)snprintf(out + o, sizeof out - o, "Name=%s\n", name);
            did_name = true;
        } else if (in && exec && !did_exec && strncmp(line, "Exec=", 5) == 0) {
            o += (size_t)snprintf(out + o, sizeof out - o, "Exec=%s\n", exec);
            did_exec = true;
        } else {
            o += (size_t)snprintf(out + o, sizeof out - o, "%.*s\n", (int)len, line);
        }
        if (o >= sizeof out) break;
        line = end ? end + 1 : NULL;
    }
    if (o < sizeof out && lseek(fd, 0, SEEK_SET) == 0 && write(fd, out, o) == (ssize_t)o) {
        if (ftruncate(fd, (off_t)o) < 0) { /* leave as written */ }
    }
    close(fd);
}

/* A central object: its rows are all there is. */
static void load_central(const char *id, osd_loaded *ld)
{
    if (strlen(id) != OSD_ID_LEN || !osd_db_vobj_vol(db, id, ld->vol, sizeof ld->vol)) { ld->err = ENOENT; return; }
    ld->central = true;
    memcpy(ld->id, id, OSD_ID_LEN + 1);
    snprintf(ld->locator, sizeof ld->locator, "vobj:%s", id);
    ld->owned = ld->writable = true;   /* this user's own rows */
    ld->xattr_ok = false;
    osd_db_get_locator(db, ld->vol, ld->locator, overlay_prop, ld);
    osd_props *w = class_props(ld, "Objectspace");
    char *v = NULL;
    if (w && osd_props_str(w, "class", &v)) snprintf(ld->obj_class, sizeof ld->obj_class, "%s", v);
    free(v);
    v = NULL;
    if (w && osd_props_str(w, "folder", &v) && strlen(v) == OSD_ID_LEN) memcpy(ld->folder_id, v, OSD_ID_LEN + 1);
    free(v);
    v = NULL;
    if (w && osd_props_str(w, "target", &v) && strlen(v) == OSD_ID_LEN) memcpy(ld->shadow_of, v, OSD_ID_LEN + 1);
    free(v);
    if (!ld->obj_class[0]) ld->err = ENOENT;
}

void osd_load(const char *target, bool assign_id, osd_loaded *ld)
{
    memset(ld, 0, sizeof *ld);
    if (strncmp(target, "vobj:", 5) == 0) { load_central(target + 5, ld); return; }
    if (strncmp(target, "id:", 3) == 0) {
        /* An object named by ID: find where it was last seen. */
        char vol[OSD_VOLID_MAX], rel[PATH_MAX];
        osd_volume v;
        if (osd_db_get_location(db, target + 3, vol, sizeof vol, rel, sizeof rel) < 0 ||
            !osd_volume_for_uuid(vol, &v)) {
            load_central(target + 3, ld);   /* or a central object */
            return;
        }
        snprintf(ld->path, sizeof ld->path, "%s%s%s", v.mnt, strcmp(v.mnt, "/") ? "/" : "", rel);
    } else {
        snprintf(ld->path, sizeof ld->path, "%s", target);
    }
    if (lstat(ld->path, &ld->st) < 0) { ld->err = errno; return; }

    osd_volume v;
    if (!osd_volume_for_path(ld->path, &v)) { ld->err = ENODEV; return; }
    snprintf(ld->vol, sizeof ld->vol, "%s", v.uuid);
    snprintf(ld->rel, sizeof ld->rel, "%s", osd_volume_relpath(&v, ld->path));
    ld->owned = ld->st.st_uid == geteuid();
    ld->writable = access(ld->path, W_OK) == 0 && !v.ro;
    if (S_ISREG(ld->st.st_mode)) read_object_file(ld);
    if (S_ISLNK(ld->st.st_mode)) {   /* a plain file-system link (shadows are .osdobj files) */
        ssize_t n = readlink(ld->path, ld->link_target, sizeof ld->link_target - 1);
        ld->link_target[n < 0 ? 0 : n] = 0;
    }

    /* Does the filesystem take user attributes? Probe the user namespace
     * itself: FAT, for one, lists security labels but refuses user.*. */
    char probe[1];
    ld->xattr_ok = !S_ISLNK(ld->st.st_mode) &&
                   (lgetxattr(ld->path, "user.osd.probe", probe, 0) >= 0 || errno != ENOTSUP);
    /* (tests: a network share standing in by a plain folder, taken as one
     * without attributes, as GNOME's FUSE shares and most SMB mounts are) */
    if (ld->xattr_ok && getenv("OSD_NET_NO_XATTR") && osd_volume_is_net(&v)) ld->xattr_ok = false;
    /* Shared state: every user.osd.<Class> attribute on the file. */
    char names[8192];
    ssize_t nl = ld->xattr_ok ? llistxattr(ld->path, names, sizeof names) : -1;
    if (ld->xattr_ok && osd_attr_get_id(ld->path, ld->id)) { /* has an ID */ }
    for (ssize_t o = 0; nl > 0 && o < nl; o += (ssize_t)strlen(names + o) + 1) {
        const char *n = names + o;
        if (strncmp(n, OSD_ATTR_PREFIX, strlen(OSD_ATTR_PREFIX)) != 0 || strcmp(n, OSD_ATTR_ID) == 0) continue;
        osd_props *p = class_props(ld, n + strlen(OSD_ATTR_PREFIX));
        if (p) osd_attr_read(ld->path, n + strlen(OSD_ATTR_PREFIX), p);
    }

    /* The locator for this user's own rows. */
    if (ld->id[0]) snprintf(ld->locator, sizeof ld->locator, "%s", ld->id);
    else if (!ld->xattr_ok) snprintf(ld->locator, sizeof ld->locator, "path:%s", ld->rel);
    else handle_hex(ld->path, ld->locator, sizeof ld->locator);
    if (!ld->locator[0]) snprintf(ld->locator, sizeof ld->locator, "path:%s", ld->rel);

    /* Per-user state on top: overlays, own layouts, state for files without
     * attributes. Its "@id" is the ID this user gave a file it cannot tag. */
    osd_db_get_locator(db, ld->vol, ld->locator, overlay_prop, ld);
    osd_props *op = class_props(ld, "OsdObject");
    char *dbid = NULL;
    if (op && osd_props_str(op, "@id", &dbid)) {
        if (!ld->id[0] && strlen(dbid) == OSD_ID_LEN) memcpy(ld->id, dbid, OSD_ID_LEN + 1);
        osd_props_remove(op, "@id");
    }
    free(dbid);
    /* a special folder's class (Objectspace "class": Trash Can, Drives, ...) */
    if (S_ISDIR(ld->st.st_mode)) {
        osd_props *w = class_props(ld, "Objectspace");
        char *cv = NULL;
        if (w && osd_props_str(w, "class", &cv)) snprintf(ld->obj_class, sizeof ld->obj_class, "%s", cv);
        free(cv);
    }

    if (assign_id && !ld->id[0] && !osd_path_excluded(ld->path)) {
        char cand[OSD_ID_LEN + 1];
        osd_new_id(cand);
        if (ld->xattr_ok && ld->writable && osd_attr_assign_id(ld->path, cand, ld->id) == OSD_A_OK) {
            /* stored on the file (another writer's ID wins if it was first) */
        } else {
            char key[PATH_MAX + 128];
            osd_db_key(key, sizeof key, ld->locator, "OsdObject", "@id");
            osd_db_put(db, ld->vol, key, 's', cand, OSD_ID_LEN);
            memcpy(ld->id, cand, OSD_ID_LEN + 1);
        }
    }
    if (ld->id[0]) osd_db_set_location(db, ld->id, ld->vol, ld->rel);
}

/* ------------------------------------------------- objects (loop thread) */

/* A data file's class for its type: a class (a plug-in's) that declares the
 * type (object-properties-design.md 2.7), the exact type before a whole kind
 * ("image/png" before "image/" and a star); none: OsdDataFile. */
static osdo_class *class_for_type(const char *path)
{
    size_t n = osdo_class_count();
    bool any = false;
    for (size_t i = 0; i < n && !any; i++) any = osdo_class_at(i)->ntypes > 0 && !osdo_class_at(i)->is_meta;
    if (!any) return OsdDataFileClass;   /* (no file read: no class wants a type) */
    const char *mime = osd_file_mime(path, NULL);   /* (set on it, else its name's, else its contents') */
    if (!mime) return OsdDataFileClass;
    const char *sl = strchr(mime, '/');
    osdo_class *kind = NULL;
    for (size_t i = 0; i < n; i++) {
        osdo_class *c = osdo_class_at(i);
        if (c->is_meta || !c->ntypes || !osdo_subclass_of(c, OsdDataFileClass)) continue;
        for (size_t t = 0; t < c->ntypes; t++) {
            const char *ty = c->types[t];
            if (!strcmp(ty, mime)) return osdo_resolve_class(c);
            size_t tl = strlen(ty);
            if (!kind && sl && tl >= 2 && ty[tl - 1] == '*' && ty[tl - 2] == '/' && (size_t)(sl - mime) == tl - 2 && !strncmp(ty, mime, tl - 2))
                kind = c;
        }
    }
    return kind ? osdo_resolve_class(kind) : OsdDataFileClass;
}

static osdo_class *class_for(const osd_loaded *ld)
{
    mode_t m = ld->st.st_mode;
    if (S_ISDIR(m)) {
        /* a special folder (Trash Can, Drives, ...): its class stored on it
         * (Objectspace "class"), if it is a kind of folder */
        if (ld->obj_class[0]) {
            osdo_class *c = osdo_find_class(ld->obj_class);
            if (c && !c->is_meta && osdo_subclass_of(c, OsdFolderClass)) return c;
        }
        return OsdFolderClass;
    }
    if (S_ISREG(m) && ld->obj_class[0]) {
        osdo_class *c = osdo_find_class(ld->obj_class);
        return c && !c->is_meta && osdo_subclass_of(c, OsdAbstractClass) ? c : OsdAbstractClass;
    }
    if (S_ISREG(m)) return class_for_type(ld->path);
    return OsdFileSystemClass;   /* user-made symlinks and special files */
}

static void apply_loaded(sobj *s, osd_loaded *ld)
{
    s->nlink = ld->st.st_nlink;
    s->mtime = ld->st.st_mtim;
    OsdObjectData *d = OsdObject_data(s->o);
    if (ld->id[0]) memcpy(d->id, ld->id, sizeof d->id);
    for (int i = 0; i < ld->nc; i++) osd_state_load(s->o, ld->c[i].cls, &ld->c[i].props);
    OsdObject_osdRestoreProperties(s->o);
    /* A program's .desktop file is the source of its command and default
     * title, so other desktops and Objectspace agree. */
    if (osdo_is_a(s->o, OsdProgramClass)) {
        if (ld->desk_exec[0] && !OsdProgram_data(s->o)->command) OsdProgram_data(s->o)->command = strdup(ld->desk_exec);
        if (ld->desk_name[0] && !d->title) d->title = strdup(ld->desk_name);
    }
    s->ctime = ld->st.st_ctim;
    snprintf(s->path, sizeof s->path, "%s", ld->path);
    snprintf(s->vol, sizeof s->vol, "%s", ld->vol);
    snprintf(s->rel, sizeof s->rel, "%s", ld->rel);
    snprintf(s->locator, sizeof s->locator, "%s", ld->locator);
    s->xattr_ok = ld->xattr_ok;
    s->writable = ld->writable;
    s->owned = ld->owned;
}

static osdo_object *central_from_loaded(osd_loaded *ld)
{
    sobj *s = by_central(ld->id);
    if (s) {
        if (!s->queued && !s->saving && !OsdObject_data(s->o)->dirty) {
            for (int i = 0; i < ld->nc; i++) osd_state_load(s->o, ld->c[i].cls, &ld->c[i].props);
            OsdObject_osdRestoreProperties(s->o);
        }
        memcpy(s->folder_id, ld->folder_id, sizeof s->folder_id);
        return s->o;
    }
    if (nobjs == capobjs) {
        size_t ncap = capobjs ? capobjs * 2 : 64;
        sobj **n = realloc(objs, ncap * sizeof *n);
        if (!n) return NULL;
        objs = n;
        capobjs = ncap;
    }
    osdo_class *c = osdo_find_class(ld->obj_class);
    if (!c || c->is_meta || !osdo_subclass_of(c, OsdAbstractClass)) c = OsdAbstractClass;
    s = calloc(1, sizeof *s);
    s->o = osdo_new(c);
    if (!s->o) { free(s); return NULL; }
    s->central = true;
    memcpy(s->folder_id, ld->folder_id, sizeof s->folder_id);
    if (strcmp(c->name, ld->obj_class)) snprintf(s->declared_class, sizeof s->declared_class, "%s", ld->obj_class);
    OsdObjectData *d = OsdObject_data(s->o);
    memcpy(d->id, ld->id, sizeof d->id);
    for (int i = 0; i < ld->nc; i++) osd_state_load(s->o, ld->c[i].cls, &ld->c[i].props);
    OsdObject_osdRestoreProperties(s->o);
    snprintf(s->vol, sizeof s->vol, "%s", ld->vol);
    snprintf(s->locator, sizeof s->locator, "%s", ld->locator);
    s->writable = s->owned = true;
    objs[nobjs++] = s;
    return s->o;
}

osdo_object *osd_object_from_loaded(osd_loaded *ld)
{
    if (ld->err) return NULL;
    if (ld->central) return central_from_loaded(ld);
    sobj *s = by_inode(ld->st.st_dev, ld->st.st_ino);
    if (!s && S_ISLNK(ld->st.st_mode)) {
        /* A shadow's symlink is replaced when it is rewritten: same object. */
        s = osd_sobj_by_path(ld->path);
        if (s) { s->dev = ld->st.st_dev; s->ino = ld->st.st_ino; }
    }
    if (s) {
        /* Changed on disk since we read it (another process or user)? Reload,
         * unless we have unsaved changes of our own; our save merges then. */
        bool changed = s->ctime.tv_sec != ld->st.st_ctim.tv_sec || s->ctime.tv_nsec != ld->st.st_ctim.tv_nsec ||
                       strcmp(s->path, ld->path) != 0;
        if (changed && !s->queued && !s->saving && !OsdObject_data(s->o)->dirty) apply_loaded(s, ld);
        else if (ld->id[0] && !OsdObject_data(s->o)->id[0]) memcpy(OsdObject_data(s->o)->id, ld->id, OSD_ID_LEN + 1);
        return s->o;
    }
    if (nobjs == capobjs) {
        size_t ncap = capobjs ? capobjs * 2 : 64;
        sobj **n = realloc(objs, ncap * sizeof *n);
        if (!n) return NULL;
        objs = n;
        capobjs = ncap;
    }
    s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->o = osdo_new(class_for(ld));   /* replacements apply */
    if (!s->o) { free(s); return NULL; }
    s->dev = ld->st.st_dev;
    s->ino = ld->st.st_ino;
    if (osdo_is_a(s->o, OsdFileSystemClass)) OsdFileSystem_osdSetPath(s->o, ld->path);
    if (ld->obj_class[0] && strcmp(s->o->cls->name, ld->obj_class) != 0 && !osdo_find_class(ld->obj_class))
        snprintf(s->declared_class, sizeof s->declared_class, "%s", ld->obj_class);   /* not installed here */
    apply_loaded(s, ld);
    objs[nobjs++] = s;
    /* Follow it from now on: its folder's entries, and a folder's own. */
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", ld->path);
    char *slash = strrchr(dir, '/');
    if (slash && slash != dir) { *slash = 0; osd_tracker_watch(dir); }
    if (S_ISDIR(ld->st.st_mode)) {
        osd_tracker_watch(ld->path);
        osd_shadows_folder_seen(ld->path);   /* the shadows in it, so they follow their targets */
    }
    if (ld->shadow_of[0]) osd_shadows_file_seen(ld->path);   /* index it */
    osd_tracker_object_at(ld->path);
    return s->o;
}

/* ------------------------------------------------------------- saving */

struct cls_change {
    char cls[64];
    osd_props set;
    char **removed;
    size_t nremoved;
};

struct save_job {
    sobj *s;                   /* loop-thread pointer; workers only read the copies */
    bool busy;                 /* a class went to the overlay because the file was locked */
    bool retry_only;           /* move overlay values for busy classes back to the file */
    char path[PATH_MAX], vol[OSD_VOLID_MAX], rel[PATH_MAX], locator[PATH_MAX + 16];
    bool xattr_ok, writable, owned;
    char id[OSD_ID_LEN + 1];          /* in: current ID; out: assigned ID */
    char *desk_name, *desk_exec;      /* a program's .desktop file to update, if set */
    struct cls_change *ch;
    size_t nch;
    int failures;
};

static void db_write_props(struct save_job *j, const char *cls, const osd_props *set,
                           char *const *removed, size_t nremoved)
{
    char key[PATH_MAX + 128];
    for (size_t i = 0; set && i < set->n; i++) {
        osd_db_key(key, sizeof key, j->locator, cls, set->p[i].key);
        if (osd_db_put(db, j->vol, key, set->p[i].type, set->p[i].val, set->p[i].len) < 0) j->failures++;
    }
    for (size_t i = 0; i < nremoved; i++) {
        osd_db_key(key, sizeof key, j->locator, cls, removed[i]);
        osd_db_delete(db, j->vol, key);
    }
}

static void save_work(void *arg)
{
    struct save_job *j = arg;
    /* Lazy identity: storing something is what gives an object its ID. */
    if (!j->id[0]) {
        char cand[OSD_ID_LEN + 1];
        osd_new_id(cand);
        if (j->xattr_ok && j->writable && osd_attr_assign_id(j->path, cand, j->id) == OSD_A_OK) {
            snprintf(j->locator, sizeof j->locator, "%s", j->id);
        } else {
            char key[PATH_MAX + 128];
            osd_db_key(key, sizeof key, j->locator, "OsdObject", "@id");
            osd_db_put(db, j->vol, key, 's', cand, OSD_ID_LEN);
            memcpy(j->id, cand, OSD_ID_LEN + 1);
        }
    }
    for (size_t c = 0; c < j->nch; c++) {
        struct cls_change *ch = &j->ch[c];
        /* Icon positions in a folder the user does not own are per user. */
        osd_props personal;
        osd_props_init(&personal);
        if (strcmp(ch->cls, "OsdFolder") == 0 && !j->owned) {
            for (size_t i = 0; i < ch->set.n;) {
                if (strncmp(ch->set.p[i].key, "pos:", 4) == 0) {
                    osd_props_set(&personal, ch->set.p[i].key, ch->set.p[i].type, ch->set.p[i].val, ch->set.p[i].len);
                    osd_props_remove(&ch->set, ch->set.p[i].key);
                } else {
                    i++;
                }
            }
            db_write_props(j, ch->cls, &personal, NULL, 0);
        }
        osd_props_free(&personal);
        if (ch->set.n == 0 && ch->nremoved == 0) continue;
        osd_astatus st = OSD_A_NOTSUP;
        if (j->xattr_ok && j->writable)
            st = osd_attr_update(j->path, ch->cls, &ch->set, (const char *const *)ch->removed, LOCK_WAIT_MS, NULL, NULL);
        if (st == OSD_A_OK && j->retry_only) {
            /* Back in the shared attribute: drop the overlay copies. */
            char key[PATH_MAX + 128];
            for (size_t i = 0; i < ch->set.n; i++) {
                osd_db_key(key, sizeof key, j->locator, ch->cls, ch->set.p[i].key);
                osd_db_delete(db, j->vol, key);
            }
        } else if (st != OSD_A_OK && !j->retry_only) {
            /* No permission, no attributes, too big, or lock not obtained:
             * keep it in this user's overlay. A busy file is retried. */
            db_write_props(j, ch->cls, &ch->set, ch->removed, ch->nremoved);
            if (st == OSD_A_BUSY) j->busy = true;
        } else if (st == OSD_A_BUSY) {
            j->busy = true;
        }
    }
    if (j->id[0] && j->path[0]) osd_db_set_location(db, j->id, j->vol, j->rel);   /* not for central objects */
    if ((j->desk_name || j->desk_exec) && j->writable) update_desktop_file(j->path, j->desk_name, j->desk_exec);
}

static void schedule_flush(void);
static void schedule_retry(int ms);

static void save_done(void *arg)
{
    struct save_job *j = arg;
    sobj *s = j->s;
    if (s->forgotten) {
        s->saving = false;
        for (size_t c = 0; c < j->nch; c++) {
            osd_props_free(&j->ch[c].set);
            for (size_t i = 0; i < j->ch[c].nremoved; i++) free(j->ch[c].removed[i]);
            free(j->ch[c].removed);
        }
        free(j->ch);
        free(j);
        inflight--;
        osdo_unref(s->o);
        free(s);
        return;
    }
    if (j->id[0] && !OsdObject_data(s->o)->id[0]) memcpy(OsdObject_data(s->o)->id, j->id, OSD_ID_LEN + 1);
    snprintf(s->locator, sizeof s->locator, "%s", j->locator);
    s->saving = false;
    free(j->desk_name);
    free(j->desk_exec);
    bool was_retry = j->retry_only, busy = j->busy;
    for (size_t c = 0; c < j->nch; c++) {
        osd_props_free(&j->ch[c].set);
        for (size_t i = 0; i < j->ch[c].nremoved; i++) free(j->ch[c].removed[i]);
        free(j->ch[c].removed);
    }
    free(j->ch);
    free(j);
    inflight--;
    /* A busy file: try again later, backing off up to a minute. */
    if (busy) {
        s->retry = true;
        s->retry_delay_ms = s->retry_delay_ms ? (s->retry_delay_ms * 2 > 60000 ? 60000 : s->retry_delay_ms * 2) : 1000;
        schedule_retry(s->retry_delay_ms);
    } else if (was_retry) {
        s->retry = false;
        s->retry_delay_ms = 0;
    }
    if (!was_retry && osd_on_saved) osd_on_saved(s);
    /* Written: say so again. Clients that read the object from storage
     * (folder listings, for titles and icons) read it before the write
     * when the change was first announced. */
    if (!busy && osd_on_changed) osd_on_changed(s->o);
    if (s->queued) schedule_flush();
    if (osd_objects_pending() == 0) {
        struct flush_waiter *w = waiters;
        waiters = NULL;
        while (w) {
            struct flush_waiter *next = w->next;
            w->done(w->arg);
            free(w);
            w = next;
        }
    }
}

/* Snapshot the touched keys of each class, then hand them to a worker. */
static void start_save(sobj *s)
{
    s->queued = false;
    if (s->path[0] && osd_path_excluded(s->path)) {
        /* Excluded paths keep no Objectspace state (design: Excluded paths). */
        OsdObject_osdSaveState(s->o);
        OsdObject_data(s->o)->dirty = 0;
        osd_state *st = OsdObject_data(s->o)->state;
        for (size_t c = 0; st && c < st->n; c++) osd_state_clear_touched(&st->c[c]);
        return;
    }
    OsdObject_osdSaveState(s->o);
    OsdObject_data(s->o)->dirty = 0;
    osd_state *st = OsdObject_data(s->o)->state;
    struct save_job *j = calloc(1, sizeof *j);
    if (!j) return;
    j->s = s;
    snprintf(j->path, sizeof j->path, "%s", s->path);
    snprintf(j->vol, sizeof j->vol, "%s", s->vol);
    snprintf(j->rel, sizeof j->rel, "%s", s->rel);
    snprintf(j->locator, sizeof j->locator, "%s", s->locator);
    memcpy(j->id, OsdObject_data(s->o)->id, sizeof j->id);
    j->xattr_ok = s->xattr_ok;
    j->writable = s->writable;
    j->owned = s->owned;
    j->ch = calloc(st ? st->n + 1 : 1, sizeof *j->ch);
    for (size_t c = 0; st && c < st->n; c++) {
        osd_cstate *cs = &st->c[c];
        if (!cs->ntouched) continue;
        struct cls_change *ch = &j->ch[j->nch++];
        snprintf(ch->cls, sizeof ch->cls, "%s", cs->cls);
        osd_props_init(&ch->set);
        ch->removed = calloc(cs->ntouched + 1, sizeof *ch->removed);
        for (size_t k = 0; k < cs->ntouched; k++) {
            const osd_prop *p = osd_props_get(&cs->props, cs->touched[k]);
            if (p) osd_props_set(&ch->set, p->key, p->type, p->val, p->len);
            else ch->removed[ch->nremoved++] = strdup(cs->touched[k]);
        }
        osd_state_clear_touched(cs);
    }
    if (osdo_is_a(s->o, OsdProgramClass) && strlen(s->path) > 8 && !strcmp(s->path + strlen(s->path) - 8, ".desktop")) {
        const char *t = OsdObject_data(s->o)->title, *c = OsdProgram_data(s->o)->command;
        j->desk_name = t ? strdup(t) : NULL;
        j->desk_exec = c ? strdup(c) : NULL;
    }
    s->saving = true;
    inflight++;
    osdo_defer(loop, "save object", save_work, save_done, j);
}

static int retry_fd = -1;

static void start_retry(sobj *s)
{
    osd_state *st = OsdObject_data(s->o)->state;
    struct save_job *j = calloc(1, sizeof *j);
    if (!j || !st) { free(j); s->retry = false; return; }
    j->s = s;
    j->retry_only = true;
    snprintf(j->path, sizeof j->path, "%s", s->path);
    snprintf(j->vol, sizeof j->vol, "%s", s->vol);
    snprintf(j->rel, sizeof j->rel, "%s", s->rel);
    snprintf(j->locator, sizeof j->locator, "%s", s->locator);
    memcpy(j->id, OsdObject_data(s->o)->id, sizeof j->id);
    j->xattr_ok = s->xattr_ok;
    j->writable = s->writable;
    j->owned = s->owned;
    j->ch = calloc(st->n + 1, sizeof *j->ch);
    for (size_t c = 0; c < st->n; c++) {
        struct cls_change *ch = &j->ch[j->nch++];
        snprintf(ch->cls, sizeof ch->cls, "%s", st->c[c].cls);
        osd_props_init(&ch->set);
        for (size_t k = 0; k < st->c[c].props.n; k++) {
            const osd_prop *p = &st->c[c].props.p[k];
            if (strncmp(p->key, "pos:", 4) == 0 && !s->owned) continue;   /* stays personal */
            osd_props_set(&ch->set, p->key, p->type, p->val, p->len);
        }
    }
    s->saving = true;
    inflight++;
    osdo_defer(loop, "retry busy save", save_work, save_done, j);
}

static void on_retry(int fd, short rev, void *arg)
{
    (void)rev; (void)arg;
    uint64_t n;
    ssize_t r = read(fd, &n, sizeof n);
    (void)r;
    for (size_t i = 0; i < nobjs; i++)
        if (objs[i]->retry && !objs[i]->saving && !objs[i]->queued) start_retry(objs[i]);
}

static void schedule_retry(int ms)
{
    struct itimerspec its = { .it_value = { ms / 1000, (long)(ms % 1000) * 1000000L } };
    timerfd_settime(retry_fd, 0, &its, NULL);
}

static void flush_now(void)
{
    for (size_t i = 0; i < nobjs; i++)
        if (objs[i]->queued && !objs[i]->saving) start_save(objs[i]);
}

static void on_timer(int fd, short rev, void *arg)
{
    (void)rev; (void)arg;
    uint64_t n;
    ssize_t r = read(fd, &n, sizeof n);
    (void)r;
    timer_armed = false;
    flush_now();
}

static void schedule_flush(void)
{
    if (timer_armed) return;
    struct itimerspec its = { .it_value = { save_delay_ms / 1000, (long)(save_delay_ms % 1000) * 1000000L } };
    if (!its.it_value.tv_sec && !its.it_value.tv_nsec) its.it_value.tv_nsec = 1;
    timerfd_settime(timer_fd, 0, &its, NULL);
    timer_armed = true;
}

static void on_dirty(osdo_object *o)
{
    sobj *s = by_object(o);
    if (!s) return;
    s->queued = true;
    schedule_flush();   /* written after `save_delay_ms` of quiet (design: Write policy) */
}

void osd_objects_flush(void (*done)(void *), void *arg)
{
    flush_now();
    if (osd_objects_pending() == 0) { done(arg); return; }
    struct flush_waiter *w = calloc(1, sizeof *w);
    w->done = done;
    w->arg = arg;
    w->next = waiters;
    waiters = w;
}

void osd_objects_init(const osd_env *e, osd_db *d, osdo_loop *l, int delay_ms)
{
    env = e;
    db = d;
    loop = l;
    save_delay_ms = delay_ms;
    osd_on_dirty = on_dirty;
    timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    osdo_loop_watch_fd(loop, timer_fd, POLLIN, on_timer, NULL);
    retry_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    osdo_loop_watch_fd(loop, retry_fd, POLLIN, on_retry, NULL);
    excluded_load();
}

/* ---- updates from the change tracker */

struct loc_job { char id[OSD_ID_LEN + 1]; char vol[OSD_VOLID_MAX]; char rel[PATH_MAX]; };

static void loc_work(void *arg)
{
    struct loc_job *j = arg;
    osd_db_set_location(db, j->id, j->vol, j->rel);
}

static void free_arg(void *arg) { free(arg); }

void osd_sobj_set_path(sobj *s, const char *path)
{
    snprintf(s->path, sizeof s->path, "%s", path);
    osd_volume v;
    if (osd_volume_for_path(path, &v)) {
        snprintf(s->vol, sizeof s->vol, "%s", v.uuid);
        snprintf(s->rel, sizeof s->rel, "%s", osd_volume_relpath(&v, path));
    }
    if (osdo_is_a(s->o, OsdFileSystemClass)) OsdFileSystem_osdSetPath(s->o, path);
    OsdObject_osdObjectChanged(s->o);
    const char *id = OsdObject_data(s->o)->id;
    osd_shadows_target_moved(id, path);   /* shadows follow, into the trash too */
    if (id[0]) {
        struct loc_job *j = calloc(1, sizeof *j);
        memcpy(j->id, id, sizeof j->id);
        snprintf(j->vol, sizeof j->vol, "%s", s->vol);
        snprintf(j->rel, sizeof j->rel, "%s", s->rel);
        osdo_defer(loop, "location", loc_work, free_arg, j);
    }
}

void osd_sobj_set_inode(sobj *s, const struct stat *st)
{
    s->dev = st->st_dev;
    s->ino = st->st_ino;
    s->nlink = st->st_nlink;
    s->ctime = st->st_ctim;
    s->mtime = st->st_mtim;
    OsdObject_osdObjectChanged(s->o);
}

void osd_sobj_forget(sobj *s)
{
    for (size_t i = 0; i < nobjs; i++)
        if (objs[i] == s) {
            objs[i] = objs[--nobjs];
            break;
        }
    if (s->saving) { s->forgotten = true; return; }   /* freed when the save ends */
    osdo_unref(s->o);
    free(s);
}

void osd_sobj_snapshot(sobj *s, osd_loaded *out)
{
    memset(out, 0, sizeof *out);
    OsdObject_osdSaveState(s->o);
    osd_state *st = OsdObject_data(s->o)->state;
    for (size_t c = 0; st && c < st->n && out->nc < OSD_MAX_CLASSES; c++) {
        snprintf(out->c[out->nc].cls, sizeof out->c[out->nc].cls, "%s", st->c[c].cls);
        osd_props_init(&out->c[out->nc].props);
        for (size_t k = 0; k < st->c[c].props.n; k++) {
            const osd_prop *p = &st->c[c].props.p[k];
            osd_props_set(&out->c[out->nc].props, p->key, p->type, p->val, p->len);
        }
        out->nc++;
    }
    memcpy(out->id, OsdObject_data(s->o)->id, sizeof out->id);
}

void osd_objects_shutdown(void)
{
    for (size_t i = 0; i < nobjs; i++) {
        osdo_unref(objs[i]->o);
        free(objs[i]);
    }
    free(objs);
    objs = NULL;
    nobjs = capobjs = 0;
    osd_volumes_free(&vols);
    if (timer_fd >= 0) close(timer_fd);
    if (retry_fd >= 0) close(retry_fd);
    for (size_t i = 0; i < nexcluded; i++) free(excluded[i]);
    free(excluded);
    excluded = NULL;
    nexcluded = 0;
}

/* ------------------------------------------------------ central objects */

int osd_central_create(const char *vol, const char *folder_id, const char *cls, const char *title,
                       const char *target_id, char id[OSD_ID_LEN + 1])
{
    char key[PATH_MAX + 128], loc[64];
    osd_new_id(id);
    snprintf(loc, sizeof loc, "vobj:%s", id);
    osd_db_key(key, sizeof key, loc, "Objectspace", "folder");
    if (osd_db_put(db, vol, key, 's', folder_id, OSD_ID_LEN) < 0) return EIO;
    osd_db_key(key, sizeof key, loc, "Objectspace", "class");
    osd_db_put(db, vol, key, 's', cls, (uint32_t)strlen(cls));
    if (target_id && *target_id) {
        osd_db_key(key, sizeof key, loc, "Objectspace", "target");
        osd_db_put(db, vol, key, 's', target_id, OSD_ID_LEN);
    }
    if (title && *title) {
        osd_db_key(key, sizeof key, loc, "OsdObject", "title");
        osd_db_put(db, vol, key, 's', title, (uint32_t)strlen(title));
    }
    return 0;
}

int osd_central_in(const char *vol, const char *folder_id, void (*fn)(const char *vol, const char *id, void *user), void *user)
{
    return osd_db_vobjs_in(db, vol, folder_id, fn, user);
}

int osd_central_move(const char *id, const char *dest_vol, const char *dest_folder_id, bool copy, char new_id[OSD_ID_LEN + 1])
{
    char vol[OSD_VOLID_MAX], key[PATH_MAX + 128], loc[64];
    if (!osd_db_vobj_vol(db, id, vol, sizeof vol)) return ENOENT;
    if (copy) osd_new_id(new_id);
    else memcpy(new_id, id, OSD_ID_LEN + 1);
    if (copy || strcmp(vol, dest_vol)) {
        if (osd_db_vobj_copy(db, vol, id, dest_vol, new_id, !copy) < 0) return EIO;
    }
    snprintf(loc, sizeof loc, "vobj:%s", new_id);
    osd_db_key(key, sizeof key, loc, "Objectspace", "folder");
    return osd_db_put(db, dest_vol, key, 's', dest_folder_id, OSD_ID_LEN) < 0 ? EIO : 0;
}

bool osd_folder_keeps_files(const osd_loaded *folder)
{
    for (int i = 0; i < folder->nc; i++) {
        if (strcmp(folder->c[i].cls, "OsdFolder")) continue;
        int64_t v = 0;
        if (osd_props_int(&folder->c[i].props, "local", &v)) return v != 0;
    }
    return false;
}

int osd_set_folder_class(const char *path, const char *cls)
{
    osd_loaded ld;
    osd_load(path, true, &ld);
    int e = ld.err ? ld.err : !S_ISDIR(ld.st.st_mode) ? ENOTDIR : 0;
    if (!e) {
        char key[PATH_MAX + 128];
        /* by its ID (just given, if it had none: the locator was made before) */
        osd_db_key(key, sizeof key, ld.id[0] ? ld.id : ld.locator, "Objectspace", "class");
        e = osd_db_put(db, ld.vol, key, 's', cls, (uint32_t)strlen(cls)) < 0 ? EIO : 0;
    }
    osd_loaded_free(&ld);
    return e;
}

int osd_central_delete(const char *id)
{
    char vol[OSD_VOLID_MAX];
    if (!osd_db_vobj_vol(db, id, vol, sizeof vol)) return ENOENT;
    return osd_db_vobj_delete(db, vol, id) < 0 ? EIO : 0;
}

/* A central object as an .osdobj file in `folder` (a folder that keeps
 * objects as files, 0.8): the file named by its title (a shadow: by its
 * original's name), given the object's ID (a copy: a new one) and its
 * settings as attributes; the central rows gone (a move). A file system
 * without attributes: ENOTSUP (it stays central). `out`: the file. */
int osd_central_to_file(const char *id, const char *folder, bool copy, char *out, size_t on)
{
    char loc[64];
    snprintf(loc, sizeof loc, "vobj:%s", id);
    osd_loaded ld;
    osd_load(loc, false, &ld);
    if (ld.err) { int e = ld.err; osd_loaded_free(&ld); return e; }
    char probe[1];
    if (lgetxattr(folder, "user.osd.probe", probe, 0) < 0 && errno == ENOTSUP) { osd_loaded_free(&ld); return ENOTSUP; }
    char *title = NULL, target_path[PATH_MAX] = "";
    for (int i = 0; i < ld.nc; i++)
        if (!strcmp(ld.c[i].cls, "OsdObject")) osd_props_str(&ld.c[i].props, "title", &title);
    bool shadow = !strcmp(ld.obj_class, "OsdShadow");
    if (shadow && ld.shadow_of[0]) {
        osd_loaded t;
        char tid[OSD_ID_LEN + 8];
        snprintf(tid, sizeof tid, "id:%s", ld.shadow_of);
        osd_load(tid, false, &t);
        if (!t.err && t.path[0]) snprintf(target_path, sizeof target_path, "%s", t.path);
        osd_loaded_free(&t);
    }
    const char *name = title && *title ? title : NULL;
    char stem[NAME_MAX - 24];
    if (!name && target_path[0]) {
        const char *b = strrchr(target_path, '/');
        snprintf(stem, sizeof stem, "%s", b ? b + 1 : target_path);
        size_t sl = strlen(stem);
        if (sl > 7 && !strcmp(stem + sl - 7, ".osdobj")) stem[sl - 7] = 0;
        name = stem;
    }
    int fd = -1;
    for (int k = 1; k < 1000 && fd < 0; k++) {
        osd_object_filename(folder, ld.obj_class, name ? name : ld.obj_class, k, out, on);
        size_t ol = strlen(out);
        if (ol < 7 || strcmp(out + ol - 7, ".osdobj")) strncat(out, ".osdobj", on - ol - 1);   /* (a class not installed here) */
        fd = open(out, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
        if (fd < 0 && errno != EEXIST) { int e = errno; free(title); osd_loaded_free(&ld); return e; }
    }
    if (fd < 0) { free(title); osd_loaded_free(&ld); return EEXIST; }
    if (shadow) dprintf(fd, "[Objectspace Object]\nVersion=1\nClass=OsdShadow\nTarget=%s\nTargetPath=%s\n", ld.shadow_of, target_path);
    else dprintf(fd, "[Objectspace Object]\nVersion=1\nClass=%s\n", ld.obj_class);
    close(fd);
    char nid[OSD_ID_LEN + 1], got[OSD_ID_LEN + 1];
    if (copy) osd_new_id(nid);
    else memcpy(nid, id, OSD_ID_LEN + 1);
    if (osd_attr_assign_id(out, nid, got) != OSD_A_OK) { unlink(out); free(title); osd_loaded_free(&ld); return ENOTSUP; }
    for (int i = 0; i < ld.nc; i++) {
        if (!strcmp(ld.c[i].cls, "Objectspace") || !ld.c[i].props.n) continue;   /* (its folder, class, target: the file says them) */
        osd_attr_update(out, ld.c[i].cls, &ld.c[i].props, NULL, 1000, NULL, NULL);
    }
    osd_volume v;
    if (osd_volume_for_path(out, &v)) osd_db_set_location(db, nid, v.uuid, osd_volume_relpath(&v, out));
    if (!copy) osd_central_delete(id);
    free(title);
    osd_loaded_free(&ld);
    return 0;
}

/* An .osdobj file as a central object of the folder `folder_vol`/
 * `folder_id` (moved out of a folder that keeps files, 0.8): its class,
 * target and settings as rows by the same ID; the file gone. */
int osd_file_to_central(const char *path, const char *folder_vol, const char *folder_id, char id_out[OSD_ID_LEN + 1])
{
    osd_loaded ld;
    osd_load(path, false, &ld);
    if (ld.err || !ld.id[0] || !ld.obj_class[0] || !S_ISREG(ld.st.st_mode)) { int e = ld.err ? ld.err : EINVAL; osd_loaded_free(&ld); return e; }
    char loc[64], key[PATH_MAX + 128];
    snprintf(loc, sizeof loc, "vobj:%s", ld.id);
    osd_db_key(key, sizeof key, loc, "Objectspace", "folder");
    if (osd_db_put(db, folder_vol, key, 's', folder_id, OSD_ID_LEN) < 0) { osd_loaded_free(&ld); return EIO; }
    osd_db_key(key, sizeof key, loc, "Objectspace", "class");
    osd_db_put(db, folder_vol, key, 's', ld.obj_class, (uint32_t)strlen(ld.obj_class));
    if (ld.shadow_of[0]) {
        osd_db_key(key, sizeof key, loc, "Objectspace", "target");
        osd_db_put(db, folder_vol, key, 's', ld.shadow_of, OSD_ID_LEN);
    }
    for (int i = 0; i < ld.nc; i++) {
        if (!strcmp(ld.c[i].cls, "Objectspace")) continue;
        for (size_t k = 0; k < ld.c[i].props.n; k++) {
            const osd_prop *pr = &ld.c[i].props.p[k];
            osd_db_key(key, sizeof key, loc, ld.c[i].cls, pr->key);
            osd_db_put(db, folder_vol, key, pr->type, pr->val, pr->len);
        }
    }
    memcpy(id_out, ld.id, OSD_ID_LEN + 1);
    osd_loaded_free(&ld);
    if (unlink(path) < 0) { int e = errno; osd_central_delete(id_out); return e; }
    return 0;
}

/* ---- an object gone for good: its central shadows with it (0.8, the
 * owner's: a deleted share's shadow stayed, drawn as a data file; OS/2
 * deleted a deleted object's shadows) */

struct gone_shadow { char id[OSD_ID_LEN + 1], folder[PATH_MAX]; };

static void gone_shadow_now(void *arg)   /* loop */
{
    struct gone_shadow *g = arg;
    osd_central_forget(g->id);
    if (g->folder[0] && osd_on_central_change) osd_on_central_change(g->folder, g->id, 'd');
    free(g);
}

static void target_gone_now(void *arg)   /* loop: shadow files (.osdobj) of it */
{
    osd_shadows_target_deleted(arg);
    free(arg);
}

struct shadow_ids { char (*ids)[OSD_ID_LEN + 1]; size_t n; };

static void collect_shadow(const char *vol, const char *id, void *user)
{
    (void)vol;
    struct shadow_ids *s = user;
    s->ids = realloc(s->ids, (s->n + 1) * sizeof *s->ids);
    snprintf(s->ids[s->n++], OSD_ID_LEN + 1, "%s", id);
}

int osd_central_delete_all(const char *id)
{
    int e = osd_central_delete(id);
    if (e) return e;
    struct shadow_ids s = { 0 };
    osd_db_vobjs_shadowing(db, id, collect_shadow, &s);
    for (size_t i = 0; i < s.n; i++) {
        char t[OSD_ID_LEN + 8];
        snprintf(t, sizeof t, "vobj:%s", s.ids[i]);
        osd_loaded ld;
        osd_load(t, false, &ld);
        struct gone_shadow *g = calloc(1, sizeof *g);
        snprintf(g->id, sizeof g->id, "%s", s.ids[i]);
        if (!ld.err && ld.folder_id[0]) {
            char f[OSD_ID_LEN + 8];
            snprintf(f, sizeof f, "id:%s", ld.folder_id);
            osd_loaded fl;
            osd_load(f, false, &fl);
            if (!fl.err && !fl.central) snprintf(g->folder, sizeof g->folder, "%s", fl.path);
            osd_loaded_free(&fl);
        }
        osd_loaded_free(&ld);
        if (osd_central_delete(s.ids[i]) == 0 && loop) osdo_loop_post(loop, OSDO_Q_RESULTS, "shadow of a deleted object", gone_shadow_now, g);
        else free(g);
    }
    free(s.ids);
    if (loop) osdo_loop_post(loop, OSDO_Q_RESULTS, "shadow files of a deleted object", target_gone_now, strdup(id));
    return 0;
}

void osd_central_forget(const char *id)
{
    sobj *s = by_central(id);
    if (s) {
        osd_tracker_forget(s);   /* (a file with its ID noted as a possible copy of it: no longer) */
        osd_sobj_forget(s);
    }
}

/* ------------------------------------------------------- templates folder */

static char templates[PATH_MAX];

void osd_templates_init(void)
{
    const char *t = getenv("OSD_TEMPLATES_DIR"), *home = getenv("HOME"), *xdg = getenv("XDG_CONFIG_HOME");
    if (t && *t) { snprintf(templates, sizeof templates, "%s", t); return; }
    snprintf(templates, sizeof templates, "%s/Templates", home ? home : "");
    char cfg[PATH_MAX], line[PATH_MAX + 64];
    if (xdg && *xdg) snprintf(cfg, sizeof cfg, "%s/user-dirs.dirs", xdg);
    else snprintf(cfg, sizeof cfg, "%s/.config/user-dirs.dirs", home ? home : "");
    FILE *f = fopen(cfg, "re");
    while (f && fgets(line, sizeof line, f)) {
        if (strncmp(line, "XDG_TEMPLATES_DIR=\"", 19)) continue;
        char *v = line + 19, *e = strrchr(v, '"');
        if (!e) break;
        *e = 0;
        if (!strncmp(v, "$HOME", 5)) snprintf(templates, sizeof templates, "%s%s", home ? home : "", v + 5);
        else if (v[0] == '/') snprintf(templates, sizeof templates, "%s", v);
        break;
    }
    if (f) fclose(f);
    char real[PATH_MAX];
    if (realpath(templates, real)) snprintf(templates, sizeof templates, "%s", real);
}

const char *osd_templates_dir(void) { return templates; }

bool osd_in_templates(const char *path)
{
    size_t l = strlen(templates);
    if (!l || !path || strncmp(path, templates, l) || path[l] != '/') return false;
    const char *name = path + l + 1;
    return *name && *name != '.' && !strchr(name, '/');   /* a direct entry, not a hidden one */
}
