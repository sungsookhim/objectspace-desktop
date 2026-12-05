/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Objectspace Terminal's looks from Objectspace's settings objects (term_setup.c). */
#ifndef OSD_TERM_SETUP_H
#define OSD_TERM_SETUP_H

#include <stdbool.h>
#include <stddef.h>

#include "cbor.h"
#include "ui.h"

/* The Terminal object's settings (0.8): "" / -1 / unset where it has none */
typedef struct {
    char font[200];
    bool has_bg, has_fg;
    ui_color bg, fg;
    bool has_pal[16];
    ui_color pal[16];
    int cols, rows;          /* (at start) */
    long scrollback;         /* -1: none set */
    char addrs[3][64];       /* the objects to watch: Terminal, Scheme Palette, System */
    int naddrs;
} term_prefs;

/* The scheme in use and the System's frame options applied; the Terminal
 * object's settings (its font: else the System's Terminal font) into p.
 * False: no osdd. */
bool term_setup_read(term_prefs *p);
/* A setting of the Terminal object set (a colour dropped). False: not kept. */
bool term_setup_set(const term_prefs *p, const char *key, const char *value);
/* (0.11) A request to osdd (b: a whole map, its "id" 1) and its answer
 * (events before it passed over) into reply (cv_free it). False: no osdd,
 * or no answer within 2 s. */
bool term_setup_call(const cbuf *b, cv *reply);
/* Changes to those objects: fn called (on the app's loop) each time; read
 * them again then. */
void term_setup_watch(ui_app *app, const term_prefs *p, void (*fn)(void));

#endif
