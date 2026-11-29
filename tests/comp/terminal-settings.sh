#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The Terminal object's settings (0.8 step 9), headless: its background,
# text and one of the 16 colours (red, 1, made green), and its size at
# start (40 x 10) taken by a new terminal; changed while it is open (the
# background, colour 1 made blue): followed at once.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-termset-XXXX")
TERM_BIN="$PWD/build/osd-terminal-asan"
cat > "$S/prog.sh" <<EOS
stty size > "$S/size.txt"
printf '\033[31mRRRRRR\033[0m TT\n'
sleep 30
EOS
cat > "$S/script" <<EOS
3.5 shot $S/before.png
6 shot $S/after.png
6.5 quit
EOS
PRE="python3 tests/comp/term_set.py --first \"\$T/desk\" background=#203040 text=#ffff00 color1=#00ff00 columns=40 rows=10" \
NODESK=1 SECS=10 tests/comp/run.sh "$S/script" \
    "'$TERM_BIN' -- sh '$S/prog.sh' 2>> '$S/term.log' & sleep 4.2; python3 tests/comp/term_set.py background=#400000 color1=#0000ff; sleep 4" > "$S/out.txt" 2>&1
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# the most common colour of a region, and whether a colour is in it
common() { python3 -c "
from PIL import Image
from collections import Counter
im = Image.open('$1').convert('RGB')
print(*Counter(im.getpixel((x, y)) for x in range($2, $4) for y in range($3, $5)).most_common(1)[0][0])"; }
has() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
exit(0 if any((lambda p: $6)(im.getpixel((x, y))) for x in range($2, $4) for y in range($3, $5)) else 1)"; }
check "its size at start, the Terminal object's (10 40)" "[ \"\$(cat '$S/size.txt' 2>/dev/null)\" = '10 40' ]"
# (the window, 40 x 10, opens in the middle: its text at 453,213 and on)
check "its background, the object's (#203040)" "[ \"\$(common '$S/before.png' 500 300 700 400)\" = '32 48 64' ]"
check "colour 1 (red) the object's (green)" "has '$S/before.png' 453 213 510 231 'p[1] > 180 and p[0] < 90 and p[2] < 120'"
check "its text colour, the object's (yellow)" "has '$S/before.png' 514 213 540 231 'p[0] > 180 and p[1] > 180 and p[2] < 90'"
check "changed while open: the new background at once" "[ \"\$(common '$S/after.png' 500 300 700 400)\" = '64 0 0' ]"
check "... and colour 1 (blue)" "has '$S/after.png' 453 213 510 231 'p[2] > 180 and p[0] < 120 and p[1] < 90'"
echo "$fails failed ($S)"
[ $fails = 0 ]
