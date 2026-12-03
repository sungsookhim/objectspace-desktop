#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Preview plug-ins (0.9 step 10), headless:
#  1. the tests' plug-in (tests/plugins/tpreview.c: a known picture, solid
#     green; played: magenta) for videos: clip.mp4 chosen in the Column
#     view: green in the details, its bar beneath, nothing playing (still
#     green a second later); its picture clicked: magenta (playing);
#     crash.mp4 chosen (green), Space: the plug-in crashes: no green, "Not
#     played" (text in the bar), the shell unharmed (its window still there,
#     the Gallery view taken after); the Gallery view (Ctrl+5) with clip.mp4:
#     green, big;
#  2. Objectspace's own, through GStreamer (silent): a red video's first
#     picture in the Column view's details;
#  3. the type's choice "none" (previews.list): clip.mp4 shows no preview.
# The shots are kept with KEEP_SHOTS=DIR.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-preview-XXXX")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# pixels of a colour (near) in an area
count() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
r, g, b = $6
print(sum(1 for x in range($2, $4, 2) for y in range($3, $5, 2) if all(abs(a - c) < 40 for a, c in zip(im.getpixel((x, y)), (r, g, b)))))"; }
# Projects opens at 320,106 (640x480); its list 325..545 from y 160, a row
# every 20: clip.mp4 170, crash.mp4 190, notes.txt 210, red.ogv 230; the
# details from x 545 to the window's edge.
GREEN='(32, 192, 32)'; MAGENTA='(224, 32, 224)'; RED='(255, 0, 0)'
run() {   # NAME DIRS EXTRA-PRE
    DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER= OSD_PREVIEW_DIRS=$2 OSD_PREVIEW_AUDIO=none" \
    PRE="mkdir -p \"\$T/desk/Projects\"; head -c 3000 /dev/urandom > \"\$T/desk/Projects/clip.mp4\"
         head -c 3000 /dev/urandom > \"\$T/desk/Projects/crash.mp4\"; echo a > \"\$T/desk/Projects/notes.txt\"
         cp '$S/red.ogv' \"\$T/desk/Projects/red.ogv\"; $3" \
    SECS=${SECS:-16} tests/comp/run.sh "$S/$1.script" "sleep 30" > "$S/$1.out" 2>&1
    T=$(sed -n 's/^T=//p' "$S/$1.out")
    cp "$T/shell.log" "$S/$1.log" 2>/dev/null
    [ -n "$T" ] && rm -rf "$T"
}
gst-launch-1.0 -q videotestsrc num-buffers=30 pattern=red ! video/x-raw,width=320,height=240,framerate=30/1 ! theoraenc ! oggmux ! filesink location="$S/red.ogv" > /dev/null 2>&1

# 1. the tests' plug-in
cat > "$S/one.script" <<EOS
3 dclick 54 30
5 key ctrl+4
6 click 420 170
6.3 move 1000 700
7.5 shot $S/first.png
8.5 shot $S/still.png
8.7 click 750 220
9.6 move 1000 700
9.8 shot $S/played.png
10 click 420 190
10.3 move 1000 700
11.2 key space
12.2 shot $S/crashed.png
12.4 windows
12.6 click 420 170
12.9 key ctrl+5
14 shot $S/gallery.png
14.2 windows
14.5 quit
EOS
run one "$PWD/build/tests/preview"
check "a video chosen: the plug-in's picture in the details (green)" "[ \$(count '$S/first.png' 550 165 950 440 '$GREEN') -gt 3000 ]"
check "... nothing playing (still green, no magenta)" "[ \$(count '$S/still.png' 550 165 950 440 '$GREEN') -gt 3000 ] && [ \$(count '$S/still.png' 550 165 950 440 '$MAGENTA') -lt 5 ]"
check "its picture clicked: playing (magenta)" "[ \$(count '$S/played.png' 550 165 950 440 '$MAGENTA') -gt 3000 ]"
check "the plug-in crashed: its picture gone" "[ \$(count '$S/crashed.png' 550 165 950 440 '$GREEN') -lt 5 ] && [ \$(count '$S/crashed.png' 550 165 950 440 '$MAGENTA') -lt 5 ]"
check "... said (the shell's log)" "grep -q 'preview of .*crash.mp4' '$S/one.log'"
check "... the shell unharmed: its window there, then the Gallery view" "grep -q \"window 'Projects - Column View'\" '$S/one.out' && grep -q \"window 'Projects - Gallery View'\" '$S/one.out'"
check "the Gallery view: the plug-in's picture, big (green)" "[ \$(count '$S/gallery.png' 330 135 950 400 '$GREEN') -gt 6000 ]"

