/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * IBus's address, as its programs find it (the toolkit's gui/ui_ibus.c and
 * the compositor's compositor/imwatch.c): IBUS_ADDRESS, else the file the
 * daemon wrote for this display, ~/.config/ibus/bus/MACHINE-unix-DISPLAY
 * (DISPLAY: WAYLAND_DISPLAY, else X11's display number). Where there is
 * no machine id (a container), IBus names the file with one of its own: the
 * file for this display, whatever its machine part.
 */
#ifndef OSD_IBUS_ADDRESS_H
#define OSD_IBUS_ADDRESS_H

#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline bool ibus_address(char *out, size_t n)
{
    const char *env = getenv("IBUS_ADDRESS");
    if (env && *env) { snprintf(out, n, "%s", env); return true; }
    const char *wd = getenv("WAYLAND_DISPLAY"), *xd = getenv("DISPLAY");
    char disp[128];
    if (wd && *wd) snprintf(disp, sizeof disp, "%s", wd);
    else if (xd && *xd) {   /* ":0.0" -> "0" (IBus's own naming: host-display) */
        const char *c = strchr(xd, ':');
        snprintf(disp, sizeof disp, "%.*s", c ? (int)strcspn(c + 1, ".") : 0, c ? c + 1 : "");
    } else return false;
    const char *cfg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    char dir[4096], path[4400];
    if (cfg && *cfg) snprintf(dir, sizeof dir, "%s/ibus/bus", cfg);
    else snprintf(dir, sizeof dir, "%s/.config/ibus/bus", home ? home : "");
    char mid[64] = "";
    FILE *f = fopen("/etc/machine-id", "r");
    if (!f) f = fopen("/var/lib/dbus/machine-id", "r");
    if (f) { if (!fgets(mid, sizeof mid, f)) mid[0] = 0; fclose(f); }
    mid[strcspn(mid, "\n")] = 0;
    f = NULL;
    if (mid[0]) {
        snprintf(path, sizeof path, "%s/%s-unix-%s", dir, mid, disp);
        f = fopen(path, "r");
    }
    if (!f) {   /* no machine id (or not the one IBus used): the file for this display */
        char tail[160];
        snprintf(tail, sizeof tail, "-unix-%s", disp);
        size_t tl = strlen(tail);
        DIR *d = opendir(dir);
        struct dirent *e;
        while (d && !f && (e = readdir(d))) {
            size_t l = strlen(e->d_name);
            if (l >= tl && !strcmp(e->d_name + l - tl, tail)) {   /* (an empty machine id: "-unix-...") */
                snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
                f = fopen(path, "r");
            }
        }
        if (d) closedir(d);
    }
    if (!f) return false;
    char line[1024];
    bool ok = false;
    while (!ok && fgets(line, sizeof line, f))
        if (!strncmp(line, "IBUS_ADDRESS=", 13)) {
            line[strcspn(line, "\n")] = 0;
            snprintf(out, n, "%s", line + 13);
            ok = out[0] != 0;
        }
    fclose(f);
    return ok;
}

#endif
