#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Undo for jobs (0.8 step 5): osdd in a folder of its own; each kind of
# job done and undone, two in turn, one whose objects changed since, a
# name clash's renamed item back under its old name, the history kept
# across a restart and held to 20 (tests/undo/scenario.py).
cd "$(dirname "$0")/../.."
REPO=$PWD
T=$(mktemp -d "${TMPDIR:-/tmp}/osd-undo-XXXX")
RT=$(mktemp -d "$XDG_RUNTIME_DIR/osd-undo-XXXX")
mkdir -p "$T/A" "$T/B" "$T/C"
export T REPO OSD_CONFIG_DIR="$T/config" OSD_STATE_DIR="$T/state" OSD_RUNTIME_DIR="$RT" OSD_SAVE_DELAY_MS=100
export XDG_CONFIG_HOME="$T/xdg/config" XDG_DATA_HOME="$T/xdg/data" OSD_TEMPLATES_DIR="$T/templates"
export OSD_UDISKS_BUS="unix:path=$RT/none"
python3 tests/undo/scenario.py
R=$?
"$REPO/build/osdctl" shutdown >/dev/null 2>&1
sleep 0.3
[ $R = 0 ] && rm -rf "$T" "$RT" || { echo "kept: $T"; tail -5 "$T/osdd.log"; rm -rf "$RT"; }
exit $R
