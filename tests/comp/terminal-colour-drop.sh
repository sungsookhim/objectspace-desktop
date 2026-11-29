#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# A Colour Palette sample dropped on Objectspace Terminal (0.8, the
# owner's), headless: red (dragged with button 2) its background, kept in
# the Terminal object (every terminal follows); then cyan, in its place.
cd "$(dirname "$0")/../.."
REPO=$PWD
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-tdrop-XXXX")
W="$REPO/build/osdctl"
TB="$REPO/build/osd-terminal-asan"
# The palette (its shadow at 538,40) opens at 412,164; the terminal (30 x 4)
# opens after it, over it, at 495,228 (its text area 502,256 to 770,345).
# The palette moved down and left (300, 300) by its title bar first, as a
# press on a sample brings it forward: red then at 146,555, cyan 146,595.
cat > "$S/script" <<EOS
10.5 dclick 538 40
12.8 down 618 179
12.9 move 500 300
13 move 318 479
13.1 up 318 479
13.3 shot $S/before.png
13.5 down 146 555 right
13.7 move 550 300
13.9 move 640 320
14.2 up 640 320 right
14.6 move 700 700
15 shot $S/dropped.png
16 down 146 595 right
16.2 move 550 300
16.4 move 640 320
16.7 up 640 320 right
17.2 move 700 700
17.5 shot $S/again.png
19.5 quit
EOS
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=22 tests/comp/run.sh "$S/script" \
    "sleep 7; python3 tests/comp/term_set.py columns=30 rows=4; cp=\$('$W' setup | python3 -c \"import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdColorPalette']['address'])\"); '$W' shadow \"\$cp\" \"\$T/desk\" > /dev/null 2>&1; sleep 5; '$TB' -- sh -c 'printf \"TTTTTTTT\"; sleep 30' 2>> \"\$T/term.log\" & sleep 6; '$W' setup > \"\$T/setup.json\"; sleep 3" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
common() { python3 -c "
from PIL import Image
from collections import Counter
im = Image.open('$1').convert('RGB')
print(*Counter(im.getpixel((x, y)) for x in range($2, $4) for y in range($3, $5)).most_common(1)[0][0])"; }
has() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
exit(0 if any((lambda p: $6)(im.getpixel((x, y))) for x in range($2, $4) for y in range($3, $5)) else 1)"; }
setting() { python3 -c "import json; print(json.load(open('$T/setup.json'))['result']['objects']['OsdTerminal']['settings'].get('$1', ''))"; }
check "red dropped: the terminal's background" "[ \"\$(common '$S/dropped.png' 600 300 760 340)\" = '255 0 0' ]"
check "... kept in the Terminal object" "[ \"\$(setting background)\" = '#00ffff' ] || [ \"\$(setting background)\" = '#ff0000' ]"
check "then cyan: in its place" "[ \"\$(common '$S/again.png' 600 300 760 340)\" = '0 255 255' ] && [ \"\$(setting background)\" = '#00ffff' ]"
echo "$fails failed (screenshots: $S, logs: $T)"
[ $fails = 0 ]
