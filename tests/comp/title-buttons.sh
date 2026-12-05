#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The title bar's buttons per scheme (0.11), headless, in the Objectspace
# session. A first start: each scheme's set (the owner's: Classic and
# Dark Warp 4's, High contrast heavy, Modern thin lines); a folder window
# drawn in Classic, then in High contrast: the heavy glyphs (more of the
# glyph's colour in the minimize button). An upgrade from 0.10 (the
# schemes made before the setting: its key and the once-mark taken out of
# the state): High contrast and Modern given their sets at the next start;
# the user's choice made after that kept at the one after.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-tbuttons-XXXX")
W="$PWD/build/osdctl"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# each scheme's title_buttons, "TITLE=VALUE" lines, read in the session
cat > "$S/sets.sh" << EOF
'$W' setup | python3 -c "
import json, subprocess, sys
for s in json.load(sys.stdin)['result'].get('schemes', []):
    v = json.loads(subprocess.run(['$W', 'get', s['address'], 'title_buttons'], capture_output=True, text=True).stdout or '{}')
    print('%s=%s' % (s['title'], v.get('result')))
"
EOF
GET="python3 -c \"import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdSchemePalette']['address'])\""
cat > "$S/script" <<EOS
4 dclick 54 30
6 move 700 790
6.5 windows
8.5 shot $S/classic.png
11 shot $S/hc.png
13.5 shot $S/hc-warp4.png
14 quit
EOS
DESKENV="OSD_NO_LAUNCHER=1 OSD_WALLPAPER= GSETTINGS_BACKEND=keyfile OSD_SESSION=1" SECS=18 tests/comp/run.sh "$S/script" \
    "sleep 6; sh '$S/sets.sh' > \"\$T/sets1.txt\"; pal=\$('$W' setup | $GET); '$W' set \"\$pal\" 'scheme=Classic' > /dev/null
     sleep 3; '$W' set \"\$pal\" 'scheme=High contrast' > /dev/null
     sleep 2.5; hc=\$('$W' setup | python3 -c \"import json,sys; print([s['address'] for s in json.load(sys.stdin)['result']['schemes'] if s['title'] == 'High contrast'][0])\")
     '$W' set \"\$hc\" 'title_buttons=warp 4' > /dev/null; sleep 3" > "$S/out1.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out1.txt")
cat "$T/sets1.txt"
check "a first start: Classic and Dark Warp 4's, High contrast heavy, Modern thin lines" \
      "grep -qx 'Classic=warp 4' '$T/sets1.txt' && grep -qx 'Dark=warp 4' '$T/sets1.txt' && grep -qx 'High contrast=heavy' '$T/sets1.txt' && grep -qx 'Modern=thin lines' '$T/sets1.txt'"
# the folder window's minimize button: the glyph's pixels (the scheme's text colour on the face)
geo=$(sed -n "s/.*window 'Projects - Icon View' .* \([0-9]*\)x[0-9]*+\([0-9]*\)+\([0-9]*\).*/\1 \2 \3/p" "$S/out1.txt" | head -1)
glyph() { python3 -c "
from PIL import Image
w, x, y = map(int, '$geo'.split())
im = Image.open('$1').convert('RGB')
# the title bar's last 70 px: the three buttons; the minimize button the first of them
box = im.crop((x + w - 70, y, x + w - 46, y + 30))
# how much of the glyph's colour: each pixel's nearness to it (anti-aliased edges in part)
c = $2
print(round(sum(1 - sum(abs(a - b) for a, b in zip(p, c)) / 765 for p in box.getdata())))"; }
gh=$( [ -n "$geo" ] && glyph "$S/hc.png" "(255, 255, 255)" ); gw=$( [ -n "$geo" ] && glyph "$S/hc-warp4.png" "(255, 255, 255)" )
echo "minimize button, its white pixels in High contrast: heavy $gh, Warp 4's $gw"
check "drawn: High contrast's heavy minimize glyph (more than Warp 4's dot, the same button round it)" "[ -n '$gh' ] && [ -n '$gw' ] && [ '$gh' -gt \$(( $gw + 8 )) ]"
check "a scheme's set changed: its windows follow at once" "[ -n '$gw' ] && [ '$gw' -lt '$gh' ]"
# an upgrade: the schemes as 0.10 left them (no title_buttons, no once-mark)
python3 - "$T/state/objects.db" << 'PY'
import sqlite3, sys
db = sqlite3.connect(sys.argv[1])
n = db.execute("delete from state where key like '%title_buttons%'").rowcount
db.commit()
print("taken out:", n)
PY
echo "6 quit" > "$S/script2"
KEEP_T="$T" NODESK=1 SECS=9 tests/comp/run.sh "$S/script2" \
    "sleep 3; sh '$S/sets.sh' > \"\$T/sets2.txt\"; hc=\$('$W' setup | python3 -c \"import json,sys; print([s['address'] for s in json.load(sys.stdin)['result']['schemes'] if s['title'] == 'High contrast'][0])\"); '$W' set \"\$hc\" 'title_buttons=arrows' > /dev/null; sleep 1" > "$S/out2.txt" 2>&1
cat "$T/sets2.txt"
check "after an upgrade: High contrast heavy, Modern thin lines, Classic Warp 4's" \
      "grep -qx 'High contrast=heavy' '$T/sets2.txt' && grep -qx 'Modern=thin lines' '$T/sets2.txt' && grep -qx 'Classic=warp 4' '$T/sets2.txt'"
KEEP_T="$T" NODESK=1 SECS=7 tests/comp/run.sh "$S/script2" "sleep 3; sh '$S/sets.sh' > \"\$T/sets3.txt\"" > "$S/out3.txt" 2>&1
cat "$T/sets3.txt"
check "the user's choice after it kept (given once only)" "grep -qx 'High contrast=arrows' '$T/sets3.txt'"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$T/shell.log' '$T/comp.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
