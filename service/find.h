/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Find (G4 search; OS/2's Find): objects by name under a folder.
 *
 * Each search walks the folder (and its subfolders, if asked) on a thread
 * of its own, so a search of a large tree never holds up the loop or the
 * workers. Matches go to the loop in batches as they are found, so a
 * client shows them while the walk goes on; a search can be cancelled at
 * any time (a search field starts a new one at each key). Names match
 * without regard to case: a pattern with * ? or [ as a wildcard pattern,
 * any other as a part of the name. Hidden entries (dot names) are left
 * out unless the pattern starts with a dot; symbolic links are not
 * followed into.
 */
#ifndef OSD_FIND_H
#define OSD_FIND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "osdo_loop.h"

typedef enum { OSD_FIND_ANY, OSD_FIND_FOLDER, OSD_FIND_FILE, OSD_FIND_PROGRAM } osd_find_kind;

typedef struct {
    const char *path;        /* a central object (0.8): its folder, then "/\x01vobj:ID" */
    const char *type;        /* "folder", "file", "link", "other", "object" (a central one) */
    int64_t size, mtime;
    const char *title, *cls; /* (0.8) its own title, its class, where known; else NULL */
} osd_found;

/* A batch, on the loop thread. `done`: the last call (the search ended,
 * was cancelled, or reached its limit: `truncated`). `scanned`: entries
 * looked at so far. `err`: the folder could not be read (done). */
typedef void (*osd_find_fn)(void *arg, int64_t find, const osd_found *items, size_t n, bool done, uint64_t scanned,
                            bool truncated, int err, bool indexed);

#include "db.h"
void osd_find_init(osdo_loop *loop, osd_db *db);
/* Cancels the searches and waits for their threads. */
void osd_find_shutdown(void);

/* Loop thread. Returns the search's ID (> 0); `fn` runs on the loop
 * thread for every batch, the last with done set, after which `arg` is
 * not used again. */
int64_t osd_find_start(const char *folder, const char *pattern, bool subfolders, osd_find_kind kind, size_t limit,
                       osd_find_fn fn, void *arg);

/* 0.8: titles are always looked at (an object's own, as well as its
 * name); a class (its subclasses too: OsdProgram, OsdShadow, OsdShare), a
 * setting by its name or label with a value (none: any), and whether the
 * index may be used (a folder it covers: no walk). The folder's central
 * objects (by their titles) are searched too. */
typedef struct { const char *cls, *setting, *value; bool use_index; } osd_find_more;
int64_t osd_find_start2(const char *folder, const char *pattern, bool subfolders, osd_find_kind kind, size_t limit,
                        const osd_find_more *more, osd_find_fn fn, void *arg);

/* Loop thread: stop a search; its last batch still comes (done). False if
 * there is no such search running. */
bool osd_find_cancel(int64_t find);

/* The matching rule alone (tests). */
bool osd_find_match(const char *name, const char *pattern);

#endif
