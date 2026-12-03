/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
#define _GNU_SOURCE
#ifndef OSD_PLUGINDIR
#define OSD_PLUGINDIR "/usr/lib/objectspace/plugins"
#endif
#include "osd_previews.h"

#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void config_dir(char *out, size_t n)
{
    const char *cfg = getenv("OSD_CONFIG_DIR"), *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (cfg && *cfg) snprintf(out, n, "%s", cfg);
    else if (xdg && *xdg) snprintf(out, n, "%s/objectspace", xdg);
    else snprintf(out, n, "%s/.config/objectspace", home ? home : "");
}

static int scan(const char *dir, osd_preview_kind *out, int n, int max)
{
    DIR *d = opendir(dir);
    if (!d) return n;
    struct dirent *de;
    /* (sorted: the same order every time) */
    char names[64][NAME_MAX + 1];
    int nn = 0;
    while ((de = readdir(d)) && nn < 64) {
        size_t l = strlen(de->d_name);
        if (l > 8 && !strcmp(de->d_name + l - 8, ".preview")) snprintf(names[nn++], sizeof names[0], "%s", de->d_name);
    }
    closedir(d);
    qsort(names, (size_t)nn, sizeof names[0], (int (*)(const void *, const void *))strcmp);
    for (int i = 0; i < nn && n < max; i++) {
        osd_preview_kind k = { 0 };
        snprintf(k.id, sizeof k.id, "%.*s", (int)(strlen(names[i]) - 8), names[i]);
        bool dup = false;
        for (int j = 0; j < n && !dup; j++) dup = !strcmp(out[j].id, k.id);
        if (dup) continue;
        char p[PATH_MAX + NAME_MAX + 2];
        snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        char line[1024];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (!strncmp(line, "Name=", 5)) snprintf(k.name, sizeof k.name, "%s", line + 5);
            else if (!strncmp(line, "Types=", 6)) snprintf(k.types, sizeof k.types, "%s", line + 6);
        }
        fclose(f);
        snprintf(k.so, sizeof k.so, "%s/%s.so", dir, k.id);
        if (!k.name[0] || !k.types[0] || access(k.so, R_OK) != 0) continue;
        for (char *q = k.name; *q; q++) if (*q == ',') *q = ' ';   /* (a choice's options: "," between) */
        out[n++] = k;
    }
    return n;
}

int osd_previews_list(osd_preview_kind *out, int max)
{
    int n = 0;
    const char *dirs = getenv("OSD_PREVIEW_DIRS");
    if (dirs) {
        char *copy = strdup(dirs), *save = NULL;
        for (char *t = strtok_r(copy, ":", &save); t; t = strtok_r(NULL, ":", &save)) n = scan(t, out, n, max);
        free(copy);
        return n;
    }
    char p[PATH_MAX];
    config_dir(p, sizeof p - 20);
    strcat(p, "/plugins/preview");
    n = scan(p, out, n, max);
    /* a build's own (beside its programs: build/preview), then the installed */
    char exe[PATH_MAX];
    ssize_t l = readlink("/proc/self/exe", exe, sizeof exe - 16);
    if (l > 0) {
        exe[l] = 0;
        char *s = strrchr(exe, '/');
        if (s) { strcpy(s, "/preview"); n = scan(exe, out, n, max); }
    }
    return scan(OSD_PLUGINDIR "/preview", out, n, max);
}

bool osd_preview_takes(const osd_preview_kind *k, const char *mime)
{
    if (!mime || !*mime) return false;
    char t[sizeof k->types];
    snprintf(t, sizeof t, "%s", k->types);
    char *save = NULL;
    for (char *m = strtok_r(t, ";", &save); m; m = strtok_r(NULL, ";", &save))
        if (*m && fnmatch(m, mime, 0) == 0) return true;
    return false;
}

static void list_path(char *out, size_t n)
{
    char d[PATH_MAX];
    config_dir(d, sizeof d);
    snprintf(out, n, "%s/previews.list", d);
}

void osd_preview_choice(const char *mime, char *out, size_t n)
{
    out[0] = 0;
    char p[PATH_MAX + 16], line[512];
    list_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    size_t ml = strlen(mime);
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, mime, ml) && line[ml] == '=') snprintf(out, n, "%s", line + ml + 1);
    }
    if (f) fclose(f);
}

bool osd_preview_choose(const char *mime, const char *id)
{
    if (!mime || !*mime || strchr(mime, '=') || strchr(mime, '\n') || !id || strchr(id, '\n')) return false;
    char p[PATH_MAX + 16], tmp[PATH_MAX + 32], line[512];
    list_path(p, sizeof p);
    char d[PATH_MAX];
    config_dir(d, sizeof d);
    mkdir(d, 0700);
    snprintf(tmp, sizeof tmp, "%s.%d", p, (int)getpid());
    FILE *in = fopen(p, "r"), *out = fopen(tmp, "w");
    if (!out) { if (in) fclose(in); return false; }
    size_t ml = strlen(mime);
    while (in && fgets(line, sizeof line, in)) {
        if (!strncmp(line, mime, ml) && line[ml] == '=') continue;
        fputs(line, out);
    }
    if (in) fclose(in);
    if (*id) fprintf(out, "%s=%s\n", mime, id);
    bool ok = fclose(out) == 0 && rename(tmp, p) == 0;
    if (!ok) unlink(tmp);
    return ok;
}

bool osd_preview_for(const char *mime, osd_preview_kind *out)
{
    if (!mime || !*mime) return false;
    osd_preview_kind k[16];
    int n = osd_previews_list(k, 16);
    char ch[64];
    osd_preview_choice(mime, ch, sizeof ch);
    if (!strcmp(ch, "none")) return false;
    for (int i = 0; ch[0] && i < n; i++)
        if (!strcmp(k[i].id, ch) && osd_preview_takes(&k[i], mime)) { *out = k[i]; return true; }
    for (int i = 0; i < n; i++)
        if (osd_preview_takes(&k[i], mime)) { *out = k[i]; return true; }
    return false;
}
