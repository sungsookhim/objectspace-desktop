#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Documents' pages (0.12 step 6), headless: Objectspace's documents plug-in
# (plugins/preview/osd-documents.c, Poppler). A PDF of three pages (red,
# green, blue, made here) chosen in the Column view: its first page in the
# details, no play mark on it, the page bar beneath (the page before,
# "1 of 3", the next); the next clicked: the second page, again: the third,
# again: still the third (the last); the page before: the second; the page
# clicked: nothing changes. A file that is no PDF: no page. The Gallery
# view: the page, big, its bar beneath. The shots are kept with
# KEEP_SHOTS=DIR.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-pvpages-XXXX")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# pixels of a colour (near) in an area
count() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
r, g, b = $6
print(sum(1 for x in range($2, $4, 2) for y in range($3, $5, 2) if all(abs(a - c) < 40 for a, c in zip(im.getpixel((x, y)), (r, g, b)))))"; }
python3 - "$S/three.pdf" <<'PY'
import sys
out = b"%PDF-1.4\n"
off = {}
def obj(n, body):
    global out
    off[n] = len(out)
    out += b"%d 0 obj\n" % n + body + b"\nendobj\n"
obj(1, b"<< /Type /Catalog /Pages 2 0 R >>")
obj(2, b"<< /Type /Pages /Kids [3 0 R 5 0 R 7 0 R] /Count 3 >>")
for i, fill in enumerate((b"1 0 0", b"0 1 0", b"0 0 1")):
    s = fill + b" rg 0 0 200 100 re f\n"
    obj(3 + 2 * i, b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] /Contents %d 0 R >>" % (4 + 2 * i))
    obj(4 + 2 * i, b"<< /Length %d >>\nstream\n" % len(s) + s + b"endstream")
xref = len(out)
out += b"xref\n0 9\n0000000000 65535 f \n" + b"".join(b"%010d 00000 n \n" % off[n] for n in range(1, 9))
out += b"trailer\n<< /Size 9 /Root 1 0 R >>\nstartxref\n%d\n%%%%EOF\n" % xref
open(sys.argv[1], "wb").write(out)
PY
# Projects opens at 320,106 (640x480); its list 325..545 from y 160, a row
# every 20: broken.pdf 170, three.pdf 190; the details from x 545. The page
# (386 x 193) from y 176; its bar beneath, about y 391: the page before at
# NEXT_X - 2 * ... (found from a shot: PREV, NEXT below).
RED='(255, 0, 0)'; GREEN='(0, 255, 0)'; BLUE='(0, 0, 255)'
PREV="${PREV:-707 391}"; NEXT="${NEXT:-792 391}"
cat > "$S/one.script" <<EOS
3 dclick 54 30
5 key ctrl+4
6 click 420 190
6.3 move 1000 700
8 shot $S/p1.png
8.2 click $NEXT
8.4 move 1000 700
9.2 shot $S/p2.png
9.4 click $NEXT
9.6 move 1000 700
10.4 shot $S/p3.png
10.6 click $NEXT
10.8 move 1000 700
11.6 shot $S/p3b.png
11.8 click $PREV
12 move 1000 700
12.8 shot $S/back.png
13 click 750 250
13.2 move 1000 700
14 shot $S/clicked.png
14.2 click 420 170
14.4 move 1000 700
15.6 shot $S/broken.png
15.8 windows
16 click 420 190
16.3 key ctrl+5
17.6 shot $S/gallery.png
17.8 windows
18 quit
EOS
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER= OSD_PREVIEW_DIRS=$PWD/build/preview OSD_PREVIEW_AUDIO=none" \
PRE="mkdir -p \"\$T/desk/Projects\"; cp '$S/three.pdf' \"\$T/desk/Projects/three.pdf\"
     head -c 3000 /dev/urandom > \"\$T/desk/Projects/broken.pdf\"" \
SECS=20 tests/comp/run.sh "$S/one.script" "sleep 30" > "$S/one.out" 2>&1
T=$(sed -n 's/^T=//p' "$S/one.out")
cp "$T/shell.log" "$S/one.log" 2>/dev/null
[ -n "$T" ] && rm -rf "$T"
A="550 165 950 375"
check "a PDF chosen: its first page in the details (red)" "[ \$(count '$S/p1.png' $A '$RED') -gt 12000 ]"
check "the next page clicked: the second (green)" "[ \$(count '$S/p2.png' $A '$GREEN') -gt 12000 ]"
check "again: the third (blue)" "[ \$(count '$S/p3.png' $A '$BLUE') -gt 12000 ]"
check "again: still the third (the last)" "[ \$(count '$S/p3b.png' $A '$BLUE') -gt 12000 ]"
check "the page before: the second" "[ \$(count '$S/back.png' $A '$GREEN') -gt 12000 ]"
check "the page clicked: nothing changes" "[ \$(count '$S/clicked.png' $A '$GREEN') -gt 12000 ]"
check "not a PDF: no page" "[ \$(count '$S/broken.png' $A '$RED') -lt 50 ] && [ \$(count '$S/broken.png' $A '$GREEN') -lt 50 ]"
check "... said (the shell's log)" "grep -q 'preview of .*broken.pdf' '$S/one.log'"
check "... the shell unharmed: its window there, then the Gallery view" "grep -q \"window 'Projects - Column View'\" '$S/one.out' && grep -q \"window 'Projects - Gallery View'\" '$S/one.out'"
check "the Gallery view: the page, big (the first again)" "[ \$(count '$S/gallery.png' 330 135 950 400 '$RED') -gt 12000 ]"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$S/one.log'"
[ -n "$KEEP_SHOTS" ] && mkdir -p "$KEEP_SHOTS" && cp "$S"/*.png "$KEEP_SHOTS"/
echo "$fails failed ($S)"
[ $fails = 0 ]
