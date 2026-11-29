# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""Disk full (run by run.sh, in a user namespace with a 2 MB tmpfs at
$T/small): fits says before; a copy that fills it pauses on the item with
no room (its half-written copy removed), Skip goes on, Retry after room is
made copies it, Cancel stops; a move within a file system needs no room."""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import harness  # noqa: E402

T, REPO = os.environ["T"], os.environ["REPO"]
A, SMALL = T + "/A", T + "/small"
fails = 0


def check(what, ok, more=""):
    global fails
    print(("ok   " if ok else "FAIL ") + what + (("  (" + str(more) + ")") if not ok and more != "" else ""))
    fails += not ok


class Svc:
    env = {"OSD_RUNTIME_DIR": os.environ["OSD_RUNTIME_DIR"]}


MB = 1024 * 1024
for n in ("big1", "big2"):
    with open(A + "/" + n, "wb") as f:
        f.write(os.urandom(1200 * 1024))
with open(A + "/tiny", "w") as f:
    f.write("tiny\n")

p = subprocess.Popen([REPO + "/build/osdd"], stderr=open(T + "/osdd.log", "a"))
for _ in range(50):
    if subprocess.run([REPO + "/build/osdctl", "ping"], capture_output=True).returncode == 0:
        break
    time.sleep(0.1)
c = harness.Conn(Svc())


def sel(folder, items):
    return c.request(op="select", folder=folder, items=items)["result"]


def wait(jid, timeout=20):
    end = time.time() + timeout
    while time.time() < end:
        st = c.request(op="job", job=jid).get("result", {})
        if st.get("state") in ("done", "failed", "cancelled", "needs-decision"):
            return st
        time.sleep(0.05)
    return {}


def leftovers():
    return [x for x in os.listdir(SMALL) if x not in ("big1", "big2", "tiny")]


# told before
r = c.request(op="fits", selection=sel(A, ["big1", "big2"]), dest=SMALL, kind="copy").get("result") or {}
check("a copy that will not fit: said before it starts", r.get("fits") is False and r.get("need", 0) > r.get("free", 0) > 0, r)
r = c.request(op="fits", selection=sel(A, ["tiny"]), dest=SMALL, kind="copy").get("result") or {}
check("... one that will: fits", r.get("fits") is True, r)
os.makedirs(T + "/A2", exist_ok=True)
r = c.request(op="fits", selection=sel(A, ["big1", "big2"]), dest=T + "/A2", kind="move").get("result") or {}
check("a move within a file system: needs no room", r.get("fits") is True and r.get("need") == 0, r)

# copied anyway: paused when full, Skip
jid = c.request(op="copy", selection=sel(A, ["big1", "big2", "tiny"]), dest=SMALL)["result"]
st = wait(jid)
check("copied anyway: paused when full, on the item with no room", st.get("state") == "needs-decision" and st.get("full") == "big2"
      and st.get("full_why") == "disk", st)
check("... its half-written copy removed", not leftovers(), os.listdir(SMALL))
c.request(op="job_decide", job=jid, decision="skip", all=False)
st = wait(jid)
check("Skip: the rest copied, that one skipped", st.get("state") == "done" and st.get("skipped") == ["big2"]
      and sorted(os.listdir(SMALL)) == ["big1", "tiny"], (st, os.listdir(SMALL)))

# Retry after room is made
jid = c.request(op="copy", selection=sel(A, ["big2"]), dest=SMALL)["result"]
st = wait(jid)
check("again: paused", st.get("state") == "needs-decision" and st.get("full") == "big2", st)
r = c.request(op="job_decide", job=jid, decision="rename", all=False)
check("... (Rename is not an answer to it)", r.get("ok") is False, r)
os.remove(SMALL + "/big1")
c.request(op="job_decide", job=jid, decision="retry", all=False)
st = wait(jid)
check("Retry after room is made: copied", st.get("state") == "done" and os.path.getsize(SMALL + "/big2") == 1200 * 1024, (st, os.listdir(SMALL)))

# Cancel
jid = c.request(op="copy", selection=sel(A, ["big1"]), dest=SMALL)["result"]
st = wait(jid)
c.request(op="job_cancel", job=jid)
st = wait(jid)
check("Cancel: stopped, nothing half-written left", st.get("state") == "cancelled" and not leftovers()
      and "big1" not in os.listdir(SMALL), (st, os.listdir(SMALL)))

subprocess.run([REPO + "/build/osdctl", "shutdown"], capture_output=True)
p.wait(timeout=10)
log = open(T + "/osdd.log").read()
check("no sanitizer reports", "Sanitizer" not in log and "runtime error" not in log)
print("%d failed" % fails)
sys.exit(1 if fails else 0)
