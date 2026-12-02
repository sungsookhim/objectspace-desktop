/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Undo (0.8 step 5): Edit > Undo and Ctrl+Z in folder windows and on the
 * desktop undo the user's last job, wherever it was done (the service
 * keeps the last 20: osdd_undo.c). The menu item says what it undoes, as
 * the service last told ({event:"undo", label}); the undo's own job shows
 * its progress as any job; what changed since, and so was left, is named.
 */
#define _GNU_SOURCE
#include "shell.h"

char undo_label[300];

static void peeked(void *arg, const cv *reply)
{
    (void)arg;
    const cv *res = reply ? cv_get(reply, "result") : NULL;
    const char *l = res ? cv_text(res, "label") : NULL;
    snprintf(undo_label, sizeof undo_label, "%s", l ? l : "");
}

void undo_refresh(void) { svc_undo(true, peeked, NULL); }

bool undo_event(const cv *ev)
{
    const char *name = cv_text(ev, "event");
    if (!name || strcmp(name, "undo")) return false;
    const char *l = cv_text(ev, "label");
    snprintf(undo_label, sizeof undo_label, "%s", l ? l : "");
    return true;
}

static void undone(void *arg, const cv *reply)
{
    long folder = (long)(intptr_t)arg;
    const cv *ok = reply ? cv_get(reply, "ok") : NULL;
    static const char *const b[] = { "OK" };
    if (!ok || ok->k != CV_BOOL || !ok->b) {
        const char *m = reply ? cv_text(reply, "message") : NULL;
        ui_dialog_set_kind(ask("Undo", m && *m ? m : "Lost the connection to osdd.", b, 1, 0, NULL, NULL), UI_DIALOG_ERROR);
        return;
    }
    const cv *res = cv_get(reply, "result");
    int64_t job = -1;
    if (res) cv_int(res, "job", &job);
    const char *kind = res ? cv_text(res, "kind") : NULL, *dest = res ? cv_text(res, "dest") : NULL;
    if (job >= 0 && kind && *kind) {   /* its progress where it was asked for, as a drop's */
        struct jobtrack *t = calloc(1, sizeof *t);
        t->job = job;
        t->folder = folder;
        snprintf(t->kind, sizeof t->kind, "%s", kind);
        snprintf(t->dest, sizeof t->dest, "%s", dest ? dest : "");
        t->next = jobs;
        jobs = t;
    }
    const cv *left = res ? cv_get(res, "left") : NULL;
    size_t nl = left && left->k == CV_ARRAY ? left->n : 0;
    if (nl) {
        char list[600] = "";
        size_t o = 0;
        for (size_t i = 0; i < nl && i < 8; i++) {
            if (left->items[i].k != CV_TEXT) continue;
            const char *s = strrchr(left->items[i].s, '/');
            o += (size_t)snprintf(list + o, sizeof list - o, "%s%s", o ? ", " : "", s ? s + 1 : left->items[i].s);
            if (o >= sizeof list) break;
        }
        char m[1200];
        const char *l = cv_text(res, "label");
        snprintf(m, sizeof m, "Undid the %s, but not for %s%s: %s moved, renamed or deleted since.", l ? l : "job", list,
                 nl > 8 ? " and others" : "", nl == 1 ? "it was" : "they were");
        ask("Undo", m, b, 1, 0, NULL, NULL);
    } else if (job < 0) {
        const char *l = res ? cv_text(res, "label") : NULL;
        char m[400];
        snprintf(m, sizeof m, "Undid the %s.", l ? l : "job");
        set_status(folder, m);
    }
}

void undo_do(long folder)
{
    svc_undo(false, undone, (void *)(intptr_t)folder);
}
