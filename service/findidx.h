/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Find's index (0.8; v0.8-design 6): the names (with titles, classes and
 * settings) of the home folder and of folders the user chooses (System,
 * the Find page), so a search there needs no walk.
 *
 * Kept in a database of its own (<state>/find-index.db: the user's own,
 * rebuilt from the files if lost), by a thread at the lowest priority
 * (CPU and I/O): a first pass reads every folder (20 s after osdd starts:
 * OSD_FIND_INDEX_DELAY), then a pass every minute
 * (OSD_FIND_INDEX_SECS) reads again only the folders whose modification
 * time changed (a name made, removed or renamed in them); an object's
 * settings changed (a title, ...) re-read at once. Hidden names (a dot
 * first) are not indexed: a search for one walks.
 */
#ifndef OSD_FINDIDX_H
#define OSD_FINDIDX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What Find knows of an entry beyond its name (findidx.c reads it, and
 * the walk too). `settings`: "Class.key=value" lines, malloc'd or NULL. */
typedef struct {
    char title[256];
    char cls[64];
    char *settings;
} osd_find_info;
void osd_find_info_read(const char *path, unsigned char d_type, osd_find_info *out);

void osd_findidx_init(const char *state_dir);
void osd_findidx_shutdown(void);
/* The folders to index ("" none); replaces the last; a pass starts. */
void osd_findidx_roots(const char *const *roots, size_t n);
/* A pass now (a test; a client's "refresh"). */
void osd_findidx_refresh(void);
/* An entry's settings changed (its title, ...): read again. */
void osd_findidx_touch(const char *path);
/* Is `folder` in an indexed root whose first pass is done? */
bool osd_findidx_covers(const char *folder);

typedef struct {
    const char *path, *type, *title, *cls, *settings;
    int64_t size, mtime;
} osd_idx_row;
/* Each indexed entry under `folder` (in it only, unless `subfolders`),
 * until fn returns false. Any thread. Returns the rows looked at. */
size_t osd_findidx_each(const char *folder, bool subfolders, bool (*fn)(const osd_idx_row *r, void *user), void *user);
/* {roots, entries, folders, ready, passes} as text, for status. */
void osd_findidx_status(char *out, size_t n);

#endif
