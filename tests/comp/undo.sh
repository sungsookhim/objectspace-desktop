#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Undo (0.8 step 5), headless: notes.txt on the desktop renamed memo.txt
# (F2), then Ctrl+Z on the desktop: notes.txt again.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-undo-XXXX")
typed() { echo "$1" | sed 's/./& /g' | awk -v t="$2" '{ for (i = 1; i <= NF; i++) { k = $i == "." ? "period" : $i; printf "%.1f key %s\n", t + i * 0.1, k } }'; }
{
    echo "3 click 124 40"
    echo "3.5 key F2"
    echo "3.8 key ctrl+a"
    typed memo.txt 3.8
    echo "5 key Return"
    echo "7 key ctrl+z"
    echo "10 quit"
} > "$S/script"
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=13 tests/comp/run.sh "$S/script" \
    "sleep 6.5; ls \"\$T/desk\" > \"\$T/after-rename.txt\"; sleep 2.5; ls \"\$T/desk\" > \"\$T/after-undo.txt\"; sleep 4" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
check "renamed: memo.txt" "grep -qx memo.txt '$T/after-rename.txt' && ! grep -qx notes.txt '$T/after-rename.txt'"
check "Ctrl+Z on the desktop: notes.txt again" "grep -qx notes.txt '$T/after-undo.txt' && ! grep -qx memo.txt '$T/after-undo.txt'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
