/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/* Preview plug-ins (0.9 step 10): osd-plughost --preview with the test
 * plug-in (tests/plugins/tpreview.c): its first picture, nothing playing
 * until asked; played, paused, sought; its sandbox (the file read, another
 * refused); a crash: told, the caller unharmed. With the GStreamer plug-in
 * (a video and a sound made by gst-launch-1.0, skipped without it): the
 * first picture at the size asked, the length, played silent: the
 * position going on. The choice per type (osd_previews.c). */
#define _GNU_SOURCE
#include <linux/landlock.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "check.h"
#include "osd_previews.h"
#include "preview_proc.h"

static char dir[256], host[512], tso[512], gso[512], fso[512], dso[512];

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* read until a bit of want comes (or secs pass): the bits that came */
static int wait_for(pvproc *p, int want, double secs)
{
    int got = 0;
    double end = now() + secs;
    while (!(got & want) && now() < end && p->fd >= 0) {
        struct pollfd pf = { p->fd, POLLIN, 0 };
        if (poll(&pf, 1, 50) > 0) got |= pvproc_read(p);
    }
    return got;
}

static unsigned pixel(pvproc *p, int x, int y)
{
    unsigned v;
    memcpy(&v, p->shm + (size_t)y * (size_t)p->stride + (size_t)x * 4, 4);
    return v & 0xffffff;
}

static void touch(const char *name, char *path, size_t n)
{
    snprintf(path, n, "%s/%s", dir, name);
    FILE *f = fopen(path, "w");
    fputs("x", f);
    fclose(f);
}

TEST(first_picture_nothing_playing)
{
    char f[512], data[600];
    touch("clip.test", f, sizeof f);
    snprintf(data, sizeof data, "%s/data/tpreview", dir);
    pvproc p;
    CHECK(pvproc_start(&p, host, tso, f, data, 100, 100));
    CHECK(wait_for(&p, PV_FRAME, 5) & PV_FRAME);
    CHECK(p.w == 100 && p.h == 56);   /* 160 x 90 scaled to the room */
    CHECK(p.frame && pixel(&p, 50, 28) == 0x20c020);   /* green */
    CHECK(!strcmp(p.length, "0:10, 160 x 90"));
    /* not playing: no new picture, the position stays */
    pvproc_ack(&p);
    wait_for(&p, PV_FRAME, 0.5);
    CHECK(!p.playing && p.pos == 0 && !p.frame);
    /* played: magenta, the position going on */
    pvproc_play(&p, true);
    CHECK(wait_for(&p, PV_FRAME, 3) & PV_FRAME);
    CHECK(pixel(&p, 10, 10) == 0xe020e0);
    pvproc_ack(&p);
    double t0 = now();
    while (now() - t0 < 0.6) { wait_for(&p, PV_STATE, 0.2); if (p.frame) pvproc_ack(&p); }
    CHECK(p.playing && p.pos >= 300);
    /* paused, sought */
    pvproc_play(&p, false);
    wait_for(&p, PV_STATE, 1);
    pvproc_seek(&p, 7000);
    wait_for(&p, PV_STATE, 1);
    CHECK(!p.playing && p.pos == 7000);
    CHECK(!p.failed);
    pvproc_stop(&p);
    CHECK(p.pid == 0 && p.fd < 0);
}

