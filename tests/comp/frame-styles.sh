#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Frame styles (0.9 step 3), headless, in the Objectspace session: a
# folder window in Raised (its corner the bevel's light edge); the System's
# Frame style set to Pipe while it is open (window shadows on): its corner
# rounded (the desktop shows, no shadow under it), its left border the title bar's colour, wider (7 px),
# the GTK 3 theme's edges single lines; back to the scheme's and the
# scheme Modern (one of Objectspace's own, made at the first start): the
# Pipe again, from the scheme. (0.9 step 4) The folder window's own icon
# on its system menu's button; another program's frame its app's icon
# (from its .desktop file).
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-frames-XXXX")
W="$PWD/build/osdctl"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
export GSETTINGS_BACKEND=keyfile
cat > "$S/script" <<EOS
4 dclick 54 30
6 move 700 700
6.5 shot $S/raised.png
11 shot $S/pipe.png
15.5 shot $S/modern.png
16 quit
EOS
GET="python3 -c \"import json,sys; print(json.load(sys.stdin)['result']['objects']['%s']['address'])\""
PRE="mkdir -p \"\$T/desk/Projects\"; echo a > \"\$T/desk/Projects/plan.txt\"" \
DESKENV="OSD_NO_LAUNCHER=1 OSD_WALLPAPER= GSETTINGS_BACKEND=keyfile OSD_SESSION=1" SECS=18 tests/comp/run.sh "$S/script" \
    "sleep 7; sys=\$('$W' setup | $(printf "$GET" OsdSystem)); pal=\$('$W' setup | $(printf "$GET" OsdSchemePalette))
     '$W' set \"\$sys\" 'frame_style=pipe;shadows=subtle' > /dev/null
     sleep 2; cp \"\$T/xdg/data/themes/Objectspace-classic/gtk-3.0/gtk.css\" \"\$T/classic-pipe.css\"
     sleep 3; '$W' set \"\$sys\" \"frame_style=the scheme's\" > /dev/null; '$W' set \"\$pal\" 'scheme=Modern' > /dev/null
     sleep 2; '$W' get \"\$pal\" scheme > \"\$T/pal.txt\"" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
# another program (a test app with an icon of its own: magenta) framed by
# the compositor
cat > "$S/script2" <<EOS
4 move 1270 700
4.5 shot $S/app.png
5 quit
EOS
PRE="mkdir -p \"\$T/xdg/data/applications\"; python3 -c \"import cairo; s = cairo.ImageSurface(cairo.FORMAT_ARGB32, 32, 32); c = cairo.Context(s); c.set_source_rgb(1, 0, 1); c.paint(); s.write_to_png('\$T/app.png')\"
     printf '[Desktop Entry]\\nType=Application\\nName=Icon test\\nIcon=%s/app.png\\n' \"\$T\" > \"\$T/xdg/data/applications/org.example.IconTest.desktop\"" \
DESKENV="OSD_NO_LAUNCHER=1 OSD_WALLPAPER= OSD_NO_GSETTINGS=1 OSD_SESSION=1" SECS=7 tests/comp/run.sh "$S/script2" \
    "sleep 1; SSD_APP_ID=org.example.IconTest '$PWD/build/tests/ssd-client' Framed 3060a0" > "$S/out2.txt" 2>&1
T2=$(sed -n 's/^T=//p' "$S/out2.txt")
magenta() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
print(sum(1 for x in range(0, im.width) for y in range(0, im.height, 1) if im.getpixel((x, y)) == (255, 0, 255)))"; }
# the folder window's title bar: its folder icon's yellow on the system menu's button
yellow() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
print(sum(1 for x in range(300, 350) for y in range(80, 120) if (lambda c: c[0] > 200 and c[1] > 150 and c[2] < 90)(im.getpixel((x, y)))))"; }
TH="$T/xdg/data/themes"
# the window's frame (found by its colours; shadows move it): its top-right
# corner pixel, a pixel in its left border, the border's width (to the
# client's white), and whether nothing square shows outside its corner
px() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
fr = lambda c: c[2] > c[1] + 30 or c == (255, 255, 255) or c == (204, 204, 204)   # the frame, not the desktop
x0 = next(x for x in range(250, 400) if fr(im.getpixel((x, 300))))
xr = next(x for x in range(1100, 800, -1) if fr(im.getpixel((x, 300))))
y0 = next(y for y in range(40, 200) if fr(im.getpixel((xr - 40, y))))
corner = im.getpixel((x0, y0)); side = im.getpixel((x0 + 2, 300))
w = next((i for i in range(2, 20) if im.getpixel((x0 + i, 300)) == (255, 255, 255)), 99)
# the bottom-right corner, outside its curve but inside the window's
# square: the shadow there, as all round (the frame clears its corners; a
# square notch of bare desktop in the shadow showed before)
yb = next(y for y in range(740, 300, -1) if fr(im.getpixel((x0 + 40, y))))
notch = im.getpixel((xr - 1, yb - 1))
clear = notch[1] == notch[2] and notch[1] < 124
print('%02x%02x%02x %02x%02x%02x %d %d' % (im.getpixel((xr, y0)) + side + (w, clear)))"; }
set -- $(px "$S/raised.png"); r_corner=$1 r_side=$2 r_w=$3
set -- $(px "$S/pipe.png"); p_corner=$1 p_side=$2 p_w=$3 p_clear=$4
set -- $(px "$S/modern.png"); m_corner=$1 m_side=$2 m_w=$3 m_clear=$4
echo "  raised: corner $r_corner side $r_side border $r_w; pipe: corner $p_corner side $p_side border $p_w clear $p_clear; modern: corner $m_corner side $m_side border $m_w clear $m_clear"
blue() { python3 -c "c=bytes.fromhex('$1'); exit(0 if c[2] > c[0] + 20 and c[2] > c[1] else 1)"; }
check "Raised (the default): the corner the bevel's light edge" "[ '$r_corner' = ffffff ]"
check "Pipe set on the System (and shadows), the window open: its corner rounded, the shadow round it (no square notch of bare desktop)" "[ '$p_clear' = 1 ] && ! blue '$p_corner'"
check "... its left border the title bar's colour (blue), not the face" "blue '$p_side'"
check "... wider than Raised's" "[ '$p_w' -gt '$r_w' ]"
check "... GTK 3's theme: single-line edges, rounded" "grep -q 'frame style \"pipe\"' '$T/classic-pipe.css'"
check "... back to the scheme's: GTK 3's theme without them" "! grep -q 'frame style' '$TH/Objectspace-classic/gtk-3.0/gtk.css'"
check "the scheme Modern (Objectspace's own): chosen" "grep -qi 'modern' '$T/pal.txt'"
check "... its GTK 3 theme the Pipe's edges" "grep -q 'frame style \"pipe\"' '$TH/Objectspace-modern/gtk-3.0/gtk.css'"
check "... the Pipe, from the scheme" "[ '$m_clear' = 1 ] && ! blue '$m_corner' && blue '$m_side'"
y=$(yellow "$S/raised.png"); m=$(magenta "$S/app.png")
echo "  the folder window's title bar: $y yellow pixels; the program's frame: $m magenta pixels"
check "a folder window: its folder icon on its system menu's button" "[ $y -gt 20 ]"
check "another program's frame: its app's icon (its .desktop file's) there" "[ $m -gt 200 ]"
[ -n "$T2" ] && rm -rf "$T2"
[ -n "$T" ] && rm -rf "$T"
[ -n "$KEEP_SHOTS" ] && cp "$S"/*.png "$KEEP_SHOTS"/ ; rm -rf "$S"
echo "$fails failed"
[ $fails = 0 ]
