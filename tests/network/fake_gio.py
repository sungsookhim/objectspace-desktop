#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""gio and secret-tool standing in for tests/network (as either, by its
name): "gio mount ADDRESS" mounts into OSD_GVFS_DIR as GNOME's would (a
folder named as gvfs names them), asking for a user, a domain and a
password as gio does for a share that needs one (smb://filer/secure:
alice, secret; unless the keyring holds alice's); "gio mount -u PATH"
takes the folder away; "secret-tool store|clear|lookup ATTRS" keep the keyring in
$T/keyring. Every call logged in $T/gio.log."""
import os
import sys
import time

T = os.environ["T"]
GVFS = os.environ["OSD_GVFS_DIR"]
me = os.path.basename(sys.argv[0])
with open(T + "/gio.log", "a") as f:
    f.write(me + " " + " ".join(sys.argv[1:]) + "\n")

if me == "secret-tool":
    op, attrs = sys.argv[1], sys.argv[2:]
    if op == "store":
        attrs = attrs[2:]   # (--label LABEL)
        if os.path.exists(T + "/keyring-locked"):   # (no keyring to be had, the owner's VM?)
            sys.stderr.write("secret-tool: Cannot create an item in a locked collection\n")
            sys.exit(1)
        pw = sys.stdin.read()
        with open(T + "/keyring", "a") as f:
            f.write(" ".join(attrs) + "\t" + pw + "\n")
    elif op == "clear":
        key = " ".join(attrs)
        lines = open(T + "/keyring").read().splitlines() if os.path.exists(T + "/keyring") else []
        with open(T + "/keyring", "w") as f:
            f.writelines(l + "\n" for l in lines if not l.startswith(key))
    elif op == "lookup":   # (its password, if there is one: the icon's key)
        key = " ".join(attrs)
        lines = open(T + "/keyring").read().splitlines() if os.path.exists(T + "/keyring") else []
        pw = [l.split("\t", 1)[1] for l in lines if l.startswith(key) and "\t" in l]
        if not pw:
            sys.exit(1)
        sys.stdout.write(pw[0])
    sys.exit(0)

if sys.argv[1] == "list":   # a server's shares
    if "filer" in sys.argv[2]:
        print("IPC$\npublic\nsecure")
        sys.exit(0)
    sys.exit(2)
if sys.argv[1:3] == ["mount", "-u"]:
    if "://" in sys.argv[3]:   # by its address (a connection half made: let go)
        if "half" in sys.argv[3] and os.path.exists(T + "/half-mounted"):
            os.remove(T + "/half-mounted")
            sys.exit(0)
        print("gio: %s: Could not find enclosing mount" % sys.argv[3], flush=True)
        sys.exit(2)
    os.rename(sys.argv[3], T + "/unmounted-" + os.path.basename(sys.argv[3]))
    sys.exit(0)
addr = sys.argv[2]
if "nohost" in addr:
    print("gio: %s: Failed to retrieve share list from server: Name or service not known" % addr, flush=True)
    sys.exit(2)
if addr.rstrip("/") == "smb://filer":   # a server alone: its shares to browse, no folder (as gvfs)
    sys.exit(0)
if addr.endswith("filer/team"):   # its folder named with the user only when the address has one (the owner's twin)
    if "alice@" not in addr:
        sys.stdout.write("User [nobody]: "); sys.stdout.flush()
        user = sys.stdin.readline().strip()
        sys.stdout.write("Domain [WORKGROUP]: "); sys.stdout.flush()
        sys.stdin.readline()
    kr = open(T + "/keyring").read() if os.path.exists(T + "/keyring") else ""
    # (gvfs's own look in the keyring wants SMB's workgroup too, as the
    # owner's: the password the keyring holds is osdd's to give)
    if not ("alice@" in addr and "server filer user alice domain WORKGROUP\tsecret" in kr):
        sys.stdout.write("Password: "); sys.stdout.flush()
        if sys.stdin.readline().strip() != "secret":
            print("gio: %s: Failed to mount Windows share: Permission denied" % addr, flush=True)
            sys.exit(2)
    os.makedirs(GVFS + "/smb-share:server=filer,share=team" + (",user=alice" if "alice@" in addr else ""), exist_ok=True)
    sys.exit(0)
if "hanghost" in addr:   # (the owner's VM: no user in the address, no answer)
    if "@" not in addr:
        time.sleep(600)
    os.makedirs(GVFS + "/sftp:host=hanghost", exist_ok=True)
    sys.exit(0)
if "newhost" in addr:   # an unknown computer: asked about first
    print("The identity of the remote computer (newhost) is unknown.\nThis happens when you log in to a computer the first time.", flush=True)
    print("[1] Log In Anyway\n[2] Cancel Login", flush=True)   # (as gio shows it: from 1)
    sys.stdout.write("Choice: "); sys.stdout.flush()
    a = sys.stdin.readline().strip()
    if a != "1":
        print("gio: %s: Operation was cancelled" % addr, flush=True)
        sys.exit(2)
    os.makedirs(GVFS + "/sftp:host=newhost", exist_ok=True)
    sys.exit(0)
if addr.startswith("sftp://") and "pwhost" in addr:   # a user in the address, and a password
    if "alice@" not in addr:
        sys.stdout.write("Password: "); sys.stdout.flush()   # (for the wrong user: refused)
        sys.stdin.readline()
        print("gio: %s: Permission denied" % addr, flush=True)
        sys.exit(2)
    sys.stdout.write("Password: "); sys.stdout.flush()
    if sys.stdin.readline().strip() == "secret":
        os.makedirs(GVFS + "/sftp:host=pwhost,user=alice", exist_ok=True)
        sys.exit(0)
    print("gio: %s: Permission denied" % addr, flush=True)
    sys.exit(2)
if addr.endswith("filer/half"):   # mounted, its folder never made (the owner's: half connected)
    if os.path.exists(T + "/half-mounted") and os.path.exists(T + "/half-asks"):   # (a password asked first, then "already")
        sys.stdout.write("Password: "); sys.stdout.flush()
        sys.stdin.readline()
        if os.path.exists(T + "/half-ko"):   # (gvfsd words it in the session's language, the owner's Korean)
            print("gio: %s: 위치가 이미 마운트되어 있습니다" % addr, flush=True)
        else:
            print("gio: %s: Location is already mounted" % addr, flush=True)
        sys.exit(2)
    if os.path.exists(T + "/half-mounted"):
        print("gio: %s: Location is already mounted" % addr, flush=True)
        sys.exit(2)
    os.makedirs(GVFS + "/smb-share:server=filer,share=half", exist_ok=True)
    sys.exit(0)
if addr.endswith("/public"):
    os.makedirs(GVFS + "/smb-share:server=filer,share=public", exist_ok=True)
    sys.exit(0)
if addr.endswith("/secure"):
    keyring = open(T + "/keyring").read() if os.path.exists(T + "/keyring") else ""
    if "server filer user alice domain WORKGROUP" in keyring and "alice@" in addr:   # (as gvfs: the keyring's first, with its workgroup)
        os.makedirs(GVFS + "/smb-share:server=filer,share=secure,user=alice", exist_ok=True)
        sys.exit(0)
    print("Authentication Required\nEnter user and password for share \u201csecure\u201d on \u201cfiler\u201d:", flush=True)
    for _ in range(2):
        sys.stdout.write("User [nobody]: "); sys.stdout.flush()
        user = sys.stdin.readline()
        sys.stdout.write("Domain [WORKGROUP]: "); sys.stdout.flush()
        sys.stdin.readline()
        sys.stdout.write("Password: "); sys.stdout.flush()
        pw = sys.stdin.readline()
        if not pw:
            break
        if user.strip() == "alice" and pw.strip() == "secret":
            os.makedirs(GVFS + "/smb-share:server=filer,share=secure,user=alice", exist_ok=True)
            sys.exit(0)
    print("gio: %s: Failed to mount Windows share: Permission denied" % addr, flush=True)
    sys.exit(2)
print("gio: %s: No such file or directory" % addr, flush=True)
sys.exit(2)
