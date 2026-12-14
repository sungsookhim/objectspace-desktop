#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The font preview (0.12 step 5), headless: Objectspace's fonts plug-in
# (plugins/preview/osd-fonts.c). A TrueType font chosen in the Column view:
# its page in the details (white, with its lines of letters), no play mark
# on it and no bar beneath (one still page); clicked: nothing changes; an
# OpenType one too (where the machine has one); a file that is no font: no
# page (its icon), "Not shown" in the bar's place; the Gallery view: the
# whole page. The shots are kept with KEEP_SHOTS=DIR.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-pvfonts-XXXX")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# pixels of a colour (near) in an area
count() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
r, g, b = $6
print(sum(1 for x in range($2, $4, 2) for y in range($3, $5, 2) if all(abs(a - c) < 40 for a, c in zip(im.getpixel((x, y)), (r, g, b)))))"; }
same() { python3 -c "
from PIL import Image, ImageChops
a = Image.open('$1').convert('RGB').crop((550, 165, 950, 600)); b = Image.open('$2').convert('RGB').crop((550, 165, 950, 600))
d = ImageChops.difference(a, b).getbbox()
import sys
if d: sys.stderr.write('differs in %s (from 550,165)\\n' % (d,))
print(0 if d else 1)"; }
# the page's grey rule under the font's name: the longest run of its grey in
# a row of the area (any grey: a page scaled to a small window has it
# lighter; the pane itself is white: white says nothing)
rule() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
best = 0
for y in range($3, $5):
    run = 0
    for x in range($2, $4):
        p = im.getpixel((x, y))
        run = run + 1 if 130 < p[0] < 246 and abs(p[0] - p[1]) < 6 and abs(p[1] - p[2]) < 6 else 0
        best = max(best, run)
print(best)"; }
font() { fc-list : file 2>/dev/null | grep -m1 -i "\\.$1: *\$" | sed 's/: *$//'; }
TTF=$(font ttf); OTF=$(font otf)
[ -n "$TTF" ] || { echo "skip: no TrueType font on this machine"; exit 0; }
# Projects opens at 320,106 (640x480); its list 325..545 from y 160, a row
# every 20: a.ttf 170, b.otf 190, broken.ttf 210; the details from x 545.
BLACK='(0, 0, 0)'
cat > "$S/one.script" <<EOS
3 dclick 54 30
5 key ctrl+4
6 click 420 170
6.3 move 1000 700
8 shot $S/ttf.png
8.2 click 750 220
8.5 move 1000 700
9.2 shot $S/clicked.png
9.4 click 420 190
9.7 move 1000 700
11 shot $S/otf.png
11.2 click 420 210
11.5 move 1000 700
12.7 shot $S/broken.png
12.9 windows
13 click 420 170
13.3 key ctrl+5
14.6 shot $S/gallery.png
14.8 windows
15 quit
EOS
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER= OSD_PREVIEW_DIRS=$PWD/build/preview OSD_PREVIEW_AUDIO=none" \
PRE="mkdir -p \"\$T/desk/Projects\"; cp '$TTF' \"\$T/desk/Projects/a.ttf\"
     if [ -n '$OTF' ]; then cp '$OTF' \"\$T/desk/Projects/b.otf\"; else cp '$TTF' \"\$T/desk/Projects/b.otf\"; fi
     head -c 3000 /dev/urandom > \"\$T/desk/Projects/broken.ttf\"" \
SECS=17 tests/comp/run.sh "$S/one.script" "sleep 30" > "$S/one.out" 2>&1
T=$(sed -n 's/^T=//p' "$S/one.out")
cp "$T/shell.log" "$S/one.log" 2>/dev/null
[ -n "$T" ] && rm -rf "$T"
check "a TrueType font chosen: its page in the details (the rule under its name)" "[ \$(rule '$S/ttf.png' 550 165 950 440) -gt 250 ]"
check "... with its lines of letters (black)" "[ \$(count '$S/ttf.png' 550 165 950 440 '$BLACK') -gt 300 ]"
check "... clicked: nothing plays, nothing changes" "[ \$(same '$S/ttf.png' '$S/clicked.png') = 1 ]"
check "an OpenType font: its page" "[ \$(rule '$S/otf.png' 550 165 950 440) -gt 250 ] && [ \$(count '$S/otf.png' 550 165 950 440 '$BLACK') -gt 300 ]"
check "not a font: no page" "[ \$(rule '$S/broken.png' 550 165 950 440) -lt 40 ]"
check "... said (the shell's log)" "grep -q 'preview of .*broken.ttf' '$S/one.log'"
check "... the shell unharmed: its window there, then the Gallery view" "grep -q \"window 'Projects - Column View'\" '$S/one.out' && grep -q \"window 'Projects - Gallery View'\" '$S/one.out'"
check "the Gallery view: the whole page" "[ \$(rule '$S/gallery.png' 330 135 950 420) -gt 200 ]"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$S/one.log'"
[ -n "$KEEP_SHOTS" ] && mkdir -p "$KEEP_SHOTS" && cp "$S"/*.png "$KEEP_SHOTS"/
echo "$fails failed ($S)"
[ $fails = 0 ]
