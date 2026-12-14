/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* A preview plug-in for the tests (0.9 step 10): a known picture, solid
 * green, 160 x 90 (scaled down to the room given); played: solid magenta,
 * the position going on 100 ms at a time of 10 s. A file whose name has
 * "crash" in it: the plug-in crashes when played. Its sandbox: a file
 * outside it cannot be read ("sandbox-probe": it tries /etc/hostname and
 * says what it found in its info). A file whose name has "pages" in it
 * (0.12): three pages, green, blue, yellow; seek() is given the page. */
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "osd_preview.h"

struct tp { osd_preview_host *h; int w, hgt; int64_t pos; volatile int playing, stop; pthread_t th; int crash, pages; };
static const unsigned page_colour[3] = { 0xff20c020, 0xff2040e0, 0xffe0e020 };

static void paint(struct tp *t, unsigned colour)
{
    unsigned *px = malloc((size_t)t->w * t->hgt * 4);
    for (int i = 0; i < t->w * t->hgt; i++) px[i] = colour;
    osd_preview_frame(t->h, t->w, t->hgt, t->w * 4, px);
    free(px);
}

static void *run(void *a)
{
    struct tp *t = a;
    while (!t->stop) {
        usleep(100 * 1000);
        if (!t->playing) continue;
        t->pos += 100;
        if (t->pos >= 10000) { t->pos = 0; t->playing = 0; paint(t, 0xff20c020); }
        else paint(t, 0xffe020e0);
        osd_preview_state(t->h, t->playing, t->pos, 10000);
    }
    return NULL;
}

static void *tp_open(osd_preview_host *h, const char *path, int mw, int mh)
{
    struct tp *t = calloc(1, sizeof *t);
    t->h = h;
    t->w = 160; t->hgt = 90;
    if (t->w > mw) { t->hgt = t->hgt * mw / t->w; t->w = mw; }
    if (t->hgt > mh) { t->w = t->w * mh / t->hgt; t->hgt = mh; }
    t->crash = strstr(path, "crash") != NULL;
    if (strstr(path, "pages")) {
        t->pages = 3;
        osd_preview_info(h, "pages", "3");
        osd_preview_info(h, "length", "3 pages");
        paint(t, page_colour[0]);
        osd_preview_state(h, 0, 0, 3);
        pthread_create(&t->th, NULL, run, t);
        return t;
    }
    osd_preview_info(h, "length", "0:10, 160 x 90");
    if (strstr(path, "sandbox-probe")) {   /* one info: "outside ..., own ..., socket ..." */
        FILE *f = fopen("/etc/hostname", "r"), *g = fopen(path, "r");
        /* another program's socket (the test's, OSD_PROBE_SOCKET) */
        const char *sp = getenv("OSD_PROBE_SOCKET");
        int fd = socket(AF_UNIX, SOCK_STREAM, 0), ok = 0;
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        if (sp) { snprintf(a.sun_path, sizeof a.sun_path, "%s", sp); ok = connect(fd, (struct sockaddr *)&a, sizeof a) == 0; }
        close(fd);
        char v[96];
        snprintf(v, sizeof v, "outside %s, own %s, socket %s", f ? "read" : "refused", g ? "read" : "refused", ok ? "reached" : "refused");
        osd_preview_info(h, "probe", v);
        if (f) fclose(f);
        if (g) fclose(g);
    }
    paint(t, 0xff20c020);
    osd_preview_state(h, 0, 0, 10000);
    pthread_create(&t->th, NULL, run, t);
    return t;
}

static void tp_play(void *s)
{
    struct tp *t = s;
    if (t->crash) { volatile int *z = NULL; *z = 1; }
    t->playing = 1;
    paint(t, 0xffe020e0);
    osd_preview_state(t->h, 1, t->pos, 10000);
}
static void tp_pause(void *s) { struct tp *t = s; t->playing = 0; osd_preview_state(t->h, 0, t->pos, 10000); }
static void tp_seek(void *s, int64_t ms)
{
    struct tp *t = s;
    if (t->pages) {
        t->pos = ms < 0 ? 0 : ms > 2 ? 2 : ms;
        paint(t, page_colour[t->pos]);
        osd_preview_state(t->h, 0, t->pos, 3);
        return;
    }
    t->pos = ms;
    osd_preview_state(t->h, t->playing, t->pos, 10000);
}
static void tp_close(void *s) { struct tp *t = s; t->stop = 1; pthread_join(t->th, NULL); free(t); }

const osd_preview_plugin osd_preview_v1 = { OSD_PREVIEW_ABI, tp_open, tp_play, tp_pause, tp_seek, tp_close };
