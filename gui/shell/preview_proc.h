/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* A preview plug-in's process for one file (0.9 step 10): started, told
 * to play, pause and seek, and read (osd-plughost --preview; its messages
 * in service/plughost.c). No drawing here: gui/shell/preview.c draws. */
#ifndef OSD_PREVIEW_PROC_H
#define OSD_PREVIEW_PROC_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef struct {
    pid_t pid;
    int fd;
    unsigned char *shm;
    size_t shm_size;
    bool frame;              /* a picture in shm (w x h, stride), until acked */
    int w, h, stride;
    bool playing;
    int64_t pos, len;        /* ms; len -1: not known */
    char length[128];        /* its "length" info */
    char info[256];          /* the last info of another key: "KEY VALUE" */
    int pages;               /* (0.12) its "pages" info: it shows pages, not moments (0: it plays) */
    char facts[4][2][128];   /* (0.12) its other infos, as they came: key, value */
    int nfacts;
    char why[256];
    bool failed;             /* it said it cannot go on, or its process ended */
} pvproc;

enum { PV_FRAME = 1, PV_STATE = 2, PV_INFO = 4, PV_FAILED = 8 };

/* host: osd-plughost's path; so: the plug-in. false: not started (why). */
bool pvproc_start(pvproc *p, const char *host, const char *so, const char *path, const char *data, int maxw, int maxh);
/* What came (the fd readable): PV_* bits. */
int pvproc_read(pvproc *p);
/* the picture drawn: the next may come */
void pvproc_ack(pvproc *p);
void pvproc_play(pvproc *p, bool play);
void pvproc_seek(pvproc *p, int64_t ms);
/* ended (its process killed and waited for) */
void pvproc_stop(pvproc *p);
/* osd-plughost: beside this program, else the installed one */
void pvproc_host_path(char *out, size_t n);

#endif
