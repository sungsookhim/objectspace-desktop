#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The Scheme Editor (0.11 step 3), headless, in the Objectspace session:
# opened on Classic (one of Objectspace's own: a copy), its Desktop colour
# chosen. Enter opens Edit Colour; the colour typed; OK: the preview's
# desktop that colour, the screen's own still Classic's (nothing saved yet);
# Ctrl+Z: the preview back; Ctrl+Y: again; Ctrl+S: a new scheme "Classic
# (copy)" saved with it, Classic itself unchanged; Alt+U (Use this scheme):
# the Scheme Palette's choice, the real desktop that colour. A change (an
# undo after saving), then the window closed: it asks first. A scheme's
# menu has Edit (osd menu).
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-schemeed-XXXX")
W="$PWD/build/osdctl"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
NEW=bb2233
cat > "$S/script" <<EOS
7 windows
7.2 shot $S/before.png
7.4 key Return
8 key Tab
8.2 key Tab
8.4 key b
8.5 key b
8.6 key 2
8.7 key 2
8.8 key 3
8.9 key 3
9.2 key Return
9.8 shot $S/changed.png
10 key ctrl+z
10.6 shot $S/undone.png
10.8 key ctrl+y
11.2 key ctrl+s
13 key alt+u
15.5 shot $S/used.png
16.4 key ctrl+z
17 key alt+F4
18 windows
18.5 quit
EOS
SCH="python3 -c \"import json,sys; [print('%s|%s|%s' % (s['title'], s['address'], s['values'])) for s in json.load(sys.stdin)['result']['schemes']]\""
DESKENV="OSD_NO_LAUNCHER=1 OSD_WALLPAPER= GSETTINGS_BACKEND=keyfile OSD_SESSION=1" SECS=22 tests/comp/run.sh "$S/script" \
    "sleep 4; OSD_DEBUG_SCHEMEEDIT=1 '$PWD/build/osd-schemeedit' --scheme Classic --select desktop 2> \"\$T/se.log\" &
     sleep 9; '$W' setup | $SCH > \"\$T/schemes.txt\"; sleep 3; '$W' get \$('$W' setup | python3 -c \"import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdSchemePalette']['address'])\") scheme > \"\$T/use.txt\"
     cl=\$(grep '^Classic|' \"\$T/schemes.txt\" | cut -d'|' -f2); '$W' menu \"\$cl\" > \"\$T/menu.txt\" 2>&1; sleep 6" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
cat "$T/se.log"
geo=$(sed -n "s/.*window 'Classic (copy) - Scheme Editor' .* \([0-9]*\)x[0-9]*+\([0-9]*\)+\([0-9]*\).*/\1 \2 \3/p" "$S/out.txt" | head -1)
# a pixel of the preview's desktop (left of its windows, below its icons), and of the screen's own desktop
px() { python3 -c "
from PIL import Image
w, x, y = map(int, '$geo'.split())
im = Image.open('$1').convert('RGB')
print('%02x%02x%02x' % im.getpixel(($2)))"; }
pv="x + 20, y + 300"
real="20, 400"
b=$(px "$S/before.png" "$pv"); c=$(px "$S/changed.png" "$pv"); u=$(px "$S/undone.png" "$pv")
rc=$(px "$S/changed.png" "$real"); ru=$(px "$S/used.png" "$real")
echo "preview's desktop: before $b, changed $c, undone $u; the screen's: changed $rc, used $ru"
check "opened on Classic as a copy (its title)" "[ -n '$geo' ]"
check "the preview: Classic's desktop at first" "[ '$b' = 008080 ]"
check "a colour typed in Edit Colour: the preview's desktop that colour" "[ '$c' = $NEW ]"
check "... the scheme in use unchanged (nothing saved yet)" "[ '$rc' = 008080 ]"
check "Ctrl+Z: the preview back" "[ '$u' = 008080 ]"
check "Ctrl+S: a new scheme, Classic (copy), with the colour" "grep -q '^Classic (copy)|.*desktop=#$NEW;' '$T/schemes.txt'"
check "... Classic itself unchanged" "grep -q '^Classic|.*desktop=#008080;' '$T/schemes.txt'"
check "Use this scheme: the Scheme Palette's choice" "grep -qi 'Classic (copy)' '$T/use.txt'"
check "... the real desktop that colour" "[ '$ru' = $NEW ]"
check "closed with changes: asks first (Save the changes?)" "sed -n '/windows now/,\$p' '$S/out.txt' | tail -8 | grep -q \"window 'Scheme Editor'\""
check "a scheme's menu: Edit" "grep -q 'Edit' '$T/menu.txt'"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$T/shell.log' '$T/comp.log' '$T/se.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
