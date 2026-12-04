/* SPDX-License-Identifier: MIT */
/* SPDX-FileCopyrightText: 2026 Sungsoo Khim */
/*
 * The Remote Desktop object (0.10 step 7): this session shared by VNC.
 * Its settings (System Setup's OsdRemoteDesktop) come here; turned on, the
 * desktop makes what wayvnc needs and the compositor starts it (its "vnc"
 * command, compositor/share.c):
 *
 *  - TLS and RSA keys, made once with openssl, in the config folder's vnc/
 *    (only the user's);
 *  - the password, from the keyring (GNOME Keyring or another Secret
 *    Service, secret-tool: application objectspace, kind vnc) where the
 *    System's Network page keeps passwords there, else from vnc/password
 *    (only the user's); set with Set password... in the object's menu, or
 *    asked when sharing is turned on without one;
 *  - wayvnc's configuration (the address, the port, the user name - the
 *    login's - and the password), written while sharing in the runtime
 *    folder (only the user's, gone at logout) and removed after.
 *
 * Done in a child (openssl and secret-tool can take a moment): its last
 * line says what came of it. wayvnc's state comes back from the
 * compositor (remote_vnc_line); while it runs, wayvncctl's events say who
 * connects: TheBar shows the object's icon while one is (its menu: who,
 * Disconnect all, Stop sharing), and Messages gets a line for each.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "shell.h"
#include "icons.h"
#include "tray.h"

#define MAX_VIEWERS 16

static struct {
    /* the object's settings */
    bool share, view_only, net;
    int port;
    char screen[64];
    bool was_share;           /* (before this change: turned on now?) */
    bool read_once;           /* its settings came at least once */
    /* what runs */
    char running[256];        /* what was started (the settings, the password's generation); "" none */
    unsigned pw_gen;          /* the password changed: started again */
    pid_t prep;               /* the child making keys and the configuration */
    int prep_fd;
    char prep_out[1024];
    size_t prep_len;
    char conf[600];
    bool up;                  /* wayvnc running */
    char sock[512];
    pid_t watch;              /* wayvncctl event-receive */
    int watch_fd;
    char wbuf[4096];
    size_t wlen;
    int watch_tries;
    struct { char id[32], address[64]; } viewers[MAX_VIEWERS];
    size_t nviewers;
    cairo_surface_t *icon;
    ui_dialog *pw_dialog;
    char shown_state[160], shown_addr[300], shown_pw[160];
} rd = { .port = 5900, .prep_fd = -1, .watch_fd = -1 };

static void config_dir(char *out, size_t n)
{
    const char *cfg = getenv("OSD_CONFIG_DIR"), *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (cfg && *cfg) snprintf(out, n, "%s/vnc", cfg);
    else if (xdg && *xdg) snprintf(out, n, "%s/objectspace/vnc", xdg);
    else snprintf(out, n, "%s/.config/objectspace/vnc", home ? home : "");
}

static const char *user_name(void)
{
    struct passwd *pw = getpwuid(getuid());
    const char *u = pw && pw->pw_name ? pw->pw_name : getenv("USER");
    return u && *u ? u : "user";
}

static void written(void *arg, const cv *reply)
{
    (void)arg; (void)reply;
    props_info_changed("OsdRemoteDesktop");   /* (its page open: shown now) */
}

/* The object's information lines, written when they change. */
static void show(const char *key, char *was, size_t n, const char *text)
{
    if (!strcmp(was, text)) return;
    snprintf(was, n, "%s", text);
    const char *a = setup_addr("OsdRemoteDesktop");
    if (!*a) return;
    cv v = { .k = CV_TEXT, .s = (char *)text, .len = strlen(text) };
    svc_settings_set(a, key, &v, -1, written, NULL);
}

static void show_state(const char *text) { show("state", rd.shown_state, sizeof rd.shown_state, text); }

