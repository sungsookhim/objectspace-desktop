#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The Icon Editor (0.9 step 8), headless. A package: opened (osd-iconedit
# FILE), a pixel drawn at 32 in the palette's red, 24 made from 256 (Make
# from another..., Enter: the largest), saved (Ctrl+S): read back, the
# pixel there, 24 in it. An object's icon: Edit... on notes.txt's Icon page
# opens the editor on it; the 64 and 128 sizes' backgrounds filled red,
# saved: the object's icon a package of the user's now, red on the desktop
# (64) and in the Properties window (128), which read it again. The
# shots are kept with KEEP_SHOTS=DIR.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-iconedit-XXXX")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
cp build/icon-themes/objectspace-flat/folder.osdicon "$S/f.osdicon"
# The editor at 80,0 (1120x800): the palette's red (FF0000) at 127,342; the
# canvas from 204,82, 19 px a pixel at 32 (9 at 64); 24's box at 1069,573;
# Make from another... at 927,635; Fill at 115,190.
cat > "$S/one" <<EOS
3 click 127 342
3.3 click 251 129
3.6 shot $S/drawn.png
3.9 click 1069 573
4.2 click 927 635
5 key Return
5.6 shot $S/made.png
6 key ctrl+s
7 shot $S/saved.png
7.5 quit
EOS
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" NODESK=1 SECS=10 \
    env -u OSD_SESSION tests/comp/run.sh "$S/one" "'$PWD/build/osd-iconedit-asan' '$S/f.osdicon' 2> '$S/ie1.log'; sleep 30" > "$S/one.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/one.txt"); [ -n "$T" ] && rm -rf "$T"
read1() { python3 -c "
import io, zipfile
from PIL import Image
z = zipfile.ZipFile('$S/f.osdicon')
names = z.namelist()
p = Image.open(io.BytesIO(z.read('32.png'))).convert('RGBA').getpixel((2, 2))
print('%02x%02x%02x%02x' % p, '24.png' in names, '256.png' in names)" 2>/dev/null || echo none False False; }
set -- $(read1)
echo "  package: 32's pixel 2,2 $1; 24 in it $2; 256 $3"
check "a pixel drawn at 32 in the palette's red, saved in the package" "[ '$1' = ff0000ff ]"
check "... 24 made from 256 (Make from another...), saved too; 256 kept" "[ '$2' = True ] && [ '$3' = True ]"
check "... no sanitizer reports" "! grep -q 'Sanitizer\|runtime error' '$S/ie1.log'"
# An object's icon: notes.txt's notebook open at its Icon page (100,80); Edit... at 467,166;
# the editor closed (its close button, 1181,15) once saved
cat > "$S/two" <<EOS
3.5 click 467 166
6 windows
6.2 shot $S/editor.png
6.5 key Page_Up
6.8 key Page_Up
7.1 click 115 190
7.4 click 127 342
7.7 click 208 86
7.8 key Page_Up
7.9 key Page_Up
8 click 208 86
8.2 key ctrl+s
8.6 click 1181 15
9.6 shot $S/object.png
10 quit
EOS
PRE="printf 'N\t%s\t1\t100\t80\n' \"\$T/desk/notes.txt\" > \"\$T/state/open-windows\"" \
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=13 \
    env -u OSD_SESSION tests/comp/run.sh "$S/two" "sleep 9.6; '$PWD/build/osd' get \"\$T/desk/notes.txt\" icon > '$S/icon.txt' 2>&1; sleep 30" > "$S/two.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/two.txt")
grep -q "window 'notes.txt's icon - Icon Editor'" "$S/two.txt" && opened=1 || opened=0
icon=$(cat "$S/icon.txt" 2>/dev/null)
red=$(python3 -c "
from PIL import Image
im = Image.open('$S/object.png').convert('RGB')
print(sum(1 for x in range(112, 184) for y in range(4, 76) if im.getpixel((x, y)) == (255, 0, 0)))" 2>/dev/null || echo 0)
shown=$(python3 -c "
from PIL import Image
im = Image.open('$S/object.png').convert('RGB')
print(sum(1 for x in range(206, 280) for y in range(155, 229) if im.getpixel((x, y)) == (255, 0, 0)))" 2>/dev/null || echo 0)
echo "  editor opened $opened; the icon now: $icon; red in the desktop's icon: $red, in Properties: $shown"
check "Edit... on an Icon page opens the Icon Editor on the object's icon" "[ $opened = 1 ]"
check "... saved: the object's icon a package of the user's" "echo '$icon' | grep -q '/objectspace/icons/edited-.*\.osdicon'"
check "... shown on the desktop (its 64 filled red)" "[ $red -gt 500 ]"
check "... and in its Properties window's Icon page" "[ $shown -gt 500 ]"
[ -n "$T" ] && rm -rf "$T"
[ -n "$KEEP_SHOTS" ] && cp "$S"/*.png "$KEEP_SHOTS"/ ; rm -rf "$S"
echo "$fails failed"
[ $fails = 0 ]
