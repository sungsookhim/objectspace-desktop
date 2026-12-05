/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* A scheme (OsdScheme.osdi): its colours and sizes are its declared
 * properties; the GUI draws with the one the Scheme Palette chooses. */
#include "OsdScheme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "osd_classes.h"
#include "osd_menu_ids.h"

/* (0.11) Edit, after Open: the Scheme Editor on it (the shell starts it). */
char *OsdScheme__osdModifyPopupMenu(osdo_object *self, const char *menu)
{
    char *base = OsdScheme_parent_osdModifyPopupMenu(self, menu);
    if (!base) return NULL;
    char line[64];
    snprintf(line, sizeof line, "%d\tEdit\n%d\tExport...\n", OSD_MI_EDIT_SCHEME, OSD_MI_EXPORT_SCHEME);
    char *open = strstr(base, "1\tOpen\n");
    size_t at = open && (open == base || open[-1] == '\n') ? (size_t)(open - base) + strlen("1\tOpen\n") : 0;
    char *r = malloc(strlen(base) + strlen(line) + 1);
    if (!r) return base;
    memcpy(r, base, at);
    strcpy(r + at, line);
    strcat(r, base + at);
    free(base);
    return r;
}

char *OsdScheme__osdclsQueryTitle(osdo_object *self)
{
    (void)self;
    return osd_strdup("Scheme");
}