# 2. GStreamer's: a red video's first picture
cat > "$S/two.script" <<EOS
3 dclick 54 30
5 key ctrl+4
6 click 420 230
6.3 move 1000 700
11 shot $S/gst.png
11.5 quit
EOS
if [ -s "$S/red.ogv" ]; then
    run two "$PWD/build/preview"
    check "GStreamer: a video's first picture in the details (red)" "[ \$(count '$S/gst.png' 550 165 950 440 '$RED') -gt 3000 ]"
else
    echo "skip GStreamer (no theoraenc to make the video)"
fi

# 3. the type's choice: none
cat > "$S/three.script" <<EOS
3 dclick 54 30
5 key ctrl+4
6 click 420 170
6.3 move 1000 700
8 shot $S/none.png
8.5 quit
EOS
run three "$PWD/build/tests/preview" "printf 'video/mp4=none\n' > \"\$T/config/previews.list\""
check "the type's preview chosen none: no preview" "[ \$(count '$S/none.png' 550 165 950 440 '$GREEN') -lt 5 ]"

# 4. the choice on the Association page (osdctl, as the notebook sets it):
# the first that takes the type at first; set per file (for its type) and
# for the type; left out for a type none takes
cat > "$S/four.sh" <<'EOS'
W=$1; F="$T/desk/Projects/clip.mp4"
echo "first: $("$W" get "$F" preview_with)"
"$W" set "$F" 'preview_with=Sound and video (GStreamer)' > /dev/null
echo "set: $("$W" get "$F" preview_with) $(cat "$T/config/previews.list")"
"$W" set type:video/mp4 'preview_with=None: its picture' > /dev/null
echo "type: $("$W" get "$F" preview_with) $(cat "$T/config/previews.list")"
echo "text: $("$W" get "$T/desk/Projects/notes.txt" preview_with)"
EOS
echo "3 quit" > "$S/four.script"
OSD_PREVIEW_DIRS="$PWD/build/tests/preview:$PWD/build/preview" NODESK=1 SECS=6 \
PRE="mkdir -p \"\$T/desk/Projects\"; head -c 300 /dev/urandom > \"\$T/desk/Projects/clip.mp4\"; echo a > \"\$T/desk/Projects/notes.txt\"
     sh '$S/four.sh' '$PWD/build/osdctl'" tests/comp/run.sh "$S/four.script" "sleep 5" > "$S/four.out" 2>&1
T=$(sed -n 's/^T=//p' "$S/four.out"); [ -n "$T" ] && rm -rf "$T"
check "Preview with: the first that takes the type" "grep -q '^first: .*\"Test pictures\"' '$S/four.out'"
check "... set on a file: for its type (previews.list)" "grep -q '^set: .*\"Sound and video (GStreamer)\".* video/mp4=osd-gstreamer' '$S/four.out'"
check "... set for the type: none" "grep -q '^type: .*\"None: its picture\".* video/mp4=none' '$S/four.out'"
check "... a type none takes: left out" "grep -q '^text: .*no such property' '$S/four.out'"

# (but the tests' plug-in's own crash, in its sanitizer-built host)
check "no sanitizer reports (the crash's own aside)" "! grep -h 'Sanitizer\|runtime error' '$S'/one.log '$S'/three.log | grep -qv 'DEADLYSIGNAL\|SEGV\|can not provide additional'"
[ -n "$KEEP_SHOTS" ] && cp "$S"/*.png "$KEEP_SHOTS"/ 2>/dev/null
[ -n "$KEEP_LOGS" ] && cp "$S"/*.log "$KEEP_LOGS"/ 2>/dev/null
rm -rf "$S"
echo "$fails failed"
[ $fails = 0 ]