TEST(sandboxed)
{
    char f[512], data[600];
    touch("sandbox-probe.test", f, sizeof f);
    snprintf(data, sizeof data, "%s/data/tpreview", dir);
    /* another program's socket: refused where Landlock can (ABI 9) */
    char sp[600];
    snprintf(sp, sizeof sp, "%s/other.sock", dir);
    int srv = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    snprintf(a.sun_path, sizeof a.sun_path, "%s", sp);
    CHECK(bind(srv, (struct sockaddr *)&a, sizeof a) == 0 && listen(srv, 4) == 0);
    setenv("OSD_PROBE_SOCKET", sp, 1);
    int abi = (int)syscall(SYS_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    pvproc p;
    CHECK(pvproc_start(&p, host, tso, f, data, 100, 100));
    char probe[256] = "";
    double end = now() + 5;
    while (!probe[0] && now() < end)
        if ((wait_for(&p, PV_INFO, 1) & PV_INFO) && !strncmp(p.info, "probe ", 6)) snprintf(probe, sizeof probe, "%s", p.info + 6);
    CHECK_STR(probe, abi >= 9 ? "outside refused, own read, socket refused" : "outside refused, own read, socket reached");
    if (abi < 9) printf("  (Landlock ABI %d: other programs' sockets not refused)\n", abi);
    close(srv);
    unlink(sp);
    pvproc_stop(&p);
}

TEST(crash_told)
{
    char f[512], data[600];
    touch("crash.test", f, sizeof f);
    snprintf(data, sizeof data, "%s/data/tpreview", dir);
    pvproc p;
    CHECK(pvproc_start(&p, host, tso, f, data, 100, 100));
    CHECK(wait_for(&p, PV_FRAME, 5) & PV_FRAME);
    pvproc_ack(&p);
    pvproc_play(&p, true);   /* (it crashes) */
    CHECK(wait_for(&p, PV_FAILED, 5) & PV_FAILED);
    CHECK(p.failed && !p.playing && p.fd < 0 && *p.why);
    pvproc_stop(&p);
    CHECK(p.pid == 0);
    /* not a preview plug-in: told */
    CHECK(pvproc_start(&p, host, "/nonexistent/x.so", f, data, 100, 100));
    CHECK(wait_for(&p, PV_FAILED, 5) & PV_FAILED);
    CHECK(strstr(p.why, "not a preview plug-in") != NULL);
    pvproc_stop(&p);
}

static bool have_gst(void)
{
    return access(gso, R_OK) == 0 && system("gst-inspect-1.0 theoraenc > /dev/null 2>&1 && gst-inspect-1.0 vorbisenc > /dev/null 2>&1") == 0;
}

TEST(gstreamer_video_and_sound)
{
    if (!have_gst()) { printf("  (skipped: no GStreamer plug-in or encoders)\n"); return; }
    char v[512], a[512], cmd[2048], data[600];
    snprintf(v, sizeof v, "%s/clip.ogv", dir);
    snprintf(a, sizeof a, "%s/tone.ogg", dir);
    snprintf(cmd, sizeof cmd,
             "gst-launch-1.0 -q videotestsrc num-buffers=60 pattern=red ! video/x-raw,width=320,height=240,framerate=30/1 ! theoraenc ! oggmux ! filesink location='%s' > /dev/null 2>&1 && "
             "gst-launch-1.0 -q audiotestsrc num-buffers=100 ! vorbisenc ! oggmux ! filesink location='%s' > /dev/null 2>&1", v, a);
    CHECK(system(cmd) == 0);
    setenv("OSD_PREVIEW_AUDIO", "none", 1);
    snprintf(data, sizeof data, "%s/data/osd-gstreamer", dir);
    pvproc p;
    CHECK(pvproc_start(&p, host, gso, v, data, 160, 160));
    CHECK(wait_for(&p, PV_FRAME, 20) & PV_FRAME);
    CHECK(p.w == 160 && p.h == 120);
    unsigned c = p.frame ? pixel(&p, 80, 60) : 0;
    CHECK(((c >> 16) & 0xff) > 200 && ((c >> 8) & 0xff) < 60 && (c & 0xff) < 60);   /* red */
    CHECK(strstr(p.length, "0:02, 320 x 240") != NULL);
    CHECK(!p.playing);
    pvproc_ack(&p);
    pvproc_play(&p, true);
    double t0 = now();
    while (now() - t0 < 1.2) { wait_for(&p, PV_STATE | PV_FRAME, 0.2); if (p.frame) pvproc_ack(&p); }
    CHECK(p.pos > 300 && !p.failed);
    pvproc_stop(&p);
    /* a sound: no pictures; its length; played, it goes on */
    CHECK(pvproc_start(&p, host, gso, a, data, 160, 160));
    double end = now() + 20;
    while (!p.length[0] && now() < end && !p.failed) wait_for(&p, PV_INFO | PV_FAILED, 1);
    CHECK(!strcmp(p.length, "0:02"));
    pvproc_play(&p, true);
    t0 = now();
    while (now() - t0 < 1.2) wait_for(&p, PV_STATE, 0.2);
    CHECK(p.pos > 300 && !p.frame && !p.failed);
    pvproc_stop(&p);
    /* not a sound or a video: told */
    char t[512];
    touch("notes.ogg", t, sizeof t);
    CHECK(pvproc_start(&p, host, gso, t, data, 160, 160));
    CHECK(wait_for(&p, PV_FAILED, 20) & PV_FAILED);
    pvproc_stop(&p);
}

/* a font file of the system's with this ending, copied into the test's
 * folder as name (the sandbox shows the one file): false if there is none */
static bool a_font(const char *ending, const char *name, char *path, size_t n)
{
    char cmd[256], src[512] = "";
    snprintf(cmd, sizeof cmd, "fc-list : file 2>/dev/null | grep -m1 -i '\\.%s: *$' | sed 's/: *$//'", ending);
    FILE *f = popen(cmd, "r");
    if (f) { if (fgets(src, sizeof src, f)) src[strcspn(src, "\n")] = 0; pclose(f); }
    if (!src[0]) return false;
    snprintf(path, n, "%s/%s", dir, name);
    char cp[1200];
    snprintf(cp, sizeof cp, "cp -- '%s' '%s'", src, path);
    return system(cp) == 0;
}

static const char *fact(pvproc *p, const char *key)
{
    for (int i = 0; i < p->nfacts; i++) if (!strcmp(p->facts[i][0], key)) return p->facts[i][1];
    return "";
}

/* (0.12 step 5) the fonts plug-in: a page black on white, as wide as the
 * room; the font's name, its glyphs and scripts; one still page */
static void font_shown(const char *path)
{
    char data[600];
    snprintf(data, sizeof data, "%s/data/osd-fonts", dir);
    pvproc p;
    CHECK(pvproc_start(&p, host, fso, path, data, 400, 400));
    CHECK(wait_for(&p, PV_FRAME, 10) & PV_FRAME);
    CHECK(p.frame && p.w == 400 && p.h > 100 && p.h <= 400);
    int white = 0, dark = 0;
    if (p.frame)
        for (int y = 0; y < p.h; y++)
            for (int x = 0; x < p.w; x++) {
                unsigned c = pixel(&p, x, y);
                if (c == 0xffffff) white++;
                else if ((c & 0xff) < 0x60) dark++;
            }
    CHECK(white > p.w * p.h / 2);            /* the page */
    CHECK(dark > 1500 && dark < white);       /* its lines of letters */
    CHECK(p.frame && pixel(&p, 2, 2) == 0xffffff);
    wait_for(&p, PV_STATE, 1);
    CHECK(p.pages == 1 && !p.playing && !p.failed);
    CHECK(fact(&p, "font")[0] != 0);
    CHECK(atoi(fact(&p, "glyphs")) > 20);
    CHECK(strstr(fact(&p, "scripts"), "Latin") != NULL);
    CHECK(!p.length[0]);
    pvproc_stop(&p);
}

TEST(fonts)
{
    if (access(fso, R_OK) != 0) { printf("  (skipped: no fonts plug-in)\n"); return; }
    char f[512], data[600];
    bool ttf = a_font("ttf", "a.ttf", f, sizeof f);
    if (ttf) font_shown(f); else printf("  (no TrueType font on this machine)\n");
    bool otf = a_font("otf", "b.otf", f, sizeof f);
    if (otf) font_shown(f); else printf("  (no OpenType font on this machine)\n");
    CHECK(ttf || otf);
    /* not a font: told, no picture */
    touch("broken.ttf", f, sizeof f);
    snprintf(data, sizeof data, "%s/data/osd-fonts", dir);
    pvproc p;
    CHECK(pvproc_start(&p, host, fso, f, data, 400, 400));
    CHECK(wait_for(&p, PV_FAILED, 10) & PV_FAILED);
    CHECK(p.failed && !p.frame && strstr(p.why, "not a font") != NULL);
    pvproc_stop(&p);
}

/* (0.12 step 6) pages: the tests' plug-in's three (green, blue, yellow):
 * the first at open, the others as asked; nothing plays */
static bool page_is(pvproc *p, int page, unsigned colour)
{
    double end = now() + 5;
    bool shown = false;
    while (now() < end && !p->failed) {
        int got = wait_for(p, PV_FRAME | PV_STATE, 0.5);
        if ((got & PV_FRAME) || p->frame) {
            shown = pixel(p, p->w / 2, p->h / 2) == colour;
            pvproc_ack(p);
        }
        /* (the page's picture and its state come apart, and the state of
         * the page before may come after this one was asked for) */
        if (shown && p->pos == page) return true;
    }
    return false;
}

TEST(pages)
{
    char f[512], data[600];
    touch("pages.test", f, sizeof f);
    snprintf(data, sizeof data, "%s/data/tpreview", dir);
    pvproc p;
    CHECK(pvproc_start(&p, host, tso, f, data, 100, 100));
    CHECK(page_is(&p, 0, 0x20c020));
    CHECK(p.pages == 3 && !p.playing && !strcmp(p.length, "3 pages"));
    pvproc_seek(&p, 1);
    CHECK(page_is(&p, 1, 0x2040e0));
    pvproc_seek(&p, 2);
    CHECK(page_is(&p, 2, 0xe0e020));
    /* two asked for at once: the last one is the one shown */
    pvproc_seek(&p, 1);
    pvproc_seek(&p, 0);
    CHECK(page_is(&p, 0, 0x20c020));
    CHECK(!p.failed);
    pvproc_stop(&p);
}

/* a PDF of three pages, 200 x 100 points, each filled with one colour
 * (red, green, blue) */
static void make_pdf(const char *path)
{
    static const char *fill[3] = { "1 0 0", "0 1 0", "0 0 1" };
    FILE *f = fopen(path, "w");
    long off[9];
    fputs("%PDF-1.4\n", f);
    off[1] = ftell(f); fputs("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n", f);
    off[2] = ftell(f); fputs("2 0 obj\n<< /Type /Pages /Kids [3 0 R 5 0 R 7 0 R] /Count 3 >>\nendobj\n", f);
    for (int i = 0; i < 3; i++) {
        char s[64];
        snprintf(s, sizeof s, "%s rg 0 0 200 100 re f\n", fill[i]);
        off[3 + 2 * i] = ftell(f);
        fprintf(f, "%d 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Contents %d 0 R >>\nendobj\n", 3 + 2 * i, 4 + 2 * i);
        off[4 + 2 * i] = ftell(f);
        fprintf(f, "%d 0 obj\n<< /Length %zu >>\nstream\n%sendstream\nendobj\n", 4 + 2 * i, strlen(s), s);
    }
    long xref = ftell(f);
    fputs("xref\n0 9\n0000000000 65535 f \n", f);
    for (int i = 1; i < 9; i++) fprintf(f, "%010ld 00000 n \n", off[i]);
    fprintf(f, "trailer\n<< /Size 9 /Root 1 0 R >>\nstartxref\n%ld\n%%%%EOF\n", xref);
    fclose(f);
}

static bool near(unsigned c, unsigned want)
{
    for (int sh = 0; sh < 24; sh += 8) if (abs((int)((c >> sh) & 0xff) - (int)((want >> sh) & 0xff)) > 24) return false;
    return true;
}

static bool doc_page_is(pvproc *p, int page, unsigned colour)
{
    double end = now() + 10;
    bool shown = false;
    while (now() < end && !p->failed) {
        int got = wait_for(p, PV_FRAME | PV_STATE, 0.5);
        if ((got & PV_FRAME) || p->frame) {
            shown = near(pixel(p, p->w / 2, p->h / 2), colour);
            pvproc_ack(p);
        }
        /* (the page's picture and its state come apart, and the state of
         * the page before may come after this one was asked for) */
        if (shown && p->pos == page) return true;
    }
    return false;
}

/* (0.12 step 6) the documents plug-in: a PDF's first page, as large as the
 * room; the next, the last; "3 pages"; a file that is no PDF: told */
TEST(documents)
{
    if (access(dso, R_OK) != 0) { printf("  (skipped: no documents plug-in)\n"); return; }
    char f[512], data[600];
    snprintf(f, sizeof f, "%s/three.pdf", dir);
    make_pdf(f);
    snprintf(data, sizeof data, "%s/data/osd-documents", dir);
    pvproc p;
    CHECK(pvproc_start(&p, host, dso, f, data, 300, 300));
    CHECK(doc_page_is(&p, 0, 0xff0000));
    CHECK(p.w == 300 && p.h == 150);
    CHECK(p.pages == 3 && !p.playing && !strcmp(p.length, "3 pages"));
    pvproc_seek(&p, 1);
    CHECK(doc_page_is(&p, 1, 0x00ff00));
    pvproc_seek(&p, 2);
    CHECK(doc_page_is(&p, 2, 0x0000ff));
    CHECK(!p.failed);
    pvproc_stop(&p);
    touch("broken.pdf", f, sizeof f);
    CHECK(pvproc_start(&p, host, dso, f, data, 300, 300));
    CHECK(wait_for(&p, PV_FAILED, 10) & PV_FAILED);
    CHECK(p.failed && strstr(p.why, "not a document") != NULL);
    pvproc_stop(&p);
}

TEST(chosen_per_type)
{
    char cfg[512];
    snprintf(cfg, sizeof cfg, "%s/cfg", dir);
    mkdir(cfg, 0700);
    setenv("OSD_CONFIG_DIR", cfg, 1);
    osd_preview_kind k[8], one;
    int n = osd_previews_list(k, 8);
    CHECK(n >= 1);
    CHECK(osd_preview_for("video/mp4", &one));            /* the first that takes it */
    CHECK(osd_preview_for("audio/x-test", &one) && !strcmp(one.id, "tpreview"));
    CHECK(!osd_preview_for("text/plain", &one));
    CHECK(osd_preview_choose("video/mp4", "none"));
    CHECK(!osd_preview_for("video/mp4", &one));            /* none chosen: its picture */
    CHECK(osd_preview_for("video/ogg", &one));             /* (another type: still) */
    CHECK(osd_preview_choose("video/mp4", "tpreview"));
    CHECK(osd_preview_for("video/mp4", &one) && !strcmp(one.id, "tpreview"));
    char ch[64];
    osd_preview_choice("video/mp4", ch, sizeof ch);
    CHECK_STR(ch, "tpreview");
    CHECK(osd_preview_choose("video/mp4", ""));
    osd_preview_choice("video/mp4", ch, sizeof ch);
    CHECK_STR(ch, "");
}

int main(int argc, char **argv)
{
    /* argv: osd-plughost, the test plug-in, the GStreamer, fonts and documents plug-ins */
    if (argc != 6) { fprintf(stderr, "usage: test_preview HOST TPREVIEW.so GST.so FONTS.so DOCUMENTS.so\n"); return 2; }
    snprintf(host, sizeof host, "%s", argv[1]);
    snprintf(tso, sizeof tso, "%s", argv[2]);
    snprintf(gso, sizeof gso, "%s", argv[3]);
    snprintf(fso, sizeof fso, "%s", argv[4]);
    snprintf(dso, sizeof dso, "%s", argv[5]);
    snprintf(dir, sizeof dir, "/tmp/osd-test-preview-%d", (int)getpid());
    mkdir(dir, 0755);
    char dirs[1200];
    snprintf(dirs, sizeof dirs, "%.500s", tso);
    *strrchr(dirs, '/') = 0;
    setenv("OSD_PREVIEW_DIRS", dirs, 1);
    RUN(first_picture_nothing_playing);
    RUN(sandboxed);
    RUN(crash_told);
    RUN(gstreamer_video_and_sound);
    RUN(fonts);
    RUN(pages);
    RUN(documents);
    RUN(chosen_per_type);
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -r -- '%s'", dir);
    if (system(cmd) != 0) fprintf(stderr, "(%s left)\n", dir);
    return CHECK_SUMMARY();
}
