/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * Connect to a share (0.8 step 4): the address asked for, then whatever the
 * server asks: a user name and password (Connect, or Connect and remember:
 * kept in GNOME's keyring, as GNOME's Files keeps it; for SFTP a key file
 * instead, added to the SSH agent), a question (an unknown computer's
 * identity: its own choices), or, for a Windows server's address alone,
 * which of its shares (as GNOME's Files shows them); the share's folder
 * opened. The service connects (osdd_network.c: gio mount) and remembers
 * the share in Network; a remembered share opened while not connected
 * comes here for its password if the keyring has none.
 */
#define _GNU_SOURCE
#include "shell.h"

struct conn {
    char address[PATH_MAX];   /* typed, or "" for a share object's */
    char target[PATH_MAX];    /* a remembered share's object ("vobj:ID"), or "" */
    char user[256];
    char keyfile[PATH_MAX];
    char shadow_in[PATH_MAX]; /* a template dropped there (0.8): a shadow of the share there */
    bool remount;             /* "already connected": that connection let go first (the user's) */
    char pass[256];           /* (kept for a question's answer or a share chosen after; wiped at the end) */
    bool creds, remember;
    char choices[8][128];     /* a question's */
    int nchoices;
    ui_dialog *dlg;
    int tries;
};

static void ask_user(struct conn *k);
static void connected(void *arg, const cv *reply);

static void done(struct conn *k)
{
    explicit_bzero(k->pass, sizeof k->pass);
    free(k);
}

static void send(struct conn *k, int answer, const char *keypass)
{
    k->tries++;
    svc_connect_ex(k->address[0] ? k->address : NULL, k->target[0] ? k->target : NULL, k->creds ? k->user : NULL,
                   k->creds && !k->keyfile[0] ? k->pass : NULL, k->remember, answer, k->keyfile[0] ? k->keyfile : NULL, keypass,
                   k->shadow_in[0] ? k->shadow_in : NULL, k->remount, connected, k);
}

static bool is_sftp(struct conn *k) { return !strncmp(k->address, "sftp://", 7) || !strncmp(k->address, "ssh://", 6); }

/* a question gio asked: its message, then its choices ("[N] label") as buttons */
static void question_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    if (choice < 0 || choice >= k->nchoices) { done(k); return; }
    int n = atoi(k->choices[choice]);   /* (its number, as gio shows it) */
    send(k, n, NULL);
}

static void ask_question(struct conn *k, const char *text)
{
    char msg[1024] = "";
    size_t mo = 0;
    k->nchoices = 0;
    const char *b[9];
    char labels[8][128];
    for (const char *l = text, *n; *l; l = n + 1) {
        n = strchr(l, '\n');
        size_t ll = n ? (size_t)(n - l) : strlen(l);
        if (l[0] == '[' && k->nchoices < 8) {   /* "[0] Log In Anyway" */
            snprintf(k->choices[k->nchoices], sizeof k->choices[0], "%.*s", (int)(ll - 1), l + 1);
            const char *lab = strchr(k->choices[k->nchoices], ']');
            snprintf(labels[k->nchoices], sizeof labels[0], "%s", lab ? lab + 1 + (lab[1] == ' ') : k->choices[k->nchoices]);
            b[k->nchoices] = labels[k->nchoices];
            k->nchoices++;
        } else if (ll && mo + ll + 2 < sizeof msg) {
            mo += (size_t)snprintf(msg + mo, sizeof msg - mo, "%s%.*s", mo ? " " : "", (int)ll, l);
        }
        if (!n) break;
    }
    if (!k->nchoices) { const char *ok[] = { "OK" }; ask("Connect to a share", msg, ok, 1, 0, NULL, NULL); done(k); return; }
    events_raise("alert.warning", "", "", (ui_rect){ 0, 0, 0, 0 });
    k->dlg = ui_dialog_open(app, "Connect to a share", msg, b, (size_t)k->nchoices, 0, question_chosen, k);
    last_dialog = k->dlg;
}

/* a Windows server's address alone: its shares, one chosen */
static void share_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    if (choice != 0 || !*ui_dialog_text(k->dlg)) { done(k); return; }
    size_t l = strlen(k->address);
    while (l && k->address[l - 1] == '/') k->address[--l] = 0;
    char a[PATH_MAX];
    snprintf(a, sizeof a, "%s/%s", k->address, ui_dialog_text(k->dlg));
    snprintf(k->address, sizeof k->address, "%s", a);
    send(k, -1, NULL);
}

