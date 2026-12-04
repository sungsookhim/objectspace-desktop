#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The Shredder (0.10 step 4), headless, on the desktop (the self-test
# "shredder" in gui/shell/selftest.c): made there by the first start;
# a.txt, the folder sub and a shadow of Projects dropped on it: asked
# once, Delete: gone for good (not in the Trash Can), Projects kept;
# Cancel keeps b.txt; Before shredding off: b.txt gone unasked; a mixed
# drop (c.txt, ro.txt read-only): ro.txt named and kept; My System's
# shadow dragged over it: refused.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-shredder-XXXX")
echo "40 quit" > "$S/script"
PRE='cd "$T/desk" && echo a > a.txt && echo b > b.txt && echo c > c.txt && echo r > ro.txt && chmod 444 ro.txt && mkdir sub && echo i > sub/inner.txt && "'"$PWD"'/build/osdctl" shadow "$T/desk/Projects" "$T/desk" > /dev/null'
PRE="$PRE" DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER= OSD_SHELL_SELFTEST=shredder OSD_SELFTEST_TRASH=\$T/xdg/data/Trash" \
    SECS=44 tests/comp/run.sh "$S/script" "sleep 41" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
grep "selftest: shredder" "$T/shell.log" > "$S/st.txt"
cat "$S/st.txt"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
has() { grep -qF "$1" "$S/st.txt"; }
check "the Shredder is on the desktop (the first start's)" "has 'on the desktop 1, its icon found 1'"
check "a drop asks once, naming them" "has 'asked once: \"Delete these 3 objects'"
check "Delete: the file, the folder and the shadow gone; Projects kept; nothing in the Trash Can" \
      "has 'Delete: a.txt on disk 0, sub 0, the shadow shown 0, Projects itself 1; in the Trash Can 0'"
check "Cancel keeps it" "has 'Cancel: b.txt on disk 1'"
check "Before shredding off: no question, gone" "has 'Before shredding off: asked 0, b.txt on disk 0'"
check "a mixed drop: asked about the rest, the read-only one named" "has 'asked about c.txt 1, names ro.txt as read-only 1'"
check "... the rest gone, the refused kept" "has 'c.txt on disk 0, ro.txt 1'"
check "My System dragged over it: refused" "has 'My System dragged over it: refused 1, dropped anyway: taken 0, asked 0'"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$T/shell.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
