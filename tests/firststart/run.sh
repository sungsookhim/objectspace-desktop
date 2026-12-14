#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The desktop's first start, step 7 (0.2): Templates in System; and
# Startup (drops make entries or shadows; Start at login). Part
# "new": a new desktop; part "old": a desktop at step 6 with Templates on
# it, which moves into System. Part "restore": the default objects
# moved, trashed and deleted, then put back (restore_defaults). Played by tests/firststart/scenario.py.
cd "$(dirname "$0")/../.."
REPO=$PWD
R=0
for part in new old; do
    T=$(mktemp -d "${TMPDIR:-/tmp}/osd-first-XXXX")
    RT=$(mktemp -d "$XDG_RUNTIME_DIR/osd-first-XXXX")
    mkdir -p "$T/desk" "$T/config" "$T/templates" "$T/home"
    export HOME="$T/home"   # (step 9 shadows the home folder: never the real one)
    [ $part = old ] && printf 'version 6\n' > "$T/config/desktop-made"
    [ $part = old ] && mkdir -p "$T/xdg/data/objectspace/System/Computer/Drives" && echo x > "$T/xdg/data/objectspace/System/Computer/kept.txt"
    export T OSD_CONFIG_DIR="$T/config" OSD_STATE_DIR="$T/state" OSD_RUNTIME_DIR="$RT" OSD_SAVE_DELAY_MS=100
    export XDG_CONFIG_HOME="$T/xdg/config" XDG_DATA_HOME="$T/xdg/data" XDG_DATA_DIRS="$T/share" OSD_TEMPLATES_DIR="$T/templates"
    export OSD_UDISKS_BUS="unix:path=$RT/none"
    "$REPO/build/osdd" 2> "$T/osdd.log" &
    WP=$!
    for i in $(seq 50); do "$REPO/build/osdctl" ping >/dev/null 2>&1 && break; sleep 0.1; done
    python3 tests/firststart/scenario.py $part || R=1
    [ $part = new ] && { python3 tests/firststart/scenario.py startup || R=1; }
    [ $part = new ] && { python3 tests/firststart/scenario.py restore || R=1; }
    "$REPO/build/osdctl" shutdown >/dev/null 2>&1; wait $WP
    [ $R = 0 ] && rm -rf "$T" "$RT" || { echo "kept: $T"; tail -5 "$T/osdd.log"; rm -rf "$RT"; }
done
# (0.12) Objectspace's own programs in My System: osdd started twice on one
# desktop (parts "own", "own2"); the entries are the test's own, in
# OSD_OWN_ENTRIES_DIR (not a build's, which would start the real programs)
T=$(mktemp -d "${TMPDIR:-/tmp}/osd-first-XXXX")
RT=$(mktemp -d "$XDG_RUNTIME_DIR/osd-first-XXXX")
mkdir -p "$T/desk" "$T/config" "$T/templates" "$T/home" "$T/share/applications"
for n in "Text Editor" "Icon Editor" "Scheme Editor"; do
    k=$(echo "$n" | tr -d ' ')
    printf '[Desktop Entry]\nType=Application\nName=%s\nExec=touch %s/started-%s\n' "$n" "$T" "$k" > "$T/share/applications/io.github.sungsookhim.Objectspace.$k.desktop"
done
export HOME="$T/home" T OSD_CONFIG_DIR="$T/config" OSD_STATE_DIR="$T/state" OSD_RUNTIME_DIR="$RT" OSD_SAVE_DELAY_MS=100
export XDG_CONFIG_HOME="$T/xdg/config" XDG_DATA_HOME="$T/xdg/data" XDG_DATA_DIRS="$T/share" OSD_TEMPLATES_DIR="$T/templates"
export OSD_UDISKS_BUS="unix:path=$RT/none" OSD_OWN_ENTRIES_DIR="$T/share/applications"
O=0
for part in own own2; do
    "$REPO/build/osdd" 2>> "$T/osdd.log" &
    WP=$!
    for i in $(seq 50); do "$REPO/build/osdctl" ping >/dev/null 2>&1 && break; sleep 0.1; done
    python3 tests/firststart/scenario.py $part || O=1
    "$REPO/build/osdctl" shutdown >/dev/null 2>&1; wait $WP
done
[ $O = 0 ] && rm -rf "$T" "$RT" || { R=1; echo "kept: $T"; tail -5 "$T/osdd.log"; rm -rf "$RT"; }
exit $R
