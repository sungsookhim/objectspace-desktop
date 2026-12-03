/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Shares that stop answering (0.9 step 7). A share's server can stop
 * answering, and then any look at the share waits (the kernel's or GNOME's
 * file system, minutes or for ever). Each connected share is looked at
 * now and then on a thread of its own; past the time limit it is "not
 * answering" until a look comes back. Looks at a share go on threads of
 * their own (osd_share_defer), never the service's workers, and while it
 * is not answering they are not made: refused at once.
 */
#ifndef OSD_ANSWER_H
#define OSD_ANSWER_H

#include <stdbool.h>

#include "osdo_loop.h"

/* Called on the loop thread when a share stops answering or answers again
 * (its mount point). */
typedef void (*osd_answer_fn)(const char *mnt, bool answering);

/* Start looking (OSD_NET_POLL_MS apart, 5 s; the limit OSD_SHARE_LIMIT_MS,
 * 10 s). */
void osd_answer_init(osdo_loop *loop, osd_answer_fn changed);
/* A path on a share that is not answering (any thread). */
bool osd_share_not_answering(const char *path);
/* A look at path failed with err (loop thread): if it says the server is
 * not there (an input/output error, ...), its share is not answering
 * from now (true). */
bool osd_share_failed(const char *path, int err);
/* work(arg) on a thread of its own if path is on a share, else on a
 * worker; then done(arg) on the loop thread, as osdo_defer. */
void osd_share_defer(const char *path, const char *label, osdo_task_fn work, osdo_task_fn done, void *arg);

#endif