/* This computer's address on the network (the first `hostname -I` gives). */
static void net_address(char *out, size_t n)
{
    out[0] = 0;
    FILE *p = popen("hostname -I 2>/dev/null", "r");
    if (!p) return;
    char line[256] = "";
    if (fgets(line, sizeof line, p)) {
        line[strcspn(line, " \n")] = 0;
        snprintf(out, n, "%s", line);
    }
    pclose(p);
}

static void show_address(void)
{
    char t[300];
    if (!rd.up) t[0] = 0;
    else if (rd.net) {
        char ip[64];
        net_address(ip, sizeof ip);
        snprintf(t, sizeof t, "%s:%d (user %s); the firewall must let it in: sudo firewall-cmd --add-port=%d/tcp --permanent, then --reload",
                 ip[0] ? ip : "this computer's address", rd.port, user_name(), rd.port);
    } else
        snprintf(t, sizeof t, "localhost:%d (user %s), through an SSH tunnel: ssh -L %d:localhost:%d %s@this-computer",
                 rd.port, user_name(), rd.port, rd.port, user_name());
    show("address", rd.shown_addr, sizeof rd.shown_addr, t);
}

/* ------------------------------------------------------------ the password */

static bool password_in_file(void)
{
    char p[PATH_MAX];
    config_dir(p, sizeof p - 16);
    strcat(p, "/password");
    struct stat st;
    return stat(p, &st) == 0 && st.st_size > 0;
}

static void show_password(bool keyring_has)
{
    show("password", rd.shown_pw, sizeof rd.shown_pw,
         keyring_has ? "set (in the keyring)" : password_in_file() ? "set (in a file only you can read)"
                     : "not set (Set password... in this object's menu)");
}

static void reconcile(void);

/* The password kept: in the keyring (secret-tool, the password on its
 * input) where the System says so and there is one, else in the file. */
static bool keep_password(const char *pw)
{
    bool in_keyring = false;
    if (net_keyring) {
        int fds[2];
        if (pipe2(fds, O_CLOEXEC) == 0) {
            pid_t pid = fork();
            if (pid == 0) {
                dup2(fds[0], 0);
                int null = open("/dev/null", O_WRONLY);
                if (null >= 0) { dup2(null, 1); dup2(null, 2); }
                execlp("secret-tool", "secret-tool", "store", "--label=Objectspace Remote Desktop", "application", "objectspace",
                       "kind", "vnc", (char *)NULL);
                _exit(127);
            }
            close(fds[0]);
            if (write(fds[1], pw, strlen(pw)) < 0) {}
            close(fds[1]);
            int st = 0;
            in_keyring = pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0;
        }
    }
    char dir[PATH_MAX], p[PATH_MAX + 16];
    config_dir(dir, sizeof dir);
    snprintf(p, sizeof p, "%s/password", dir);
    if (in_keyring) { unlink(p); return true; }   /* (one place only) */
    char parent[PATH_MAX];
    snprintf(parent, sizeof parent, "%s", dir);
    char *sl = strrchr(parent, '/');
    if (sl) { *sl = 0; mkdir(parent, 0700); }
    mkdir(dir, 0700);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    bool ok = write(fd, pw, strlen(pw)) == (ssize_t)strlen(pw);
    fchmod(fd, 0600);
    close(fd);
    return ok;
}

static void password_chosen(void *ctx, int choice)
{
    (void)ctx;
    ui_dialog *d = rd.pw_dialog;
    rd.pw_dialog = NULL;
    const char *pw = d ? ui_dialog_text(d) : NULL;
    if (choice != 0 || !pw || !*pw) {
        if (rd.share && !rd.running[0] && !password_in_file()) {   /* turned on, no password chosen: off again */
            show_state("not shared: no password set");
        }
        return;
    }
    if (strchr(pw, '\n') || strlen(pw) > 128) { show_state("not shared: the password has a line break, or is too long"); return; }
    bool kr = net_keyring;
    if (!keep_password(pw)) { show_state("not shared: the password could not be kept"); return; }
    show_password(kr && !password_in_file());
    rd.pw_gen++;
    reconcile();
}

