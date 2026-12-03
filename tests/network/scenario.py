# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""Network shares (run by run.sh): the Network folder in Storages; a share
(a gvfs folder) as a share object, titled, its icon lit, its address on its
notebook; opening it opens its folder; a file made on it behind a window's
back told to the window; a title set on a file there (no attributes: the
database, by the share's address) kept when osdd starts again with the
share at another place; the share gone: its object gone from Network, back
(with its title) when the share is; Disconnect: gio's unmount; a server that
stops answering (0.9): the share not answering, then back."""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import harness  # noqa: E402

T, REPO = os.environ["T"], os.environ["REPO"]
SHARE = "smb-share:server=FileServer,share=projects"
fails = 0


def check(what, ok, more=""):
    global fails
    print(("ok   " if ok else "FAIL ") + what + (("  (" + str(more) + ")") if not ok and more != "" else ""))
    fails += not ok


class Svc:
    env = {"OSD_RUNTIME_DIR": os.environ["OSD_RUNTIME_DIR"]}


def start(gvfs):
    env = dict(os.environ, OSD_GVFS_DIR=gvfs)
    p = subprocess.Popen([REPO + "/build/osdd"], env=env, stderr=open(T + "/osdd.log", "a"))
    for _ in range(50):
        if subprocess.run([REPO + "/build/osdctl", "ping"], env=env, capture_output=True).returncode == 0:
            break
        time.sleep(0.1)
    return p, harness.Conn(Svc())


def stop(p):
    subprocess.run([REPO + "/build/osdctl", "shutdown"], capture_output=True)
    p.wait(timeout=10)


def listing(c, folder):
    r = c.request(op="list", target=folder, offset=0, count=100, details=True).get("result") or {}
    return {x.get("title") or x["name"]: x for x in r.get("items", [])}


def shares(it):
    """(Network's objects but Connect to a share)"""
    return {k: v for k, v in it.items() if k != "Connect to a share"}


def wait_list(c, folder, cond, secs=6):
    t = time.time()
    while time.time() - t < secs:
        it = listing(c, folder)
        if cond(it):
            return it
        time.sleep(0.2)
    return listing(c, folder)


os.makedirs(T + "/gvfs/" + SHARE + "/Reports")
with open(T + "/gvfs/" + SHARE + "/plan.txt", "w") as f:
    f.write("plan\n")
p, c = start(T + "/gvfs")
c.request(op="first_start", desktop=T + "/desk")
NET = T + "/xdg/data/objectspace/System/Storages/Network"
r = c.request(op="resolve", target=NET).get("result") or {}
check("Network in Storages, beside Drives (an OsdNetwork)", r.get("class") == "OsdNetwork", r)
st = wait_list(c, T + "/xdg/data/objectspace/System/Storages", lambda it: "Network" in it and "Drives" in it)
check("... its own icon (the globe's)", (st.get("Network", {}).get("icon") or "") == "theme:network", st.get("Network"))
it = wait_list(c, NET, lambda it: "projects on fileserver" in it)
sh = it.get("projects on fileserver", {})
check("a share (GNOME's smb) as a share object, titled by share and server", bool(sh), sorted(it))
check("... its icon a connected share's", sh.get("icon") == "theme:drive-net", sh.get("icon"))
st = c.request(op="settings", target=sh.get("name", "").lstrip("\x01")).get("result") or []
addr = [f.get("value") for pg in st for f in pg.get("fields", []) if f["key"] == "address"]
check("... its notebook: its address", addr == ["smb://fileserver/projects"], addr)
r = c.request(op="open", target=sh.get("name", "").lstrip("\x01"))
check("opening it opens its folder", r.get("ok") and r.get("result", {}).get("folder") == T + "/gvfs/" + SHARE, r)

# a window on the share: a file made behind its back is told within the polling
FOLDER = T + "/gvfs/" + SHARE
c.request(op="list", target=FOLDER, offset=0, count=100)
c.request(op="subscribe", objects=[], folders=[FOLDER], jobs=False)
time.sleep(1.5)   # (its first look: what is there)
with open(FOLDER + "/new.txt", "w") as f:
    f.write("made elsewhere\n")
ev = c.events(4, until=lambda m: m.get("event") == "content_added" and m.get("name") == "new.txt")
check("a file made on the share behind a window's back: told to it", any(m.get("name") == "new.txt" for m in ev),
      [m.get("event") for m in ev])
os.remove(FOLDER + "/new.txt")
ev = c.events(4, until=lambda m: m.get("event") == "content_removed" and m.get("name") == "new.txt")
check("... and when it goes", any(m.get("event") == "content_removed" for m in ev), [m.get("event") for m in ev])

# a title on a file there: no attributes, so the database, by the share's address
r = c.request(op="settings_set", target=FOLDER + "/plan.txt", values={"title": "The plan"})
time.sleep(0.6)
check("a title set on a file on the share", r.get("ok"), r)
try:
    os.getxattr(FOLDER + "/plan.txt", "user.osd.OsdObject")
    on_file = True
except OSError:
    on_file = False
check("... kept by Objectspace, not on the file (no attributes there)", not on_file)
stop(p)

# the share mounted elsewhere (another folder for GNOME's): the same share
os.rename(T + "/gvfs/" + SHARE, T + "/gvfs2/" + SHARE)
p, c = start(T + "/gvfs2")
it = wait_list(c, T + "/gvfs2/" + SHARE, lambda it: "The plan" in it)
check("mounted again at another place: the file's title still there", "The plan" in it, sorted(it))
it = wait_list(c, NET, lambda it: "projects on fileserver" in it)
check("... and one share object for it (not a second)", list(it).count("projects on fileserver") == 1 and len(shares(it)) == 1, sorted(it))

# the share gone: its object gone from Network; back with its title
c.request(op="settings_set", target=it["projects on fileserver"]["name"].lstrip("\x01"), values={"title": "Team projects"})
time.sleep(0.3)   # (its title still being saved as the share goes: it must not come back)
os.rename(T + "/gvfs2/" + SHARE, T + "/away")
it = wait_list(c, NET, lambda it: not shares(it))
check("the share gone (unmounted): its object gone from Network", not shares(it), sorted(it))
os.rename(T + "/away", T + "/gvfs2/" + SHARE)
it = wait_list(c, NET, lambda it: "Team projects" in it)
check("... mounted again: back, its own title kept", "Team projects" in it, sorted(it))

# Disconnect: GNOME's share through gio
sh = it.get("Team projects", {})
m = c.request(op="menu", target=sh.get("name", "").lstrip("\x01")).get("result") or []
check("its menu: Disconnect (not Delete)", any(x.get("label") == "Disconnect" for x in m) and not any(x.get("label") == "Delete..." for x in m),
      [x.get("label") for x in m])
r = c.request(op="share", target=sh.get("name", "").lstrip("\x01"), action="disconnect")
log = open(T + "/gio.log").read() if os.path.exists(T + "/gio.log") else ""
check("Disconnect: GNOME's unmount (gio mount -u its folder)", r.get("ok") and ("mount -u " + T + "/gvfs2/" + SHARE) in log, (r, log))
it = wait_list(c, NET, lambda it: not shares(it))
check("... and it is gone from Network", not shares(it), sorted(it))

# ---- Connect to a share (step 4)
it = listing(c, NET)
cs = [x for x in it.values() if x.get("title") == "Connect to a share"]
check("Connect to a share in Network (step 15), its icon", cs and cs[0].get("icon") in (None, "", "theme:net-connect"), list(it))
r = c.request(op="open", target=cs[0]["name"].lstrip("\x01")) if cs else {}
check("... opening it: the desktop asks for the address (view connect)", (r.get("result") or {}).get("view") == "connect", r)
r = c.request(op="connect", address="smb://filer/public", remember=False)
check("connect to a share needing no password: its folder", r.get("ok") and r["result"]["folder"].endswith("smb-share:server=filer,share=public"), r)
it = wait_list(c, NET, lambda it: "public on filer" in it)
check("... in Network", "public on filer" in it, sorted(it))
r = c.request(op="connect", address="smb://nohost/x", remember=False)
check("a server not there: said in words", r.get("error") == "not found" and "not found" in r.get("message", ""), r)
r = c.request(op="connect", address="smb://filer/secure", remember=False)
check("a share needing a password, none given: asked for", r.get("error") == "password needed", r)
r = c.request(op="connect", address="smb://filer/secure", user="alice", password="wrong", remember=True)
check("... a wrong one: refused, in words", r.get("error") == "refused" and "refused" in r.get("message", ""), r)
r = c.request(op="connect", address="smb://filer/secure", user="alice", password="secret", remember=True)
check("... the right one: connected", r.get("ok") and "share=secure" in r["result"]["folder"], r)
kr = open(T + "/keyring").read() if os.path.exists(T + "/keyring") else ""
check("Connect and remember: the password in the keyring, as GNOME's Files keeps it", "protocol smb server filer user alice\tsecret" in kr, kr)
it = wait_list(c, NET, lambda it: (it.get("secure on filer") or {}).get("icon") == "theme:drive-net-key")
sec = it.get("secure on filer", {})
check("its icon: lit (connected), a key on it (its password remembered)", sec.get("icon") == "theme:drive-net-key", sec)
m = [x.get("label") for x in c.request(op="menu", target=sec.get("name", "").lstrip("\x01")).get("result") or []]
check("its menu: Disconnect, Forget", "Disconnect" in m and "Forget" in m, m)
r = c.request(op="share", target=sec.get("name", "").lstrip("\x01"), action="disconnect")
time.sleep(1.5)
it = wait_list(c, NET, lambda it: (it.get("secure on filer") or {}).get("icon") == "theme:drive-net-off-key")
sec = it.get("secure on filer", {})
check("disconnected: still in Network (remembered), its LED dark, its key still on", sec.get("icon") == "theme:drive-net-off-key", sec)
m = [x.get("label") for x in c.request(op="menu", target=sec.get("name", "").lstrip("\x01")).get("result") or []]
check("... its menu: Connect, Forget", "Connect" in m and "Forget" in m and "Disconnect" not in m, m)
r = c.request(op="open", target=sec.get("name", "").lstrip("\x01"))
check("opened: connected again (the keyring's password, no asking), its folder", r.get("ok") and "share=secure" in (r.get("result") or {}).get("folder", ""), r)
r = c.request(op="share", target=sec.get("name", "").lstrip("\x01"), action="forget")
kr = open(T + "/keyring").read() if os.path.exists(T + "/keyring") else ""
check("Forget: its password out of the keyring", r.get("ok") and "user alice" not in kr, (r, kr))
time.sleep(1.5)
it = listing(c, NET)
check("... and, still connected, shown as any share (not remembered)", "secure on filer" in it, sorted(it))
check("... its icon: lit, no key (nothing remembered)", (it.get("secure on filer") or {}).get("icon") == "theme:drive-net", it.get("secure on filer"))

# the owner's: a server's address alone, an unknown computer, the user from the dialog
r = c.request(op="connect", address="smb://filer", remember=False)
check("a Windows server's address alone: its shares to choose from (not the hidden ones)", r.get("error") == "choose share"
      and r.get("message", "").split() == ["public", "secure"], r)
r = c.request(op="connect", address="sftp://newhost", remember=False)
check("an unknown computer: its question asked back, with its choices", r.get("error") == "question" and "[1] Log In Anyway" in r.get("message", ""), r)
r = c.request(op="connect", address="sftp://newhost", remember=False, answer=1)
check("... answered (Log In Anyway): connected", r.get("ok") and r["result"]["folder"].endswith("sftp:host=newhost"), r)
r = c.request(op="connect", address="sftp://pwhost", user="alice", password="secret", remember=False)
check("sftp: the user from the dialog put in the address (sftp://alice@pwhost)", r.get("ok") and "user=alice" in r["result"]["folder"], r)
r = c.request(op="connect", address="smb://filer/team", user="alice", password="secret", remember=True)
it = wait_list(c, NET, lambda it: "team on filer" in it)
tm = it.get("team on filer", {})
c.request(op="share", target=tm.get("name", "").lstrip("\x01"), action="disconnect")
it = wait_list(c, NET, lambda it: (it.get("team on filer") or {}).get("icon") == "theme:drive-net-off-key")
r = c.request(op="open", target=it["team on filer"]["name"].lstrip("\x01"))
time.sleep(2.5)
it = listing(c, NET)
n = sum(1 for x in it.values() if x.get("title") == "team on filer")
check("connected again from its object (the address now with the user): still one object, lit", r.get("ok") and n == 1
      and it["team on filer"].get("icon") == "theme:drive-net-key", (r, n, it.get("team on filer")))
# the keyring the user's choice (the System's Network page, the owner's): off,
# no key shown, nothing kept; on again, the key back
objs = (c.request(op="setup").get("result") or {}).get("objects") or {}
sysaddr = (objs.get("OsdSystem") or {}).get("address")
r = c.request(op="settings_set", target=sysaddr, values={"keyring": False})
it = wait_list(c, NET, lambda it: (it.get("team on filer") or {}).get("icon") == "theme:drive-net")
check("the keyring turned off: no key on the share", r.get("ok") and it.get("team on filer", {}).get("icon") == "theme:drive-net", (r, it.get("team on filer")))
kr0 = open(T + "/keyring").read() if os.path.exists(T + "/keyring") else ""
r = c.request(op="connect", address="sftp://pwhost", user="bob", password="secret2", remember=True)
kr = open(T + "/keyring").read() if os.path.exists(T + "/keyring") else ""
check("... Connect and remember: nothing put in the keyring", kr == kr0 and "bob" not in kr, kr)
r = c.request(op="settings_set", target=sysaddr, values={"keyring": True})
it = wait_list(c, NET, lambda it: (it.get("team on filer") or {}).get("icon") == "theme:drive-net-key")
check("... on again: the key back", it.get("team on filer", {}).get("icon") == "theme:drive-net-key", it.get("team on filer"))
# network resources as templates (0.8 step 10)
TPL = os.environ["OSD_TEMPLATES_DIR"]
tl = listing(c, TPL)
check("Templates: Windows share, SFTP server, WebDAV folder, NFS export", all(t in tl for t in
      ("Windows share", "SFTP server", "WebDAV folder", "NFS export")), sorted(tl))
ws = tl.get("Windows share", {})
r = c.request(op="from_template", target=ws.get("name", "").lstrip("\x01"), folder=T + "/desk")
res = r.get("result") or {}
check("... one dropped: its address asked (the connect view, smb:// filled in), where it was dropped", res.get("view") == "connect"
      and res.get("address") == "smb://" and res.get("folder") == T + "/desk", r)
r = c.request(op="from_template", target=tl.get("SFTP server", {}).get("name", "").lstrip("\x01"), folder=T + "/desk")
check("... SFTP's: sftp://", (r.get("result") or {}).get("address") == "sftp://", r)
os.rename(T + "/gvfs2/smb-share:server=filer,share=public", T + "/away-public") if os.path.exists(T + "/gvfs2/smb-share:server=filer,share=public") else None
r = c.request(op="connect", address="smb://filer/public", remember=False, shadow_in=T + "/desk")
check("... connected", r.get("ok"), r)
dk = wait_list(c, T + "/desk", lambda it: "public on filer" in it, secs=8)
sh = dk.get("public on filer", {})
info = c.request(op="resolve", target=sh.get("name", "").lstrip("\x01")).get("result") or {} if sh else {}
check("... a shadow of the share where it was dropped", info.get("class") == "OsdShadow", (sorted(dk), info))
# the owner's: a share put in the Trash Can is disconnected (left
# connected, it came back at the next connection); deleted, its shadows go
it = listing(c, NET)
pub = it.get("public on filer", {})
r = c.request(op="vtrash", target=pub.get("name", "").lstrip("\x01"))
log = open(T + "/gio.log").read()
check("a share put in the Trash Can: disconnected", r.get("ok") and "share=public" in log.split("mount -u")[-1], (r, log[-300:]))
r2 = c.request(op="connect", address="smb://filer/secure", user="alice", password="secret", remember=False)
time.sleep(2.5)
it = listing(c, NET)
check("... a connection after: it does not come back in Network", r2.get("ok") and "public on filer" not in it, sorted(it))
dk = listing(c, T + "/desk")
check("... its shadow on the desktop still there (in the Trash Can, it may come back)", "public on filer" in dk, sorted(dk))
r = c.request(op="vdelete", target=r.get("result", ""))
time.sleep(1)
dk = listing(c, T + "/desk")
check("deleted: its shadow on the desktop gone with it (not a data file)", r.get("ok") and "public on filer" not in dk, (r, sorted(dk)))
# a template dropped on Network itself: the share there, no shadow beside it
r = c.request(op="connect", address="smb://filer/public", remember=False, shadow_in=NET)
it = wait_list(c, NET, lambda it: "public on filer" in it, secs=8)
time.sleep(2)
it = listing(c, NET)
cls = [c.request(op="resolve", target=x["name"].lstrip("\x01")).get("result", {}).get("class") for x in it.values() if x.get("title") == "public on filer"]
check("a template dropped on Network: its share, no shadow of it there", cls == ["OsdShare"], cls)
# a share dragged out of Network: a shadow of it there, the share staying
it = listing(c, NET)
pub = it.get("public on filer", {})
r = c.request(op="vmove", target=pub.get("name", "").lstrip("\x01"), folder=T + "/desk")
info = c.request(op="resolve", target=r.get("result", "")).get("result") or {}
time.sleep(1)
check("a share dragged out of Network: a shadow of it there", r.get("ok") and info.get("class") == "OsdShadow", (r, info))
check("... the share still in Network", "public on filer" in listing(c, NET), sorted(listing(c, NET)))
# a connection half made (GNOME says mounted, no folder): asked; let go, connected again
open(T + "/half-mounted", "w").close()
r = c.request(op="connect", address="smb://filer/half", remember=False)
check("a connection half made: said to be there already (to be let go)", r.get("error") == "already", r)
open(T + "/half-asks", "w").close()
r = c.request(op="connect", address="smb://filer/half", remember=False)
check("... a password asked first, then \"already mounted\": the same (not a dead end)", r.get("error") == "already", r)
if os.environ.get("OSD_TEST_KO"):   # (a Korean session: GNOME's daemon says it in Korean)
    open(T + "/half-ko", "w").close()
    r = c.request(op="connect", address="smb://filer/half", remember=False)
    check("... said in Korean (the session's language): the same", r.get("error") == "already", r)
    os.remove(T + "/half-ko")
os.remove(T + "/half-asks")
r = c.request(op="connect", address="smb://filer/half", remember=False, remount=True)
check("... let go and connected again", r.get("ok") and "share=half" in (r.get("result") or {}).get("folder", "")
      and "mount -u smb://filer/half" in open(T + "/gio.log").read(), r)
r = c.request(op="refresh", folder=NET)
check("Refresh on Network: answered (its connections read again)", r.get("ok"), r)
t0 = time.time()
r = c.request(op="connect", address="sftp://hanghost", remember=False)
check("sftp without a user: the login's put in (sftp://me@host), at once", r.get("ok") and time.time() - t0 < 10, r)
# no keyring to be had (locked, none running): connected all the same, said in osdd's log
open(T + "/keyring-locked", "w").close()
r = c.request(op="connect", address="sftp://pwhost", user="alice", password="secret", remember=True)
os.remove(T + "/keyring-locked")
osdd_log = open(T + "/osdd.log").read()
check("Remember with no keyring to keep it: connected, the keyring's words in osdd's log", r.get("ok")
      and "the keyring did not keep the password of sftp://alice@pwhost: secret-tool: Cannot create an item in a locked collection" in osdd_log,
      (r, osdd_log[-400:]))
check("... and said to the user (a warning: no keyring)", "could not be remembered" in ((r.get("result") or {}).get("warning") or ""), r)

# (0.9 step 7) a server that stops answering: every look at its shares waits
# while $T/hang is there (OSD_SHARE_HANG); past the limit (OSD_SHARE_LIMIT_MS,
# 2 s here) the share is not answering: its icon dark, looks at it refused at
# once, the service answering all along; back when the server answers
PUB = [T + "/gvfs2/" + n for n in os.listdir(T + "/gvfs2") if "share=public" in n][0]
c.request(op="subscribe", objects=[], folders=[PUB], jobs=False)
c.events(0.3)
open(T + "/hang", "w").close()
t0 = time.time()
# (every share hangs: the one watched told of; the others' too, on their own)
ev = c.events(8, until=lambda m: m.get("event") == "share_answering" and m.get("mount") == PUB and not m.get("answering"))
took = time.time() - t0
hung = [m for m in ev if m.get("event") == "share_answering" and m.get("mount") == PUB]
check("a server that stops answering: its share not answering, past the limit (2 s)",
      hung and hung[-1].get("mount") == PUB and hung[-1].get("answering") is False and took < 6, (took, hung))
t0 = time.time()
r = c.request(op="list", target=PUB, offset=0, count=100)
check("... a look at it refused at once: \"Not answering\"", r.get("error") == "not answering"
      and r.get("message") == "Not answering" and time.time() - t0 < 1, (r, time.time() - t0))
t0 = time.time()
r = c.request(op="resolve", target=PUB + "/Reports")
check("... a request on an object there: the same", r.get("error") == "not answering" and time.time() - t0 < 1, r)
t0 = time.time()
home = listing(c, T + "/desk")
check("... the service still answering (another folder read)", time.time() - t0 < 1 and isinstance(home, dict), time.time() - t0)
it = listing(c, NET)
check("... its icon dark (not answering)", (it.get("public on filer") or {}).get("icon", "").startswith("theme:drive-net-off"),
      (it.get("public on filer") or {}).get("icon"))
os.remove(T + "/hang")
ev = c.events(6, until=lambda m: m.get("event") == "share_answering" and m.get("mount") == PUB and m.get("answering"))
check("the server answering again: the share back", any(m.get("event") == "share_answering" and m.get("mount") == PUB and m.get("answering") for m in ev),
      [m.get("event") for m in ev])
r = c.request(op="list", target=PUB, offset=0, count=100)
it = listing(c, NET)
check("... read again, its icon lit", r.get("ok") and (it.get("public on filer") or {}).get("icon", "").startswith("theme:drive-net")
      and "-off" not in it["public on filer"]["icon"], (r.get("error"), (it.get("public on filer") or {}).get("icon")))
osdd_log = open(T + "/osdd.log").read()
check("... both said in osdd's log", "is not answering" in osdd_log and "answers again" in osdd_log)
# GNOME's shares (the owner's VM): the server gone, every look fails at once
# with an input/output error (no wait): not answering too, at the next look
with open(T + "/hang", "w") as f:
    f.write("error\n")
t0 = time.time()
ev = c.events(6, until=lambda m: m.get("event") == "share_answering" and m.get("mount") == PUB and not m.get("answering"))
took = time.time() - t0
check("a server gone, its looks failing at once (an input/output error): not answering, at the next look",
      any(m.get("event") == "share_answering" and m.get("mount") == PUB and m.get("answering") is False for m in ev) and took < 3, took)
r = c.request(op="list", target=PUB, offset=0, count=100)
check("... a look at it: \"Not answering\" (not the error's words)", r.get("error") == "not answering", r)
check("... said in osdd's log, with the error", "is not answering: Input/output error" in open(T + "/osdd.log").read())
os.remove(T + "/hang")
ev = c.events(6, until=lambda m: m.get("event") == "share_answering" and m.get("mount") == PUB and m.get("answering"))
check("... the server back: the share back", any(m.get("event") == "share_answering" and m.get("mount") == PUB and m.get("answering") for m in ev))
stop(p)
osdd_log = open(T + "/osdd.log").read()
check("no sanitizer reports", "Sanitizer" not in osdd_log and "runtime error" not in osdd_log)
print("%d failed" % fails)
sys.exit(1 if fails else 0)
