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
    char shown[PATH_MAX];     /* a remembered share's address, shown (not sent: its target is) */
    char title[256];          /* ... and its title */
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
static void ask_user_said(struct conn *k, const char *refused);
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

static bool is_sftp(struct conn *k)
{
    const char *a = k->address[0] ? k->address : k->shown;
    return !strncmp(a, "sftp://", 7) || !strncmp(a, "ssh://", 6);
}

/* (0.9, the owner's) What is being connected, for the form: the kind of
 * share in words, its address without the user ("smb://server/share"),
 * and a name for the gist (its title, else its server). */
static void describe(struct conn *k, char *kind, size_t kn, char *addr, size_t an, char *name, size_t nn)
{
    const char *a = k->address[0] ? k->address : k->shown;
    static const struct { const char *scheme, *words; } kinds[] = {
        { "smb", "Windows share (SMB)" }, { "sftp", "SSH folder (SFTP)" }, { "ssh", "SSH folder (SFTP)" },
        { "nfs", "NFS export" }, { "dav", "WebDAV folder" }, { "davs", "WebDAV folder (secure)" },
        { "ftp", "FTP folder" }, { "ftps", "FTP folder (secure)" },
    };
    const char *sep = strstr(a, "://");
    snprintf(kind, kn, "Network share");
    for (size_t i = 0; sep && i < sizeof kinds / sizeof kinds[0]; i++)
        if (strlen(kinds[i].scheme) == (size_t)(sep - a) && !strncmp(a, kinds[i].scheme, (size_t)(sep - a))) snprintf(kind, kn, "%s", kinds[i].words);
    /* the address, its user taken out */
    const char *host = sep ? sep + 3 : a, *at = strchr(host, '@'), *sl = strchr(host, '/');
    if (sep && at && (!sl || at < sl)) snprintf(addr, an, "%.*s%s", (int)(host - a), a, at + 1);
    else snprintf(addr, an, "%s", a);
    if (k->title[0]) { snprintf(name, nn, "%s", k->title); return; }
    const char *h = sep && at && (!sl || at < sl) ? at + 1 : host;
    size_t hl = strcspn(h, "/:");
    if (hl) snprintf(name, nn, "%.*s", (int)hl, h);
    else snprintf(name, nn, "The share");
}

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
        k->keyfile[0] = 0;
        if (!strcmp(e, "refused")) ask_user_said(k, msg && *msg ? msg : "The server refused the user name or password.");   /* (said in the form) */
        else ask_user(k);
        return;
    }
    const char *b[] = { "OK" };
    events_raise("alert.error", "", "", (ui_rect){ 0, 0, 0, 0 });
    /* (0.9 step 5) a short message said; a long one (a server's words) behind Details */
    bool lng = msg && (strlen(msg) > 100 || strchr(msg, '\n'));
    k->dlg = ui_dialog_open(app, "Connect to a share",
                            lng || !(msg && *msg) ? (reply ? "The share could not be connected." : "Lost the connection to osdd.") : msg, b, 1, 0,
                            NULL, NULL);
    ui_dialog_set_kind(k->dlg, UI_DIALOG_ERROR);
    if (lng) ui_dialog_set_details(k->dlg, msg);
    last_dialog = k->dlg;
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
    k->dlg = ui_dialog_open_entry(app, "Connect to a share", "The key's passphrase.\nEmpty if it has none:", true, b, 2, 0, keypass_chosen, k);
    last_dialog = k->dlg;
}

