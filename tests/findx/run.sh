#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Find in titles, classes and settings, with an index (0.8 step 8): osdd
# with a home folder of its own (indexed, a pass every 2 s); found by
# name, title, class and setting from the index; a file made after it was
# built found; one removed gone; the same without the index (a walk)
# (tests/findx/scenario.py).
cd "$(dirname "$0")/../.."
REPO=$PWD
T=$(mktemp -d "${TMPDIR:-/tmp}/osd-findx-XXXX")
RT=$(mktemp -d "$XDG_RUNTIME_DIR/osd-findx-XXXX")
mkdir -p "$T/home/notes" "$T/home/Desktop" "$T/home/deep/er"
export T REPO HOME="$T/home" OSD_CONFIG_DIR="$T/config" OSD_STATE_DIR="$T/state" OSD_RUNTIME_DIR="$RT" OSD_SAVE_DELAY_MS=100
export XDG_CONFIG_HOME="$T/xdg/config" XDG_DATA_HOME="$T/xdg/data" OSD_TEMPLATES_DIR="$T/templates" OSD_FIND_INDEX_SECS=2 OSD_FIND_INDEX_DELAY=0
export OSD_UDISKS_BUS="unix:path=$RT/none"
python3 tests/findx/scenario.py
R=$?
"$REPO/build/osdctl" shutdown >/dev/null 2>&1
sleep 0.3
[ $R = 0 ] && rm -rf "$T" "$RT" || { echo "kept: $T"; tail -5 "$T/osdd.log"; rm -rf "$RT"; }
exit $R
