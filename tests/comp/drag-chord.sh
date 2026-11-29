#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# A drag's button let go at the drop (the drop takes its release) is not
# held after it (the owner's, 0.8: Edit title on left+right; after a drag
# from Templates every click on an icon began a rename). Headless:
# mouse.conf's edit_title = button1+button2; notes.txt dragged (right
# button) into Projects, then clicked (left) and "zz" typed with Return:
# no rename (notes.txt still its name).
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-dchord-XXXX")
cat > "$S/script" <<EOS
2.5 dclick 54 30
4.1 down 148 40 right
4.3 move 200 100 right
4.5 move 400 200 right
4.7 move 500 300 right
5 up 500 300 right
6.5 click 500 300
7 key z
7.1 key z
7.3 key Return
9 quit
EOS
PRE="mkdir -p \"\$T/config\"; printf 'edit_title = button1+button2\n' > \"\$T/config/mouse.conf\"" \
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=12 tests/comp/run.sh "$S/script" \
    "sleep 8.5; ls \"\$T/desk/Projects\" > \"\$T/after.txt\"; sleep 3" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
check "dragged into Projects" "grep -q notes '$T/after.txt'"
check "then a left click on it: selected, not renamed (no button held after the drop)" "grep -qx notes.txt '$T/after.txt'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
