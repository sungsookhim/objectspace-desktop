#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The Scheme Editor's preview parts and contrast (0.11 step 4), headless,
# in the Objectspace session. A first run tells where the preview's parts
# are drawn (OSD_DEBUG_SCHEMEEDIT); a second clicks them: the active
# title bar, the selected row, the desktop's icon title, TheBar's processor
# meter, each chosen. Then the next part (Selected text) changed to a
# colour near the selection: a strong contrast warning (logged; red marks
# drawn in the list and the status line); Ctrl+Z: gone.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-schparts-XXXX")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
ENV="OSD_NO_LAUNCHER=1 OSD_WALLPAPER= GSETTINGS_BACKEND=keyfile OSD_SESSION=1"
START="sleep 4; OSD_DEBUG_SCHEMEEDIT=1 '$PWD/build/osd-schemeedit-asan' --scheme Classic --select face 2> \"\$T/se.log\""
printf '7 windows\n7.5 quit\n' > "$S/script1"
DESKENV="$ENV" SECS=10 tests/comp/run.sh "$S/script1" "$START" > "$S/out1.txt" 2>&1
T1=$(sed -n 's/^T=//p' "$S/out1.txt")
geo=$(sed -n "s/.*window 'Classic (copy) - Scheme Editor' .* [0-9]*x[0-9]*+\([0-9]*\)+\([0-9]*\).*/\1 \2/p" "$S/out1.txt" | head -1)
# a part's place on the screen: its rectangle's middle (FRAC across: 0..1), the window's place added
at() { python3 - "$T1/se.log" "$geo" "$1" "${2:-0.5}" << 'PY'
import sys
log, geo, key, frac = sys.argv[1], sys.argv[2].split(), sys.argv[3], float(sys.argv[4])
best = None
for l in open(log):
    p = l.split()
    if len(p) == 7 and p[1] == 'part' and p[2] == key:
        x, y, w, h = map(float, p[3:])
        if best is None or w * h > best[2] * best[3]: best = (x, y, w, h)
x, y, w, h = best
print('%d %d' % (int(geo[0]) + x + w * frac, int(geo[1]) + y + h / 2))
PY
}
cat > "$S/script2" <<EOS
7 click $(at title_active 0.1)
7.5 click $(at selection 0.35)
8 click $(at desktop_title)
8.5 click $(at meter_cpu)
9 click $(at selection 0.35)
9.4 key Down
9.8 key Return
10.4 key Tab
10.6 key Tab
10.8 key 2
10.9 key a
11 key 2
11.1 key a
11.2 key 9
11.3 key 0
11.6 key Return
12.4 shot $S/warned.png
12.8 key ctrl+z
13.4 shot $S/clear.png
13.6 windows
14 quit
EOS
DESKENV="$ENV" SECS=17 tests/comp/run.sh "$S/script2" "$START" > "$S/out2.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out2.txt")
grep "chosen\|warnings" "$T/se.log"
chosen() { grep "schemeedit: chosen" "$T/se.log" | sed -n "${1}p" | grep -q "chosen $2\$"; }
# (--select chooses quietly: the clicks' are the first lines; the selected row's left part: its right is under the open menu)
check "the parts told (a first run)" "[ -n '$geo' ] && grep -q 'part title_active' '$T1/se.log'"
check "a click on the active title bar: Active title bar" "chosen 1 title_active"
check "a click on the selected row: Selection" "chosen 2 selection"
check "a click on the desktop's icon title: its colour" "chosen 3 desktop_title"
check "a click on TheBar's processor meter: its colour" "chosen 4 meter_cpu"
check "Down from Selection: Selected text" "chosen 6 selection_text"
check "Selected text near the selection: a strong warning" "grep 'warnings:' '$T/se.log' | sed -n 1p | grep -q 'selection_text/selection [0-9.]*!'"
check "Ctrl+Z: the warning gone (Classic's own left)" "grep 'warnings:' '$T/se.log' | sed -n 2p | grep -v -q 'selection_text'"
reds() { python3 -W ignore -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
print(sum(1 for p in im.getdata() if abs(p[0] - 217) < 6 and p[1] < 40 and p[2] < 40))"; }
rw=$(reds "$S/warned.png"); rc=$(reds "$S/clear.png")
echo "red marks' pixels: warned $rw, after undo $rc"
check "red marks drawn (the two parts and the status line), gone after undo" "[ '$rw' -gt 60 ] && [ '$rc' -lt 10 ]"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error|LeakSanitizer' '$T/se.log' '$T/comp.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
