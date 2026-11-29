# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""Central objects tidied (run by run.sh): P a plain folder, K one that keeps
objects as files, D a folder deleted outside Objectspace, E one that stays."""
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import harness  # noqa: E402

T, REPO = os.environ["T"], os.environ["REPO"]
P, K, D, E = T + "/P", T + "/K", T + "/D", T + "/E"
fails = 0


def check(what, ok, more=""):
    global fails
    print(("ok   " if ok else "FAIL ") + what + (("  (" + str(more) + ")") if not ok and more != "" else ""))
    fails += not ok


class Svc:
    env = {"OSD_RUNTIME_DIR": os.environ["OSD_RUNTIME_DIR"]}


with open(T + "/orig.txt", "w") as f:
    f.write("the original\n")
p = subprocess.Popen([REPO + "/build/osdd"], stderr=open(T + "/osdd.log", "a"))
for _ in range(50):
    if subprocess.run([REPO + "/build/osdctl", "ping"], capture_output=True).returncode == 0:
        break
    time.sleep(0.1)
c = harness.Conn(Svc())


def listing(folder):
    r = c.request(op="list", target=folder, offset=0, count=100, details=True).get("result") or {}
    return r.get("items", [])


def central(folder):
    return [x["name"][1:] for x in listing(folder) if x["name"].startswith("\x01")]


def files(folder):
    return sorted(x for x in os.listdir(folder) if x.endswith(".osdobj"))


def shadow(folder, title=None):
    r = c.request(op="shadow", target=T + "/orig.txt", folder=folder).get("result", "")
    if title and r:
        c.request(op="rename", target=r, name=title)
        c.request(op="flush")
    return r


r = c.request(op="settings_set", target=K, values={"local": True})
c.request(op="flush")
check("K keeps objects as files", r.get("ok"), r)

# a central object moved into K: a file there, its ID and title kept
s1 = shadow(P, "My shadow")
check("a shadow in P: central", s1.startswith("vobj:") and s1 in central(P), (s1, central(P)))
r = c.request(op="vmove", target=s1, folder=K)
made = r.get("result", "")
check("moved into K: an .osdobj file there", r.get("ok") and made.startswith(K + "/") and made.endswith(".osdobj") and os.path.exists(made), r)
check("... named by its title", os.path.basename(made) == "My shadow.osdobj", made)
check("... with the object's own ID", os.path.exists(made) and os.getxattr(made, "user.osd.id").decode() == s1[5:])
check("... gone from P, no longer central", s1 not in central(P) and c.request(op="resolve", target=s1).get("ok") is False, central(P))
it = {x.get("title") or x["name"]: x for x in listing(K)}
check("... in K: the same shadow (its title)", "My shadow" in it, sorted(it))
info = c.request(op="resolve", target=made).get("result") or {}
check("... still a shadow of the original", info.get("class") == "OsdShadow", info)

# a copy into K: a file with a new ID, the original stays central
s2 = shadow(P, "Copied")
r = c.request(op="vmove", target=s2, folder=K, copy=True)
cp = r.get("result", "")
check("copied into K: a file with a new ID", r.get("ok") and cp.endswith(".osdobj") and os.getxattr(cp, "user.osd.id").decode() != s2[5:], r)
check("... the original still central in P", s2 in central(P), central(P))

# moved out of K (a job): central again in P, the same ID, its title kept
sel = c.request(op="select", folder=K, items=[os.path.basename(made)])["result"]
jid = c.request(op="move", selection=sel, dest=P)["result"]
for _ in range(100):
    if c.request(op="job", job=jid).get("result", {}).get("state") == "done":
        break
    time.sleep(0.05)
time.sleep(0.8)
check("moved out of K into P: no file left in P", not files(P), files(P))
check("... central again, by the same ID", s1 in central(P), central(P))
it = {x.get("title") or x["name"]: x for x in listing(P)}
check("... its title kept", "My shadow" in it, sorted(it))

# a central object and a local file with its ID: kept once, the file
s3 = shadow(P, "Twin")
dup = P + "/Twin.osdobj"
with open(dup, "w") as f:
    f.write("[Objectspace Object]\nVersion=1\nClass=OsdShadow\nTarget=%s\n" % (c.request(op="resolve", target=T + "/orig.txt").get("result") or {}).get("id", ""))
os.setxattr(dup, "user.osd.id", s3[5:].encode())
time.sleep(0.5)
lst = listing(P)
ids = [x.get("id") for x in lst]
check("both a central object and a file with its ID: listed once", ids.count(s3[5:]) == 1, [(x["name"], x.get("id")) for x in lst])
check("... the file kept, the central one gone", s3 not in central(P) and c.request(op="resolve", target=s3).get("ok") is False
      and os.path.exists(dup), central(P))

# a folder deleted outside Objectspace: its central objects removed at the scan
sd = shadow(D, "In D")
se = shadow(E, "In E")
c.request(op="flush")
shutil.rmtree(D)
r = c.request(op="scan")
check("a folder deleted outside: its central objects removed at the scan", c.request(op="resolve", target=sd).get("ok") is False
      and "1 central objects of deleted folders removed" in str(r.get("result")), r)
check("... another folder's kept", c.request(op="resolve", target=se).get("ok") is True and se in central(E))

subprocess.run([REPO + "/build/osdctl", "shutdown"], capture_output=True)
p.wait(timeout=10)
log = open(T + "/osdd.log").read()
check("no sanitizer reports", "Sanitizer" not in log and "runtime error" not in log)
print("%d failed" % fails)
sys.exit(1 if fails else 0)