void remote_set_password(void)
{
    if (rd.pw_dialog) return;
    char msg[400];
    snprintf(msg, sizeof msg, "The password the other computer gives, with the user name %s.\n"
                              "A VNC viewer with TLS (VeNCrypt) or RSA-AES is needed: TigerVNC, Remmina.", user_name());
    static const char *const buttons[] = { "Set", "Cancel" };
    rd.pw_dialog = ui_dialog_open_entry(app, "Remote Desktop: password", msg, true, buttons, 2, 0, password_chosen, NULL);
}

/* ------------------------------------------------------ who is connected */

static void tray_menu_chosen(void *arg, int64_t id)
{
    (void)arg;
    if (id == 1) {   /* Disconnect all */
        for (size_t i = 0; i < rd.nviewers; i++) {
            pid_t pid = fork();
            if (pid == 0) {
                int null = open("/dev/null", O_WRONLY);
                if (null >= 0) { dup2(null, 1); dup2(null, 2); }
                execlp("wayvncctl", "wayvncctl", "-S", rd.sock, "client-disconnect", rd.viewers[i].id, (char *)NULL);
                _exit(127);
            }
            if (pid > 0) waitpid(pid, NULL, 0);
        }
    } else if (id == 2) setup_write("OsdRemoteDesktop", "share", "0");   /* Stop sharing */
}

static void tray_pressed(int button, ui_surface *on, ui_rect at, uint32_t serial)
{
    (void)button;
    ui_menu_item items[MAX_VIEWERS + 4];
    char labels[MAX_VIEWERS][96];
    size_t n = 0;
    for (size_t i = 0; i < rd.nviewers; i++) {
        snprintf(labels[i], sizeof labels[i], "Connected: %s", rd.viewers[i].address[0] ? rd.viewers[i].address : "(a viewer)");
        items[n++] = (ui_menu_item){ -1, labels[i], false, false, NULL, 0 };
    }
    items[n++] = (ui_menu_item){ -1, "-", false, false, NULL, 0 };
    items[n++] = (ui_menu_item){ 1, "Disconnect all", true, false, NULL, 0 };
    items[n++] = (ui_menu_item){ 2, "Stop sharing", true, false, NULL, 0 };
    ui_menu_popup(on, items, n, at.x, at.y + at.h, serial, tray_menu_chosen, NULL);
}

static void viewers_changed(void)
{
    char t[160];
    if (!rd.up) {
        tray_own_remove("remote-desktop");
        return;
    }
    if (!rd.nviewers) {
        snprintf(t, sizeof t, "shared%s, no one connected", rd.view_only ? " (view only)" : "");
        show_state(t);
        tray_own_remove("remote-desktop");
        return;
    }
    snprintf(t, sizeof t, "shared%s: %zu connected (%s%s)", rd.view_only ? " (view only)" : "", rd.nviewers, rd.viewers[0].address,
             rd.nviewers > 1 ? ", ..." : "");
    show_state(t);
    if (!rd.icon) rd.icon = icons_theme(NULL, "remote-desktop", 32);
    char tip[200];
    snprintf(tip, sizeof tip, "Remote Desktop: %zu connected", rd.nviewers);
    tray_own_set("remote-desktop", tip, rd.icon, tray_pressed);
}

/* "address":"1.2.3.4" from a JSON line: the text, or "" (null, none). */
static void json_text(const char *line, const char *key, char *out, size_t n)
{
    out[0] = 0;
    char k[64];
    snprintf(k, sizeof k, "\"%s\":\"", key);
    const char *p = strstr(line, k);
    if (!p) return;
    p += strlen(k);
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < n) out[i++] = *p++;
    out[i] = 0;
}