static void ask_keyfile(struct conn *k)
{
    const char *b[] = { "Next", "Cancel" };
    k->dlg = ui_dialog_open_entry(app, "Connect to a share", "The SSH key file (its private key).\nIt is added to your SSH agent for this connection:",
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
 * Remember the password, the owner's: the keyring the user's choice) */
bool net_keyring = true;

/* (0.9 step 5) One form: user, the domain (a Windows share's), the
 * password, Remember; Connect, Key file... (SFTP), Cancel. */
struct form { int user, domain, pass, remember, keyfile; };
static struct form form_of(struct conn *k)
{
    const char *a = k->address[0] ? k->address : k->shown;
    bool smb = !strncmp(a, "smb://", 6);
    struct form f = { 0, smb ? 1 : -1, smb ? 2 : 1, -1, is_sftp(k) ? 1 : -1 };
    if (net_keyring) f.remember = f.pass + 1;
    return f;
}

/* what was last sent (self-tests: the form read back; never the password) */
char netconnect_sent[600];

static void form_chosen(void *arg, int choice)
{
    struct conn *k = arg;
    struct form f = form_of(k);
    if (choice < 0 || (choice != 0 && choice != f.keyfile)) { done(k); return; }   /* Cancel */
    const char *user = ui_dialog_field(k->dlg, f.user), *dom = f.domain >= 0 ? ui_dialog_field(k->dlg, f.domain) : "";
    if (*dom && !strchr(user, '\\')) snprintf(k->user, sizeof k->user, "%s\\%s", dom, user);   /* (as the service takes it) */
    else snprintf(k->user, sizeof k->user, "%s", user);
    if (choice == f.keyfile) { ask_keyfile(k); return; }   /* Key file... */
    snprintf(k->pass, sizeof k->pass, "%s", ui_dialog_field(k->dlg, f.pass));
    k->creds = true;
    k->remember = f.remember >= 0 && ui_dialog_checked(k->dlg, f.remember);
    snprintf(netconnect_sent, sizeof netconnect_sent, "user=%s password=%zu chars remember=%d", k->user, strlen(k->pass), k->remember);
    send(k, -1, NULL);
}

static void ask_user_said(struct conn *k, const char *refused)
{
    const char *b[3];
    int nb = 0;
    b[nb++] = "Connect";
    if (is_sftp(k)) b[nb++] = "Key file...";
    b[nb++] = "Cancel";
    char m[3 * PATH_MAX], kind[64], addr[PATH_MAX], name[256];
    describe(k, kind, sizeof kind, addr, sizeof addr, name, sizeof name);
    if (refused) snprintf(m, sizeof m, "%s\n%s: %s\nTry the user name and password again.", refused, kind, addr);
    else snprintf(m, sizeof m, "%s asks who you are.\n%s: %s\nIts user name and password:", name, kind, addr);
    k->dlg = ui_dialog_open(app, "Connect to a share", m, b, (size_t)nb, 0, form_chosen, k);
    if (refused) ui_dialog_set_kind(k->dlg, UI_DIALOG_WARNING);
    struct form f = form_of(k);
    /* the user (DOMAIN\user split), else the session's */
    const char *me = getenv("USER");
    char user[256], dom[128] = "";
    snprintf(user, sizeof user, "%s", k->user[0] ? k->user : me ? me : "");
    const char *a = k->address[0] ? k->address : k->shown, *sep = strstr(a, "://");   /* (a user in the address: it) */
    if (!k->user[0] && sep) {
        const char *at = strchr(sep + 3, '@'), *sl = strchr(sep + 3, '/');
        if (at && (!sl || at < sl)) {
            snprintf(user, sizeof user, "%.*s", (int)(at - sep - 3), sep + 3);
            char *semi = strchr(user, ';');   /* "dom;user" */
            if (semi) *semi = '\\';
        }
    }
    char *bs = strchr(user, '\\');
    if (bs && f.domain >= 0) { *bs = 0; snprintf(dom, sizeof dom, "%s", user); memmove(user, bs + 1, strlen(bs + 1) + 1); }
    ui_dialog_add_field(k->dlg, "User:", user, false);
    if (f.domain >= 0) ui_dialog_add_field(k->dlg, "Domain:", dom, false);
    ui_dialog_add_field(k->dlg, "Password:", "", true);
    if (f.remember >= 0) ui_dialog_add_check(k->dlg, "Remember the password", false);
    ui_dialog_focus_field(k->dlg, k->user[0] ? f.pass : f.user);   /* (a user known: its password) */
    last_dialog = k->dlg;
}

static void ask_user(struct conn *k) { ask_user_said(k, NULL); }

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
                                  "The share's or server's address.\nsmb://server or smb://server/share (Windows), nfs://server/export, "
                                  "sftp://host/folder, dav://host/folder (WebDAV) or ftp://host:",
                                  false, b, 2, 0, address_chosen, k);
    ui_dialog_set_text_end(k->dlg, start && *start ? start : "smb://");   /* (typed on after: the server) */
    last_dialog = k->dlg;
    events_raise("window.open", "Connect to a share", "window", (ui_rect){ 0, 0, 0, 0 });
}

/* a remembered share's address and title, read first (for the form) */
static void share_read(void *arg, const cv *reply)
{
    struct conn *k = arg;
    const cv *res = reply ? cv_get(reply, "result") : NULL;
    for (size_t i = 0; res && res->k == CV_ARRAY && i < res->n; i++) {
        const char *key = cv_text(&res->items[i], "name"), *v = cv_text(&res->items[i], "value");
        if (!key || !v) continue;
        if (!strcmp(key, "address")) snprintf(k->shown, sizeof k->shown, "%s", v);
        else if (!strcmp(key, "title")) snprintf(k->title, sizeof k->title, "%s", v);
    }
    ask_user(k);
}

void netconnect_password(const char *target)
{
    struct conn *k = calloc(1, sizeof *k);
    snprintf(k->target, sizeof k->target, "%s", target);
    svc_props(target, share_read, k);
}

/* Self-tests: the form for an address, as if its server had asked (a
 * title: a remembered share's, its address only shown). */
ui_dialog *netconnect_form_for(const char *address, const char *title)
{
    struct conn *k = calloc(1, sizeof *k);
    if (title) {
        snprintf(k->shown, sizeof k->shown, "%s", address);
        snprintf(k->title, sizeof k->title, "%s", title);
        snprintf(k->target, sizeof k->target, "vobj:selftest");
    } else {
        snprintf(k->address, sizeof k->address, "%s", address);
    }
    ask_user(k);
    return k->dlg;
}