static void choose_share(struct conn *k, const char *names)
{
    char list[600] = "", first[128] = "";
    size_t o = 0;
    for (const char *l = names, *n; *l; l = n + 1) {
        n = strchr(l, '\n');
        size_t ll = n ? (size_t)(n - l) : strlen(l);
        if (!first[0]) snprintf(first, sizeof first, "%.*s", (int)ll, l);
        if (o + ll + 3 < sizeof list) o += (size_t)snprintf(list + o, sizeof list - o, "%s%.*s", o ? ", " : "", (int)ll, l);
        if (!n) break;
    }
    char msg[900];
    snprintf(msg, sizeof msg, "%s shares: %s. Which one?", k->address, list);
    const char *b[] = { "Connect", "Cancel" };
    k->dlg = ui_dialog_open_entry(app, "Connect to a share", msg, false, b, 2, 0, share_chosen, k);
    ui_dialog_set_text(k->dlg, first);
    last_dialog = k->dlg;
}

/* "already connected" (a connection half made, or one GNOME keeps): let it
 * go and connect again, or not */
static void already_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    if (choice != 0) { done(k); return; }
    k->remount = true;
    send(k, -1, NULL);
}

static void connected(void *arg, const cv *reply)
{
    struct conn *k = arg;
    const cv *ok = reply ? cv_get(reply, "ok") : NULL;
    if (ok && ok->k == CV_BOOL && ok->b) {
        const cv *res = cv_get(reply, "result");
        const char *folder = res ? cv_text(res, "folder") : NULL;
        if (folder && *folder) open_folder(folder, VIEW_LAST);
        const char *warn = res ? cv_text(res, "warning") : NULL;   /* (Remember: not kept) */
        if (warn && *warn) messages_post("The password was not remembered", warn, 1);
        events_raise("object.open", k->address[0] ? k->address : k->target, "share", (ui_rect){ 0, 0, 0, 0 });
        done(k);
        return;
    }
    const char *e = reply ? cv_text(reply, "error") : NULL, *msg = reply ? cv_text(reply, "message") : NULL;
    if (e && !strcmp(e, "question") && msg) { ask_question(k, msg); return; }
    if (e && !strcmp(e, "choose share") && msg) { choose_share(k, msg); return; }
    if (e && !strcmp(e, "already") && !k->remount) {
        char m[PATH_MAX + 300];
        snprintf(m, sizeof m, "%s\nDisconnect that connection, and connect again?", msg ? msg : "It is already connected.");
        const char *b[] = { "Disconnect and connect again", "Cancel" };
        events_raise("alert.warning", "", "", (ui_rect){ 0, 0, 0, 0 });
        k->dlg = ui_dialog_open(app, "Connect to a share", m, b, 2, 0, already_chosen, k);
        last_dialog = k->dlg;
        return;
    }
    if (e && (!strcmp(e, "password needed") || (!strcmp(e, "refused") && k->tries < 4))) {
        if (!strcmp(e, "refused")) {   /* (said, then asked again) */
            const char *b[] = { "OK" };
            ask("Connect to a share", msg && *msg ? msg : "The server refused the user name or password.", b, 1, 0, NULL, NULL);
        }
        k->keyfile[0] = 0;
        ask_user(k);
        return;
    }
    const char *b[] = { "OK" };
    events_raise("alert.error", "", "", (ui_rect){ 0, 0, 0, 0 });
    ask("Connect to a share", msg && *msg ? msg : reply ? "It could not be connected." : "Lost the connection to osdd.", b, 1, 0, NULL, NULL);
    done(k);
}

/* sftp: a key file, then its passphrase (empty: none) */
static void keypass_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    if (choice != 0) { done(k); return; }
    k->creds = true;
    send(k, -1, ui_dialog_text(k->dlg));   /* (wiped when the dialog goes) */
}

static void keyfile_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    if (choice != 0 || !*ui_dialog_text(k->dlg)) { done(k); return; }
    const char *t = ui_dialog_text(k->dlg), *home = getenv("HOME");
    if (t[0] == '~' && home) snprintf(k->keyfile, sizeof k->keyfile, "%s%s", home, t + 1);
    else snprintf(k->keyfile, sizeof k->keyfile, "%s", t);
    const char *b[] = { "Connect", "Cancel" };
    k->dlg = ui_dialog_open_entry(app, "Connect to a share", "The key's passphrase (empty if it has none):", true, b, 2, 0, keypass_chosen, k);
    last_dialog = k->dlg;
}

