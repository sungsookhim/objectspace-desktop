/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Preview plug-ins (0.9 step 10; sdk/osd_preview.h): those installed, and
 * the one chosen for a file type (a type's Association page, "Preview
 * with"), shared by the service and the shell. */
#ifndef OSD_PREVIEWS_H
#define OSD_PREVIEWS_H
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char id[64];          /* its file's name without .so: what the choice keeps */
    char name[128];       /* its Name= */
    char types[512];      /* its Types=, ";" between */
    char so[PATH_MAX];
} osd_preview_kind;

/* Those installed, each id once (the user's first, then the installed:
 * OSD_PREVIEW_DIRS, ":" between, in their place): how many. */
int osd_previews_list(osd_preview_kind *out, int max);
/* Whether one shows this type (its Types=, "audio/\*": any audio). */
bool osd_preview_takes(const osd_preview_kind *k, const char *mime);
/* The one for a type: the type's choice, else the first that takes it;
 * false: none (the choice "none", or none takes it). */
bool osd_preview_for(const char *mime, osd_preview_kind *out);
/* The choice for a type: an id, "none", or "" (not chosen: the first). */
void osd_preview_choice(const char *mime, char *out, size_t n);
bool osd_preview_choose(const char *mime, const char *id);
/* For the choice's field: by name. "None: its picture" for none. */
#define OSD_PREVIEW_NONE "None: its picture"

#endif
