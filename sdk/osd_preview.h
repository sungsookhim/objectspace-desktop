/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Preview plug-ins (0.9; v0.9-design 7): a plug-in that plays or shows a
 * file where Objectspace previews it (the Column view's details, the
 * Gallery view's big one), in place of its picture.
 *
 * It is a shared library, NAME.so, with a description beside it,
 * NAME.preview:
 *
 *     [Preview]
 *     Name=Sound and video (GStreamer)
 *     Types=audio/\*;video/\*
 *
 * in a folder of preview plug-ins: ~/.config/objectspace/plugins/preview,
 * or the installed one (/usr/lib64/objectspace/plugins/preview). Each file
 * shown gets a process of its own (osd-plughost --preview), sandboxed: no
 * network; files: the system's libraries, the plug-in's folder, its data
 * folder (read and write) and the one file it shows (read).
 *
 * The plug-in exports `osd_preview_v1`. Objectspace calls open() once,
 * then play(), pause() and seek() as the user asks, from one thread; the
 * osd_preview_* functions below may be called from any thread. Nothing
 * plays until play() is called: open() shows the file's first picture.
 */
#ifndef OSD_PREVIEW_H
#define OSD_PREVIEW_H
#include <stdint.h>

#define OSD_PREVIEW_ABI 1

typedef struct osd_preview_host osd_preview_host;

typedef struct {
    int abi;   /* OSD_PREVIEW_ABI */
    /* The file at path, shown at most max_w x max_h pixels (larger is
     * scaled down). NULL: it cannot be shown (osd_preview_failed says why). */
    void *(*open)(osd_preview_host *host, const char *path, int max_w, int max_h);
    void (*play)(void *self);
    void (*pause)(void *self);
    void (*seek)(void *self, int64_t ms);
    void (*close)(void *self);
} osd_preview_plugin;

/* A picture to show: w x h pixels, 4 bytes each (blue, green, red, then
 * unused or alpha: cairo's ARGB32 on a little-endian machine), a row every
 * stride bytes. Copied; of the pictures sent while the last is still being
 * drawn, only the latest is kept and shown next. */
void osd_preview_frame(osd_preview_host *host, int w, int h, int stride, const void *pixels);
/* Where it is: playing or not, the position and the length (ms; -1: not known). */
void osd_preview_state(osd_preview_host *host, int playing, int64_t pos_ms, int64_t len_ms);
/* A fact shown with the file's details: key "length" ("3:15, 1920 x 1080");
 * (0.12) any other key is shown as a line of its own, the key its label
 * with a capital ("font", "glyphs": four at most).
 * (0.12) Key "pages": the plug-in shows pages, not moments: how many
 * ("12"). No play mark is drawn on its picture and play() is not called.
 * More than one: a page bar is drawn in the time bar's place (the page
 * before, "3 of 12", the next), seek() is given the page's number (from 0)
 * and osd_preview_state reports the page shown as the position. "1": one
 * still picture (a font's sample), no bar. Say it before the first picture. */
void osd_preview_info(osd_preview_host *host, const char *key, const char *value);
/* It cannot go on: the file's picture shown again, with why. */
void osd_preview_failed(osd_preview_host *host, const char *why);

#endif
