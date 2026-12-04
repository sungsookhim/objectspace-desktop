#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The look's step 6 (0.9), headless, in Classic and in Modern: TheBar on
# the grid (32 high); the rubber band on the desktop (the selection
# colour, translucent, a solid edge); a menu's source (Projects, its menu
# open) outlined the same way; the jobs' progress window (the desktop's
# self-test "progress": a job 2 s old gets one); (0.10 step 2) in Modern,
# Find's icon (flat on the bar) under the pointer: a button's box, the
# window list's icon none. The shots are kept with
# KEEP_SHOTS=DIR.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-look-XXXX")
W="$PWD/build/osdctl"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
for scheme in classic modern; do
    cat > "$S/script" <<EOS
3.1 move 178 785
3.4 shot $S/$scheme-hover.png
3.5 move 700 600
4 shot $S/$scheme-bar.png
4.2 down 300 480
4.5 move 400 560
4.8 move 460 600
5.1 shot $S/$scheme-band.png
5.3 up 460 600
5.8 click 54 30 right
6.4 shot $S/$scheme-menu.png
6.6 key Escape
8.5 move 700 600
9 shot $S/$scheme-progress.png
10 quit
EOS
    PRE="mkdir -p \"\$T/desk/Projects\" \"\$T/desk/Reports\"; echo a > \"\$T/desk/Projects/plan.txt\"
         if [ $scheme = modern ]; then
             a=\$('$W' setup | python3 -c 'import json,sys; print(json.load(sys.stdin)[\"result\"][\"objects\"][\"OsdSchemePalette\"][\"address\"])')
             '$W' settings_set \"\$a\" scheme=Modern > /dev/null
         fi" \
    DESKENV="OSD_THEBAR=1 OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER= TZ=UTC OSD_SHELL_SELFTEST=progress OSD_PROGRESS_HOLD=8" SECS=12 \
        tests/comp/run.sh "$S/script" "sleep 30" > "$S/$scheme.txt" 2>&1
    T=$(sed -n 's/^T=//p' "$S/$scheme.txt")
    [ -n "$T" ] && rm -rf "$T"
done
# measures: TheBar's height (from the bottom, the bar's face to the
# desktop's teal); pixels of the band's fill (the selection colour at 18%
# over the desktop) and of the selection colour round Projects; the
# progress window's bar (the selection's or title bar's colour, in the
# window centred on the screen)
measure() { python3 -c "
from PIL import Image
im = Image.open('$S/$1-bar.png').convert('RGB')
y = next(y for y in range(799, 600, -1) if im.getpixel((640, y)) == (0, 128, 128))
sel = (0, 0, 128) if '$1' == 'classic' else (0x3d, 0x6f, 0xb4)
fill = tuple(round(0.82 * d + 0.18 * s) for d, s in zip((0, 128, 128), sel))
near = lambda p, c, t=3: max(abs(a - b) for a, b in zip(p, c)) <= t
band = Image.open('$S/$1-band.png').convert('RGB')
nb = sum(1 for p in band.crop((300, 480, 460, 600)).get_flattened_data() if near(p, fill))
menu = Image.open('$S/$1-menu.png').convert('RGB')
nm = sum(1 for p in menu.crop((0, 0, 110, 110)).get_flattened_data() if near(p, sel, 6))
pr = Image.open('$S/$1-progress.png').convert('RGB'); bar = Image.open('$S/$1-bar.png').convert('RGB')
bc = sel if '$1' == 'classic' else (0x3d, 0x5a, 0x80)
npr = sum(1 for p in pr.crop((420, 270, 860, 305)).get_flattened_data() if near(p, bc))   # (the window's bar, centred)
print(799 - y, nb, nm, npr)"; }
changed() { python3 -c "
from PIL import Image
a = Image.open('$1').convert('RGB'); b = Image.open('$2').convert('RGB')
print(sum(1 for x in range($3, $4) for y in range(770, 800) if a.getpixel((x, y)) != b.getpixel((x, y))))"; }
check "modern: Find's icon under the pointer: a box round it" "[ \$(changed '$S/modern-bar.png' '$S/modern-hover.png' 162 194) -gt 40 ]"
check "... the window list's without" "[ \$(changed '$S/modern-bar.png' '$S/modern-hover.png' 100 128) -eq 0 ]"
for scheme in classic modern; do
    set -- $(measure $scheme)
    echo "  $scheme: TheBar $1 high; band $2 pixels; menu source $3; the progress window's bar $4"
    check "$scheme: TheBar on the grid (32 high)" "[ '$1' = 32 ]"
    check "$scheme: the rubber band: the selection colour, translucent" "[ '$2' -gt 12000 ]"
    check "$scheme: a menu's source outlined in the selection colour" "[ '$3' -gt 60 ]"
    check "$scheme: the progress window shown (a job 2 s old)" "[ '$4' -gt 1500 ]"
done
[ -n "$KEEP_SHOTS" ] && cp "$S"/*.png "$KEEP_SHOTS"/ ; rm -rf "$S"
echo "$fails failed"
[ $fails = 0 ]
