/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
#define _GNU_SOURCE
#ifndef OSD_LIBEXECDIR
#define OSD_LIBEXECDIR "/usr/libexec/objectspace"
#endif
#include "preview_proc.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

void pvproc_host_path(char *out, size_t n)
{
    char exe[4096];
    ssize_t l = readlink("/proc/self/exe", exe, sizeof exe - 32);
    if (l > 0) {
        exe[l] = 0;
        char *s = strrchr(exe, '/');
        if (s) {
            strcpy(s, "/osd-plughost");
            if (access(exe, X_OK) == 0) { snprintf(out, n, "%s", exe); return; }
        }
    }
    snprintf(out, n, "%s/osd-plughost", OSD_LIBEXECDIR);
}

bool pvproc_start(pvproc *p, const char *host, const char *so, const char *path, const char *data, int maxw, int maxh)
{
    memset(p, 0, sizeof *p);
    p->fd = -1;
    p->len = -1;
    int sv[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) {
        snprintf(p->why, sizeof p->why, "%s", strerror(errno));
        p->failed = true;
        return false;
    }
    char mw[16], mh[16];
    snprintf(mw, sizeof mw, "%d", maxw);
    snprintf(mh, sizeof mh, "%d", maxh);
    /* its data folder: made here (the host makes the last part) */
    char d[4096];
    snprintf(d, sizeof d, "%s", data);
    for (char *q = d + 1; (q = strchr(q, '/')); q++) { *q = 0; mkdir(d, 0700); *q = '/'; }
    pid_t pid = fork();
    if (pid == 0) {
        if (sv[1] != 3) { dup2(sv[1], 3); } else fcntl(3, F_SETFD, 0);
        int nul = open("/dev/null", O_RDONLY);
        if (nul >= 0) { dup2(nul, 0); close(nul); }
        close_range(4, ~0U, 0);   /* (nothing else of the shell's: its display's socket) */
        setenv("ASAN_OPTIONS", "detect_leaks=0", 1);   /* (a sanitizer build's host: GStreamer keeps some to the end) */
        execl(host, "osd-plughost", "--preview", so, path, data, mw, mh, (char *)NULL);
        _exit(127);
    }
    close(sv[1]);
    if (pid < 0) {
        close(sv[0]);
        snprintf(p->why, sizeof p->why, "%s", strerror(errno));
        p->failed = true;
        return false;
    }
    p->pid = pid;
    p->fd = sv[0];
    fcntl(p->fd, F_SETFL, fcntl(p->fd, F_GETFL) | O_NONBLOCK);
    return true;
}

static void gone(pvproc *p, const char *why)
{
    if (!p->failed && !p->why[0]) snprintf(p->why, sizeof p->why, "%s", why);
    p->failed = true;
    p->playing = false;
}

int pvproc_read(pvproc *p)
{
    int got = 0;
    if (p->fd < 0) return 0;
    for (;;) {
        char buf[600];
        struct iovec io = { buf, sizeof buf - 1 };
        union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } cb;
        struct msghdr mh = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = cb.b, .msg_controllen = sizeof cb.b };
        ssize_t n = recvmsg(p->fd, &mh, MSG_CMSG_CLOEXEC);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) break;
        if (n <= 0) {   /* its end: crashed, or done */
            if (!p->failed) got |= PV_FAILED;
            gone(p, "the preview plug-in stopped");
            close(p->fd);
            p->fd = -1;
            break;
        }
        buf[n] = 0;
        int mfd = -1;
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&mh); c; c = CMSG_NXTHDR(&mh, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) memcpy(&mfd, CMSG_DATA(c), sizeof(int));
        if (!strncmp(buf, "shm ", 4) && mfd >= 0 && !p->shm) {
            size_t size = strtoull(buf + 4, NULL, 10);
            struct stat st;
            if (fstat(mfd, &st) == 0 && (size_t)st.st_size >= size && size > 0) {
                void *m = mmap(NULL, size, PROT_READ, MAP_SHARED, mfd, 0);
                if (m != MAP_FAILED) { p->shm = m; p->shm_size = size; }
            }
        } else if (!strncmp(buf, "frame ", 6)) {
            int w, h, s;
            if (sscanf(buf + 6, "%d %d %d", &w, &h, &s) == 3 && p->shm && w > 0 && h > 0 && s >= w * 4 && (size_t)s * (size_t)h <= p->shm_size) {
                p->w = w; p->h = h; p->stride = s;
                p->frame = true;
                got |= PV_FRAME;
            } else pvproc_ack(p);
        } else if (!strncmp(buf, "state ", 6)) {
            int pl;
            long long pos, len;
            if (sscanf(buf + 6, "%d %lld %lld", &pl, &pos, &len) == 3) {
                p->playing = pl != 0;
                p->pos = pos;
                p->len = len;
                got |= PV_STATE;
            }
        } else if (!strncmp(buf, "info length ", 12)) {
            snprintf(p->length, sizeof p->length, "%s", buf + 12);
            got |= PV_INFO;
        } else if (!strncmp(buf, "info pages ", 11)) {
            p->pages = atoi(buf + 11) > 0 ? atoi(buf + 11) : 1;
            got |= PV_INFO | PV_STATE;
        } else if (!strncmp(buf, "info ", 5)) {
            snprintf(p->info, sizeof p->info, "%s", buf + 5);
            /* kept by key, a later one in an earlier one's place */
            size_t kl = strcspn(buf + 5, " ");
            int at = -1;
            for (int i = 0; i < p->nfacts; i++) if (strlen(p->facts[i][0]) == kl && !strncmp(p->facts[i][0], buf + 5, kl)) at = i;
            if (at < 0 && p->nfacts < 4) at = p->nfacts++;
            if (at >= 0 && kl > 0 && kl < sizeof p->facts[0][0]) {
                snprintf(p->facts[at][0], sizeof p->facts[0][0], "%.*s", (int)kl, buf + 5);
                snprintf(p->facts[at][1], sizeof p->facts[0][1], "%s", buf[5 + kl] ? buf + 5 + kl + 1 : "");
            }
            got |= PV_INFO;
        } else if (!strncmp(buf, "failed ", 7)) {
            snprintf(p->why, sizeof p->why, "%s", buf + 7);
            if (!p->failed) got |= PV_FAILED;
            gone(p, buf + 7);
        }
        if (mfd >= 0) close(mfd);
    }
    return got;
}

static void say(pvproc *p, const char *m)
{
    if (p->fd >= 0) send(p->fd, m, strlen(m), MSG_NOSIGNAL | MSG_DONTWAIT);
}

void pvproc_ack(pvproc *p) { p->frame = false; say(p, "ack"); }

void pvproc_play(pvproc *p, bool play)
{
    say(p, play ? "play" : "pause");
    p->playing = play;
}

void pvproc_seek(pvproc *p, int64_t ms)
{
    char m[40];
    snprintf(m, sizeof m, "seek %lld", (long long)ms);
    say(p, m);
    p->pos = ms;
}

void pvproc_stop(pvproc *p)
{
    if (p->fd >= 0) { close(p->fd); p->fd = -1; }
    if (p->pid > 0) {
        /* (nothing of it to keep: ended at once, not waited for) */
        int st;
        kill(p->pid, SIGKILL);
        waitpid(p->pid, &st, 0);
        p->pid = 0;
    }
    if (p->shm) { munmap(p->shm, p->shm_size); p->shm = NULL; }
    p->frame = false;
}
