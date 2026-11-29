#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Disk full and quota (0.8 step 6): osdd with a small tmpfs (2 MB) of its
# own, mounted in a user namespace (unshare: no root needed; skipped where
# the system allows none). A copy that will not fit, told before; one that
# fills it: paused, Skip, Retry after room is made, Cancel, never a
# half-written file left (tests/full/scenario.py).
cd "$(dirname "$0")/../.."
REPO=$PWD
if ! unshare -rm true 2>/dev/null; then echo "skipped: no user namespaces here (unshare -rm)"; exit 0; fi
T=$(mktemp -d "${TMPDIR:-/tmp}/osd-full-XXXX")
RT=$(mktemp -d "$XDG_RUNTIME_DIR/osd-full-XXXX")
mkdir -p "$T/A" "$T/small"
export T REPO OSD_CONFIG_DIR="$T/config" OSD_STATE_DIR="$T/state" OSD_RUNTIME_DIR="$RT" OSD_SAVE_DELAY_MS=100
export XDG_CONFIG_HOME="$T/xdg/config" XDG_DATA_HOME="$T/xdg/data" OSD_TEMPLATES_DIR="$T/templates"
export OSD_UDISKS_BUS="unix:path=$RT/none"
unshare -rm sh -c 'mount -t tmpfs -o size=2m tmpfs "$T/small" && python3 tests/full/scenario.py; R=$?; "$REPO/build/osdctl" shutdown >/dev/null 2>&1; sleep 0.3; exit $R'
R=$?
[ $R = 0 ] && rm -rf "$T" "$RT" || { echo "kept: $T"; tail -5 "$T/osdd.log"; rm -rf "$RT"; }
exit $R