static void ask_keyfile(struct conn *k)
{
    const char *b[] = { "Next", "Cancel" };
    k->dlg = ui_dialog_open_entry(app, "Connect to a share", "The SSH key file (its private key), added to your SSH agent for this connection:",
                                  false, b, 2, 0, keyfile_chosen, k);
    const char *home = getenv("HOME");
    char def[PATH_MAX] = "~/.ssh/id_ed25519", p[PATH_MAX];
    snprintf(p, sizeof p, "%s/.ssh/id_ed25519", home ? home : "");
    if (access(p, R_OK)) {
        snprintf(p, sizeof p, "%s/.ssh/id_rsa", home ? home : "");
        if (!access(p, R_OK)) snprintf(def, sizeof def, "~/.ssh/id_rsa");
    }
    ui_dialog_set_text(k->dlg, def);
    last_dialog = k->dlg;
}

/* the System's "Remember passwords in the keyring" (setup.c; off: no
 * Connect and remember, the owner's: the keyring the user's choice) */
bool net_keyring = true;

/* the password dialog's buttons: Connect, [Connect and remember], [Key file...], Cancel */
static int btn_remember(struct conn *k) { (void)k; return net_keyring ? 1 : -1; }
static int btn_keyfile(struct conn *k) { return is_sftp(k) ? (net_keyring ? 2 : 1) : -1; }

static void pass_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    if (choice < 0 || (choice != 0 && choice != btn_remember(k) && choice != btn_keyfile(k))) { done(k); return; }   /* Cancel */
    if (choice == btn_keyfile(k)) { ask_keyfile(k); return; }   /* Key file... */
    snprintf(k->pass, sizeof k->pass, "%s", ui_dialog_text(k->dlg));
    k->creds = true;
    k->remember = choice == btn_remember(k);
    send(k, -1, NULL);
}

static void user_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    if (choice != 0) { done(k); return; }
    snprintf(k->user, sizeof k->user, "%s", ui_dialog_text(k->dlg));
    char m[PATH_MAX + 64];
    snprintf(m, sizeof m, "The password for %s:", k->user[0] ? k->user : "it");
    const char *b[4];
    int nb = 0;
    b[nb++] = "Connect";
    if (net_keyring) b[nb++] = "Connect and remember";
    if (is_sftp(k)) b[nb++] = "Key file...";
    b[nb++] = "Cancel";
    k->dlg = ui_dialog_open_entry(app, "Connect to a share", m, true, b, nb, 0, pass_chosen, k);
    last_dialog = k->dlg;
}

static void ask_user(struct conn *k)
{
    const char *b[] = { "Next", "Cancel" };
    char m[PATH_MAX + 160];
    snprintf(m, sizeof m, "%s asks for a user name and password. The user name%s:", k->address[0] ? k->address : "The share",
             !strncmp(k->address, "smb://", 6) ? " (DOMAIN\\user for a Windows domain)" : "");
    k->dlg = ui_dialog_open_entry(app, "Connect to a share", m, false, b, 2, 0, user_chosen, k);
    const char *me = getenv("USER");
    ui_dialog_set_text(k->dlg, k->user[0] ? k->user : me ? me : "");
    last_dialog = k->dlg;
}

static void address_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    if (choice != 0 || !*ui_dialog_text(k->dlg)) { done(k); return; }
    snprintf(k->address, sizeof k->address, "%s", ui_dialog_text(k->dlg));
    if (!strstr(k->address, "://")) {   /* "server/share": a Windows share, as GNOME's Files takes it */
        char a[PATH_MAX];
        snprintf(a, sizeof a, "smb://%s", k->address[0] == '\\' ? k->address + 2 : k->address);
        for (char *p = a; *p; p++) if (*p == '\\') *p = '/';
        snprintf(k->address, sizeof k->address, "%s", a);
    }
    send(k, -1, NULL);
}

void netconnect_open(void) { netconnect_open_at("smb://", NULL); }

/* A network resource's template dropped (0.8): its kind's start filled in;
 * connected, a shadow of the share where it was dropped */
void netconnect_open_at(const char *start, const char *folder)
{
    struct conn *k = calloc(1, sizeof *k);
    if (folder) snprintf(k->shadow_in, sizeof k->shadow_in, "%s", folder);
    const char *b[] = { "Connect", "Cancel" };
    k->dlg = ui_dialog_open_entry(app, "Connect to a share",
                                  "The share's or server's address: smb://server or smb://server/share (Windows), nfs://server/export, "
                                  "sftp://host/folder, dav://host/folder (WebDAV) or ftp://host",
                                  false, b, 2, 0, address_chosen, k);
    ui_dialog_set_text_end(k->dlg, start && *start ? start : "smb://");   /* (typed on after: the server) */
    last_dialog = k->dlg;
    events_raise("window.open", "Connect to a share", "window", (ui_rect){ 0, 0, 0, 0 });
}

void netconnect_password(const char *target)
{
    struct conn *k = calloc(1, sizeof *k);
    snprintf(k->target, sizeof k->target, "%s", target);
    ask_user(k);
}
