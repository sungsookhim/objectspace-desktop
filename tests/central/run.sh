#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Central objects tidied (0.8 step 7): a central object moved (and copied)
# into a folder that keeps objects as files becomes an .osdobj file there,
# and central again when moved out; a central object and a local file with
# its ID: kept once, the file; central objects of a folder deleted outside
# Objectspace: removed at the next scan (tests/central/scenario.py).
cd "$(dirname "$0")/../.."
REPO=$PWD
T=$(mktemp -d "${TMPDIR:-/tmp}/osd-central-XXXX")
RT=$(mktemp -d "$XDG_RUNTIME_DIR/osd-central-XXXX")
mkdir -p "$T/P" "$T/K" "$T/D" "$T/E"
export T REPO OSD_CONFIG_DIR="$T/config" OSD_STATE_DIR="$T/state" OSD_RUNTIME_DIR="$RT" OSD_SAVE_DELAY_MS=100
export XDG_CONFIG_HOME="$T/xdg/config" XDG_DATA_HOME="$T/xdg/data" OSD_TEMPLATES_DIR="$T/templates"
export OSD_UDISKS_BUS="unix:path=$RT/none"
python3 tests/central/scenario.py
R=$?
"$REPO/build/osdctl" shutdown >/dev/null 2>&1
sleep 0.3
[ $R = 0 ] && rm -rf "$T" "$RT" || { echo "kept: $T"; tail -5 "$T/osdd.log"; rm -rf "$RT"; }
exit $R
