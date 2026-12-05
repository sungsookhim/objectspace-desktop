#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The Scheme Editor's quick start (0.11 step 5), headless, in the
# Objectspace session: opened with --new, a new scheme from three colours.
# Down to Accent, Enter: Edit Colour, a colour typed; the whole scheme
# worked out again (the preview's title bar that colour, no contrast
# warning). Style like: a menu of the schemes, Modern chosen (M; its frame
# style taken; rounded frames: the preview's desktop not see-through). Ctrl+S asks the new scheme's name; "plum" typed: saved,
# listed with the scheme's other ones (and so in the Scheme Palette).
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-schquick-XXXX")
W="$PWD/build/osdctl"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
ACC=c2408f
cat > "$S/script" <<EOS
7 windows
7.2 shot $S/before.png
7.4 key Down
7.6 key Return
8.2 key Tab
8.4 key Tab
8.6 key c
8.7 key 2
8.8 key 4
8.9 key 0
9 key 8
9.1 key f
9.4 key Return
10 shot $S/accent.png
10.2 key Down
10.4 key Down
10.6 key Return
11.2 key m
11.4 key Return
11.9 shot $S/modern.png
12 key ctrl+s
12.8 key BackSpace
12.9 key BackSpace
13 key BackSpace
13.1 key BackSpace
13.2 key BackSpace
13.3 key BackSpace
13.4 key BackSpace
13.5 key BackSpace
13.6 key BackSpace
13.7 key BackSpace
13.9 key p
14 key l
14.1 key u
14.2 key m
14.5 key Return
16 windows
17.5 quit
EOS
SCH="python3 -c \"import json,sys; [print('%s|%s|%s' % (s['title'], s['address'], s['values'])) for s in json.load(sys.stdin)['result']['schemes']]\""
DESKENV="OSD_NO_LAUNCHER=1 OSD_WALLPAPER= GSETTINGS_BACKEND=keyfile OSD_SESSION=1" SECS=21 tests/comp/run.sh "$S/script" \
    "sleep 4; OSD_DEBUG_SCHEMEEDIT=1 '$PWD/build/osd-schemeedit-asan' --new 2> \"\$T/se.log\" &
     sleep 12.5; '$W' setup | $SCH > \"\$T/schemes.txt\"; sleep 5" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
grep -v "schemeedit: part" "$T/se.log"
geo=$(sed -n "s/.*window 'New scheme - Scheme Editor' .* [0-9]*x[0-9]*+\([0-9]*\)+\([0-9]*\).*/\1 \2/p" "$S/out.txt" | head -1)
# the preview's active title bar, a little in from its left (its first place told)
tb=$(python3 - "$T/se.log" "$geo" << 'PY'
import sys
geo = sys.argv[2].split()
for l in open(sys.argv[1]):
    p = l.split()
    if len(p) == 7 and p[1] == 'part' and p[2] == 'title_active':
        x, y, w, h = map(float, p[3:])
        print('%d, %d' % (int(geo[0]) + x + 30, int(geo[1]) + y + h / 2)); break
PY
)
px() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
print('%02x%02x%02x' % im.getpixel(($tb)))"; }
b=$(px "$S/before.png"); a=$(px "$S/accent.png")
echo "the preview's title bar: at first $b, after the accent $a"
check "opened as a new scheme, from three colours" "[ -n '$geo' ] && grep -q \"new 'New scheme' from three colours\" '$T/se.log'"
check "at first: the sheet's accent" "[ '$b' = 1f6f8b ]"
check "Accent typed: worked out again from it (like Classic)" "grep -q 'worked out from #d4d8de #$ACC #20344a like Classic' '$T/se.log'"
check "... the preview's title bar that colour" "[ '$a' = $ACC ]"
check "Style like: Modern (from the menu)" "grep -q 'worked out from #d4d8de #$ACC #20344a like Modern' '$T/se.log'"
# (Modern's Pipe frames are rounded: their painter clears outside the corners;
# the preview's desktop must stay its colour, not the real desktop's behind)
dk=$(python3 -c "
from PIL import Image
x, y = map(int, '$geo'.split())
print('%02x%02x%02x' % Image.open('$S/modern.png').convert('RGB').getpixel((x + 24, y + 362)))")
echo "the preview's desktop, like Modern: $dk"
check "... the preview's desktop still its colour (not see-through)" "[ '$dk' = 20344a ]"
check "no contrast warning on the way" "! grep -q 'warnings: .' '$T/se.log'"
check "Ctrl+S asked the name: plum made and saved" "grep -q \"made .* 'plum': saved\" '$T/se.log'"
check "... listed with the schemes, with its colours" "grep -q '^plum|.*title_active=#$ACC;' '$T/schemes.txt'"
check "... and Modern's frame style" "grep -q \"^plum|.*frame_style=\$(grep '^Modern|' '$T/schemes.txt' | grep -o 'frame_style=[a-z ]*;' | cut -d= -f2)\" '$T/schemes.txt'"
check "the window's title now plum's" "sed -n '/windows now/,\$p' '$S/out.txt' | tail -8 | grep -q \"window 'plum - Scheme Editor'\""
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error|LeakSanitizer' '$T/se.log' '$T/comp.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