static void event_line(const char *line)
{
    char method[64], id[32], address[64];
    json_text(line, "method", method, sizeof method);
    json_text(line, "id", id, sizeof id);
    json_text(line, "address", address, sizeof address);
    if (!strcmp(method, "client-connected") && rd.nviewers < MAX_VIEWERS) {
        snprintf(rd.viewers[rd.nviewers].id, sizeof rd.viewers[0].id, "%s", id);
        snprintf(rd.viewers[rd.nviewers].address, sizeof rd.viewers[0].address, "%s", address);
        rd.nviewers++;
        char body[200];
        snprintf(body, sizeof body, "%s is connected to this session%s.", address[0] ? address : "A viewer",
                 rd.view_only ? " (view only)" : "");
        messages_post("Remote Desktop", body, 1);
        fprintf(stderr, "osd-shell: remote desktop: %s connected\n", address);
        viewers_changed();
    } else if (!strcmp(method, "client-disconnected")) {
        for (size_t i = 0; i < rd.nviewers; i++)
            if (!strcmp(rd.viewers[i].id, id)) {
                fprintf(stderr, "osd-shell: remote desktop: %s disconnected\n", rd.viewers[i].address);
                memmove(&rd.viewers[i], &rd.viewers[i + 1], (rd.nviewers - i - 1) * sizeof rd.viewers[0]);
                rd.nviewers--;
                break;
            }
        viewers_changed();
    }
}

static void watch_stop(void)
{
    if (rd.watch_fd >= 0) { ui_app_unwatch_fd(app, rd.watch_fd); close(rd.watch_fd); }
    rd.watch_fd = -1;
    if (rd.watch > 0) { kill(rd.watch, SIGTERM); waitpid(rd.watch, NULL, 0); }
    rd.watch = 0;
    rd.wlen = 0;
}

static void watch_start(void);

static void watch_input(void *arg, int fd, short rev)
{
    (void)arg; (void)rev;
    ssize_t n = read(fd, rd.wbuf + rd.wlen, sizeof rd.wbuf - 1 - rd.wlen);
    if (n <= 0) {
        if (n < 0 && errno == EAGAIN) return;
        watch_stop();
        /* (wayvncctl could not reach it yet, as wayvnc starts: again, a few times) */
        if (rd.up && rd.watch_tries++ < 10) watch_start();
        return;
    }
    rd.wlen += (size_t)n;
    rd.wbuf[rd.wlen] = 0;
    char *line = rd.wbuf, *nl;
    while ((nl = strchr(line, '\n'))) {
        *nl = 0;
        event_line(line);
        line = nl + 1;
    }
    rd.wlen = strlen(line);
    memmove(rd.wbuf, line, rd.wlen + 1);
    if (rd.wlen == sizeof rd.wbuf - 1) rd.wlen = 0;
}

static void watch_start(void)
{
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fds[1], 1);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) dup2(null, 2);
        if (rd.watch_tries) usleep(300000);
        execlp("wayvncctl", "wayvncctl", "-S", rd.sock, "-w", "--json", "event-receive", (char *)NULL);
        _exit(127);
    }
    close(fds[1]);
    if (pid < 0) { close(fds[0]); return; }
    rd.watch = pid;
    rd.watch_fd = fds[0];
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    ui_app_watch_fd(app, fds[0], POLLIN, watch_input, NULL);
}

/* ------------------------------------------------------- starting, stopping */

/* "V TAB running TAB SOCKET", "V TAB stopped", "V TAB failed TAB WHY" (the compositor's). */
void remote_vnc_line(char **f, int k)
{
    if (k >= 3 && !strcmp(f[1], "running")) {
        rd.up = true;
        snprintf(rd.sock, sizeof rd.sock, "%s", f[2]);
        rd.nviewers = 0;
        rd.watch_tries = 0;
        watch_stop();
        watch_start();
        viewers_changed();
        show_address();
        return;
    }
    bool failed = k >= 2 && !strcmp(f[1], "failed");
    rd.up = false;
    rd.nviewers = 0;
    watch_stop();
    viewers_changed();
    if (rd.conf[0]) { unlink(rd.conf); rd.conf[0] = 0; }   /* (the password in it) */
    if (failed) {
        char t[160];
        snprintf(t, sizeof t, "not shared: %s", k >= 3 ? f[2] : "wayvnc stopped");
        show_state(t);
        messages_post("Remote Desktop", t, 2);
        rd.running[0] = 0;
    } else if (!rd.share) show_state("not shared");
    show_address();
}

