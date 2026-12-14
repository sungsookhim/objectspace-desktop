/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Preview plug-ins in the shell (0.9 step 10; v0.9-design 7): the file
 * shown big in a window (the Column view's details, the Gallery view's big
 * one) played by the preview plug-in chosen for its type, in its own
 * sandboxed process (preview_proc.c): its first picture, nothing playing
 * until asked (a click on the picture or the button, or Space); a bar
 * beneath with play or pause, the position (dragged) and the time. Ended
 * when another object is shown, the view changes or the window closes;
 * one playing at a time. Its process failing: the file's own picture, and
 * "Not played" in the bar. */
#ifndef OSD_PREVIEW_H
#define OSD_PREVIEW_H
#include <stdbool.h>
#include <stdint.h>
#include <cairo.h>

#include "ui.h"

struct folder;

#define PREVIEW_BAR_H 28

/* The file shown big in f: true when a preview plug-in takes its type (its
 * process started, if not yet; the room for the bar to be kept beneath the
 * picture). maxw, maxh: the picture's room, in pixels. false: none (the
 * file's own picture, as before; another preview of f ended). */
bool preview_begin(struct folder *f, const char *path, int64_t mtime, int maxw, int maxh);
/* Its picture fitted in pic (at the top; centred across), when it has one
 * and has not failed: true, *drawn where. false: the caller draws the
 * file's own. */
bool preview_picture(struct folder *f, cairo_t *cr, ui_rect pic, ui_rect *drawn);
/* The bar, or why it is not played. */
void preview_bar(struct folder *f, cairo_t *cr, ui_rect bar);
/* What the plug-in said of its length ("3:15, 1920 x 1080"), or NULL. */
const char *preview_length(struct folder *f);
/* (0.12) Room for its bar: not for one still page (a font). */
bool preview_has_bar(struct folder *f);
/* (0.12) Its other facts for the details ("font", "glyphs"...): the keys
 * and values, max at most; how many. */
int preview_facts(struct folder *f, const char *keys[], const char *values[], int max);
/* A click on its picture, its button or its position bar. */
bool preview_pointer(struct folder *f, const ui_pointer_event *e);
/* Space: play or pause (not while a name is typed or edited). */
bool preview_key(struct folder *f, const ui_key_event *e);
/* f shows none now (another view, nothing chosen, closed). */
void preview_end(struct folder *f);

#endif
