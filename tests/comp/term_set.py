# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""The Terminal object's settings set (tests/comp/terminal-settings.sh):
term_set.py [--first DESKTOP] key=value ..."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
import harness  # noqa: E402


class Svc:
    env = {"OSD_RUNTIME_DIR": os.environ["OSD_RUNTIME_DIR"]}


c = harness.Conn(Svc())
args = sys.argv[1:]
if args and args[0] == "--first":
    c.request(op="first_start", desktop=args[1])
    args = args[2:]
objs = (c.request(op="setup").get("result") or {}).get("objects") or {}
addr = (objs.get("OsdTerminal") or {}).get("address")
if not addr:
    sys.exit("no Terminal object")
r = c.request(op="settings_set", target=addr, values=dict(a.split("=", 1) for a in args))
c.request(op="flush")
sys.exit(0 if r.get("ok") else "settings_set: %s" % r)