static void prep_done(void *arg, int fd, short rev)
{
    (void)arg; (void)rev;
    ssize_t n = read(fd, rd.prep_out + rd.prep_len, sizeof rd.prep_out - 1 - rd.prep_len);
    if (n > 0) { rd.prep_len += (size_t)n; rd.prep_out[rd.prep_len] = 0; return; }
    if (n < 0 && errno == EAGAIN) return;
    ui_app_unwatch_fd(app, fd);
    close(fd);
    rd.prep_fd = -1;
    if (rd.prep > 0) waitpid(rd.prep, NULL, 0);
    rd.prep = 0;
    /* its last line: "ok CONF KEYRING|FILE", "nopassword", "error WHY" */
    char *last = rd.prep_out, *nl;
    while ((nl = strchr(last, '\n')) && nl[1]) last = nl + 1;
    last[strcspn(last, "\n")] = 0;
    if (!rd.share) return;   /* (turned off meanwhile) */
    if (!strncmp(last, "ok ", 3)) {
        char conf[600], where[16] = "";
        if (sscanf(last + 3, "%599s %15s", conf, where) < 1) return;
        snprintf(rd.conf, sizeof rd.conf, "%s", conf);
        show_password(!strcmp(where, "keyring"));
        char arg2[1000];
        snprintf(arg2, sizeof arg2, "on\t%s\t%d\t%s", conf, rd.view_only ? 1 : 0, rd.screen);
        winlist_ext("vnc", arg2);
        show_state("starting...");
    } else if (!strcmp(last, "nopassword")) {
        rd.running[0] = 0;
        show_password(false);
        show_state("not shared: no password set");
        remote_set_password();
    } else {
        rd.running[0] = 0;
        char t[160];
        snprintf(t, sizeof t, "not shared: %s", !strncmp(last, "error ", 6) ? last + 6 : "the keys could not be made");
        show_state(t);
    }
}

/* Keys (made once), the password (keyring, else the file), wayvnc's
 * configuration: in a child, a shell script; its last line on the pipe. */
static void prepare(void)
{
    char dir[PATH_MAX];
    config_dir(dir, sizeof dir);
    const char *rt = getenv("XDG_RUNTIME_DIR");
    char conf[600];
    snprintf(conf, sizeof conf, "%s/osd-wayvnc-%d.conf", rt && *rt ? rt : "/tmp", (int)getpid());
    static const char script[] =
        "d=\"$OSD_VNC_DIR\"; umask 077; mkdir -p \"$d\" || { echo 'error the folder for its keys could not be made'; exit 0; }\n"
        "command -v wayvnc >/dev/null || { echo 'error wayvnc is not installed (sudo dnf install wayvnc)'; exit 0; }\n"
        "[ -s \"$d/tls.key\" ] && [ -s \"$d/tls.crt\" ] || openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes "
        "-keyout \"$d/tls.key\" -out \"$d/tls.crt\" -days 3650 -subj /CN=Objectspace >/dev/null 2>&1 || { echo 'error openssl could not make its keys'; exit 0; }\n"
        "[ -s \"$d/rsa.pem\" ] || openssl genrsa -traditional -out \"$d/rsa.pem\" 2048 >/dev/null 2>&1 || { echo 'error openssl could not make its keys'; exit 0; }\n"
        "pw=; where=file\n"
        "if [ \"$OSD_VNC_KEYRING\" = 1 ] && command -v secret-tool >/dev/null; then\n"
        "  pw=$(timeout 30 secret-tool lookup application objectspace kind vnc 2>/dev/null) && [ -n \"$pw\" ] && where=keyring\n"
        "fi\n"
        "[ -n \"$pw\" ] || pw=$(cat \"$d/password\" 2>/dev/null)\n"
        "[ -n \"$pw\" ] || { echo nopassword; exit 0; }\n"
        "printf 'address=%s\\nport=%s\\nenable_auth=true\\nusername=%s\\npassword=%s\\nprivate_key_file=%s\\ncertificate_file=%s\\nrsa_private_key_file=%s\\n' "
        "\"$OSD_VNC_ADDRESS\" \"$OSD_VNC_PORT\" \"$OSD_VNC_USER\" \"$pw\" \"$d/tls.key\" \"$d/tls.crt\" \"$d/rsa.pem\" > \"$OSD_VNC_CONF\" "
        "|| { echo 'error its configuration could not be written'; exit 0; }\n"
        "echo \"ok $OSD_VNC_CONF $where\"\n";
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) < 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fds[1], 1);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 2); }
        char port[16];
        snprintf(port, sizeof port, "%d", rd.port);
        setenv("OSD_VNC_DIR", dir, 1);
        setenv("OSD_VNC_CONF", conf, 1);
        setenv("OSD_VNC_PORT", port, 1);
        setenv("OSD_VNC_USER", user_name(), 1);
        setenv("OSD_VNC_ADDRESS", rd.net ? "0.0.0.0" : "127.0.0.1", 1);
        setenv("OSD_VNC_KEYRING", net_keyring ? "1" : "0", 1);
        execl("/bin/sh", "sh", "-c", script, (char *)NULL);
        _exit(127);
    }
    close(fds[1]);
    if (pid < 0) { close(fds[0]); return; }
    rd.prep = pid;
    rd.prep_fd = fds[0];
    rd.prep_len = 0;
    rd.prep_out[0] = 0;
    fcntl(fds[0], F_SETFL, O_NONBLOCK);
    ui_app_watch_fd(app, fds[0], POLLIN, prep_done, NULL);
    show_state("starting...");
}

