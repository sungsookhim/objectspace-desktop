# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""Find with an index (run by run.sh): HOME is $T/home, indexed."""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import harness  # noqa: E402

T, REPO, H = os.environ["T"], os.environ["REPO"], os.environ["HOME"]
fails = 0


def check(what, ok, more=""):
    global fails
    print(("ok   " if ok else "FAIL ") + what + (("  (" + str(more) + ")") if not ok and more != "" else ""))
    fails += not ok


class Svc:
    env = {"OSD_RUNTIME_DIR": os.environ["OSD_RUNTIME_DIR"]}


def write(p, text="x\n"):
    with open(p, "w") as f:
        f.write(text)


write(H + "/report.txt")
write(H + "/deep/er/buried.txt")
write(H + "/calc.desktop", "[Desktop Entry]\nType=Application\nName=Calculator\nExec=true\n")
write(H + "/.hidden.txt")

p = subprocess.Popen([REPO + "/build/osdd"], stderr=open(T + "/osdd.log", "a"))
for _ in range(50):
    if subprocess.run([REPO + "/build/osdctl", "ping"], capture_output=True).returncode == 0:
        break
    time.sleep(0.1)
c = harness.Conn(Svc())
c.request(op="subscribe", objects=[], folders=[], jobs=False)


def status():
    return str(c.request(op="find_index", act="status").get("result"))


def ready():
    for _ in range(100):
        s = status()
        if "roots=" + H in s and "building" not in s:
            return s
        time.sleep(0.1)
    return status()


def find(name="", folder=H, sub=True, **more):
    r = c.request(op="find", folder=folder, name=name, subfolders=sub, kind=more.pop("kind", "any"), limit=1000, **more)
    fid = (r.get("result") or {}).get("find")
    items, indexed = [], None
    for m in c.events(10, until=lambda m: m.get("event") == "found" and m.get("sub") == fid and m.get("done")):
        if m.get("event") == "found" and m.get("sub") == fid:
            items += m.get("items", [])
            if m.get("done"):
                indexed = m.get("indexed")
    return items, indexed


def names(items):
    return sorted(x.get("title") or os.path.basename(x["path"]) for x in items)


def refreshed():
    c.request(op="find_index", act="refresh")
    time.sleep(1.5)
    return ready()


check("the home folder indexed (its first pass done)", "building" not in ready(), status())
items, ix = find("report")
check("by name, from the index (no walk)", ix is True and [os.path.basename(x["path"]) for x in items] == ["report.txt"], (ix, items))
items, ix = find("buried")
check("... in a subfolder deep down", [x["path"] for x in items] == [H + "/deep/er/buried.txt"], items)
items, ix = find(".hidden")
check("a hidden name: found by a walk (not indexed)", ix is False and len(items) == 1, (ix, items))

# a title (an object's own): set, then found by it
r = c.request(op="settings_set", target=H + "/report.txt", values={"title": "Quarterly figures"})
c.request(op="flush")
time.sleep(2.5)
items, ix = find("quarterly")
check("by its title (set in Objectspace), from the index", ix is True and [x["path"] for x in items] == [H + "/report.txt"]
      and items[0].get("title") == "Quarterly figures", (ix, items))
items, ix = find("Calculator")
check("a program by its title (its Name)", [os.path.basename(x["path"]) for x in items] == ["calc.desktop"], items)

# a kind (a class): programs; shadows (central, on the desktop)
items, ix = find("", **{"class": "OsdProgram"})
check("by class: programs", "calc.desktop" in [os.path.basename(x["path"]) for x in items], names(items))
sh = c.request(op="shadow", target=H + "/report.txt", folder=H + "/Desktop").get("result", "")
items, ix = find("", **{"class": "OsdShadow"})
check("by class: a shadow (central, on the desktop), titled as its original", len(items) == 1 and items[0]["type"] == "object"
      and items[0]["path"].endswith("\x01" + sh) and items[0]["path"].startswith(H + "/Desktop/"), items)

# a setting (by its name, or its label), with a value
c.request(op="settings_set", target=H + "/notes", values={"icon_layout": "grid"})
c.request(op="flush")
time.sleep(2.5)
items, ix = find("", setting="icon_layout", value="grid")
check("by a setting and its value: the folder in a grid", [x["path"] for x in items] == [H + "/notes"], items)
items, ix = find("", setting="Layout", value="grid")
check("... asked by its label (Layout)", [x["path"] for x in items] == [H + "/notes"], items)
items, ix = find("", setting="icon_layout", value="free")
check("... another value: none", items == [], items)

# kept up to date: a file made after the index was built; one removed
write(H + "/deep/later.txt")
refreshed()
items, ix = find("later")
check("a file made after the index was built: found from it", ix is True and len(items) == 1, (ix, items))
os.remove(H + "/deep/er/buried.txt")
os.rmdir(H + "/deep/er")
refreshed()
items, ix = find("buried")
check("one removed (its folder too): gone from it", items == [], items)

# without the index: the same, by a walk
items, ix = find("quarterly", index=False)
check("the index not used: found by a walk all the same", ix is False and [x["path"] for x in items] == [H + "/report.txt"], (ix, items))
items, ix = find("", index=False, setting="icon_layout", value="grid")
check("... a setting too", [x["path"] for x in items] == [H + "/notes"], items)
items, ix = find("report", folder=T, sub=True)
check("a folder outside the index: a walk", ix is False and any(x["path"] == H + "/report.txt" for x in items), (ix, items))

subprocess.run([REPO + "/build/osdctl", "shutdown"], capture_output=True)
p.wait(timeout=10)
log = open(T + "/osdd.log").read()
check("no sanitizer reports", "Sanitizer" not in log and "runtime error" not in log)
print("%d failed" % fails)
sys.exit(1 if fails else 0)
