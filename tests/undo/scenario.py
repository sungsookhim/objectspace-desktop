# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""Undo for jobs (run by run.sh): a move, a copy, Trash, a rename and an
object made, each undone; two undone in turn; a move whose items changed
since (the rest undone, that one named); a clash's renamed item back under
its old name; the history across a restart; at most 20 kept."""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import harness  # noqa: E402

T, REPO = os.environ["T"], os.environ["REPO"]
A, B, C = T + "/A", T + "/B", T + "/C"
fails = 0


def check(what, ok, more=""):
    global fails
    print(("ok   " if ok else "FAIL ") + what + (("  (" + str(more) + ")") if not ok and more != "" else ""))
    fails += not ok


class Svc:
    env = {"OSD_RUNTIME_DIR": os.environ["OSD_RUNTIME_DIR"]}


def start():
    p = subprocess.Popen([REPO + "/build/osdd"], stderr=open(T + "/osdd.log", "a"))
    for _ in range(50):
        if subprocess.run([REPO + "/build/osdctl", "ping"], capture_output=True).returncode == 0:
            break
        time.sleep(0.1)
    return p, harness.Conn(Svc())


def stop(p):
    subprocess.run([REPO + "/build/osdctl", "shutdown"], capture_output=True)
    p.wait(timeout=10)


def touch(path, text="x\n"):
    with open(path, "w") as f:
        f.write(text)


def wait_job(c, jid, timeout=20):
    end = time.time() + timeout
    while time.time() < end:
        st = c.request(op="job", job=jid).get("result", {})
        if st.get("state") in ("done", "failed", "cancelled") or st.get("conflict"):
            return st
        time.sleep(0.05)
    return {}


def job(c, kind, folder, items, dest=""):
    sel = c.request(op="select", folder=folder, items=items)["result"]
    jid = c.request(op=kind, selection=sel, dest=dest)["result"]
    return wait_job(c, jid), jid


def settle(c):
    """(a finished job's record is kept on the loop just after)"""
    time.sleep(0.3)
    c.request(op="ping")


def peek(c):
    return c.request(op="undo_peek").get("result") or {}


def undo(c):
    r = c.request(op="undo")
    res = r.get("result") or {}
    if res.get("job", -1) >= 0:
        res["state"] = wait_job(c, res["job"])
    settle(c)
    return r, res


for n in "abcdeghi":
    touch(A + "/" + n + ".txt", n + "\n")
p, c = start()
c.request(op="subscribe", objects=[], folders=[], jobs=True)
check("nothing to undo at first", peek(c).get("label") == "" and c.request(op="undo").get("error") == "nothing", peek(c))

# a move
job(c, "move", A, ["a.txt", "b.txt"], B)
settle(c)
check("a move: the Edit menu's item says it", peek(c).get("label") == "move of 2 objects to B", peek(c))
r, res = undo(c)
check("... undone: back where they were", os.path.exists(A + "/a.txt") and os.path.exists(A + "/b.txt") and not os.listdir(B), (r, os.listdir(B)))
check("... an undo is a job (with its progress)", res.get("state", {}).get("state") == "done", res)
check("... and not itself kept to undo", peek(c).get("label") == "", peek(c))

# a copy
job(c, "copy", A, ["c.txt"], B)
settle(c)
check("a copy: said", peek(c).get("label") == "copy of c.txt to B", peek(c))
undo(c)
check("... undone: the copy into the Trash Can, the original kept", not os.path.exists(B + "/c.txt") and os.path.exists(A + "/c.txt"))
trash = T + "/xdg/data/Trash/files"
check("... (in the Trash Can, not deleted)", os.path.exists(trash + "/c.txt"), os.listdir(trash) if os.path.isdir(trash) else "")

# Trash
job(c, "trash", A, ["d.txt"])
settle(c)
check("put in the Trash Can: said", peek(c).get("label") == "putting d.txt in the Trash Can", peek(c))
undo(c)
check("... undone: put back", os.path.exists(A + "/d.txt") and not os.path.exists(trash + "/d.txt"))

# a rename, then an object made: two undone in turn
r = c.request(op="rename", target=A + "/e.txt", name="f.txt")
c.request(op="create", folder=A, **{"class": "OsdFolder"}, title="Made")
settle(c)
check("a rename, then an object made: the newest first", peek(c).get("label") == "making Made" and peek(c).get("count") == 2, peek(c))
undo(c)
check("... the made one undone: into the Trash Can", not os.path.exists(A + "/Made"))
check("... then the rename's turn", peek(c).get("label") == "rename of e.txt to f.txt", peek(c))
undo(c)
check("... undone: its old name back", os.path.exists(A + "/e.txt") and not os.path.exists(A + "/f.txt"))

# a shadow made: undone into the Trash Can (the original kept)
r = c.request(op="shadow", target=A + "/c.txt", folder=B)
settle(c)
shadows = lambda: [x for x in (c.request(op="list", target=B, offset=0, count=50).get("result") or {}).get("items", [])]
check("a shadow made: kept to undo", peek(c).get("label") == "making a shadow" and len(shadows()) == 1, (peek(c), shadows()))
undo(c)
check("... undone: the shadow gone, its original kept", not shadows() and os.path.exists(A + "/c.txt"), shadows())

# changed since: one moved away again
job(c, "move", A, ["g.txt", "h.txt"], B)
settle(c)
os.rename(B + "/h.txt", C + "/h.txt")
r, res = undo(c)
check("a move whose item was moved since: the rest undone", os.path.exists(A + "/g.txt") and os.path.exists(C + "/h.txt"))
check("... and that one named", res.get("left") == [B + "/h.txt"], res)

# a clash: the renamed one back under its old name
touch(B + "/i.txt", "other\n")
sel = c.request(op="select", folder=A, items=["i.txt"])["result"]
jid = c.request(op="move", selection=sel, dest=B)["result"]
st = wait_job(c, jid)
c.request(op="job_decide", job=jid, decision="rename", all=False)
st = wait_job(c, jid)
moved = sorted(x for x in os.listdir(B) if x != "i.txt")
settle(c)
undo(c)
check("a clash's renamed item (%s): back under its old name" % (moved[:1] or "?"), open(A + "/i.txt").read() == "i\n"
      and open(B + "/i.txt").read() == "other\n" and len(os.listdir(B)) == 1, (moved, os.listdir(A), os.listdir(B)))

# kept across a restart
job(c, "move", A, ["a.txt"], B)
settle(c)
stop(p)
p, c = start()
check("after a restart: still there to undo", peek(c).get("label") == "move of a.txt to B", peek(c))
undo(c)
check("... and undone", os.path.exists(A + "/a.txt"))

# twenty kept
for k in range(22):
    c.request(op="rename", target=A + "/" + ("b.txt" if k % 2 == 0 else "b2.txt"), name="b2.txt" if k % 2 == 0 else "b.txt")
settle(c)
check("at most 20 kept", peek(c).get("count") == 20, peek(c))
stop(p)
osdd_log = open(T + "/osdd.log").read()
check("no sanitizer reports", "Sanitizer" not in osdd_log and "runtime error" not in osdd_log)
print("%d failed" % fails)
sys.exit(1 if fails else 0)