/* The settings as they are now: started, started again (another port,
 * ...), or stopped, as they differ from what runs. */
static void reconcile(void)
{
    if (!shell_desktop || !rd.read_once) return;
    char want[256] = "";
    if (rd.share)
        snprintf(want, sizeof want, "%d|%d|%d|%s|%u|%d", rd.view_only, rd.net, rd.port, rd.screen, rd.pw_gen, net_keyring);
    if (!strcmp(want, rd.running)) return;
    snprintf(rd.running, sizeof rd.running, "%s", want);
    if (!rd.share) {
        if (rd.prep > 0) { kill(rd.prep, SIGTERM); }
        winlist_ext("vnc", "off");
        if (!rd.up) show_state("not shared");
        return;
    }
    if (rd.prep > 0) return;   /* (being made: done, then this again) */
    prepare();
}

/* ------------------------------------------------------------- settings */

void remote_setup_begin(void) { rd.was_share = rd.share; }

void remote_setting(const char *key, const char *val)
{
    if (!strcmp(key, "share")) rd.share = strcmp(val, "0") != 0;
    else if (!strcmp(key, "view_only")) rd.view_only = strcmp(val, "0") != 0;
    else if (!strcmp(key, "listen")) rd.net = !strcmp(val, "the network");
    else if (!strcmp(key, "port")) { int p = atoi(val); rd.port = p > 0 && p < 65536 ? p : 5900; }
    else if (!strcmp(key, "screen")) snprintf(rd.screen, sizeof rd.screen, "%s", val);
    else if (!strcmp(key, "state")) snprintf(rd.shown_state, sizeof rd.shown_state, "%s", val);
    else if (!strcmp(key, "address")) snprintf(rd.shown_addr, sizeof rd.shown_addr, "%s", val);
    else if (!strcmp(key, "password")) snprintf(rd.shown_pw, sizeof rd.shown_pw, "%s", val);
}

void remote_setup_end(void)
{
    bool first = !rd.read_once;
    rd.read_once = true;
    if (!shell_desktop) return;
    if (first && !rd.share) {   /* (at login: the page says so, whatever it said at the last logout) */
        show_state("not shared");
        show("address", rd.shown_addr, sizeof rd.shown_addr, "");
    }
    reconcile();
}

/* (the prep child's leftovers at logout: the configuration has the password) */
void remote_quit(void)
{
    if (rd.conf[0]) unlink(rd.conf);
    watch_stop();
}
