#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The input method's own mode (0.12 step 3), headless, with a private IBus,
# its panel and the tests' fake engine (tests/ibus: its InputMode property
# 한, "m" switches to EN and back, as ibus-hangul's Hangul key). In the
# Text Editor: the engine's mode heard (한, no tag: the engine was only
# chosen); "m": EN, TheBar's halves (한 | EN), the tag EN in the
# tooltip's colours just below the text, gone after its time; "m" again:
# 한 and its tag; the System's Keyboard page's tag turned off: "m" changes
# the mode, no tag. Skipped where IBus's panel is not installed (the mode
# goes to the panel: without one, IBus tells no one).
cd "$(dirname "$0")/../.."
REPO=$PWD
W="$REPO/build/osdctl"
for need in ibus-daemon ibus gsettings dbus-run-session; do
    command -v $need > /dev/null || { echo "skipped: no $need"; exit 0; }
done
[ -x /usr/libexec/ibus-ui-gtk3 ] || { echo "skipped: no IBus panel (ibus-panel)"; exit 0; }
python3 -c "import gi; gi.require_version('IBus', '1.0'); from gi.repository import IBus" 2> /dev/null || { echo "skipped: no IBus for Python"; exit 0; }
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-imode-XXXX")
seq 1 10 | sed 's/^/line /' > "$S/a.txt"
# The Text Editor once IBus is up (by 3 s); the tag's time 800 ms.
cat > "$S/script" <<EOS
6 click 640 300
6.3 key ctrl+Home
6.6 key End
7 key m
7.4 shot $S/tag.png
8.6 shot $S/gone.png
9 key m
9.4 shot $S/tag2.png
12 key m
12.4 shot $S/off.png
13 quit
EOS
SIZE=1280x720 DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER= OSD_DEBUG_IM=1 OSD_SESSION=1 GSETTINGS_BACKEND=keyfile" OSD_IMTAG_MS=800 SECS=20 tests/comp/run.sh "$S/script" \
    "GTK_IM_MODULE=ibus dbus-run-session -- '$REPO/tests/ibus/start.sh' sh -c 'OSD_DEBUG_IM=1 \"$REPO/build/osd-textedit\" \"$S/a.txt\" 2> \"\$T/te.log\" & sleep 9.5; sys=\$(\"$W\" setup | python3 -c \"import json,sys; print(json.load(sys.stdin)[\\\"result\\\"][\\\"objects\\\"][\\\"OsdSystem\\\"][\\\"address\\\"])\"); \"$W\" set \"\$sys\" input_mode_tag=0 > \"\$T/set.log\" 2>&1; sleep 5; ibus exit'" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
grep "engine's mode\|mode's tag\|the text at" "$S/out.txt" | tail -12
grep "TheBar: the mode" "$T/shell.log"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
modes=$(grep -o "the engine's mode: '[^']*'" "$S/out.txt" | sed "s/.*: //" | tr -d "'" | tr '\n' ' ')
echo "modes: $modes"
# (its first, 한, told when the engine was chosen: not heard where IBus was up before the compositor reached it)
check "the engine's mode heard: (한,) then EN, 한, EN" "echo '$modes' | grep -qE '^(한 )?EN 한 EN \$'"
check "TheBar told: its halves 한 | EN, the mode in use" "grep -q \"TheBar: the mode 'EN' (한 | EN)\" '$T/shell.log' && grep -q \"TheBar: the mode '한' (한 | EN)\" '$T/shell.log'"
check "a tag at each change while on (EN, 한), none when the engine was chosen" "[ \$(grep -c \"mode's tag .* at\" '$S/out.txt') = 2 ] && grep \"mode's tag\" '$S/out.txt' | head -1 | grep -q 'tag EN'"
# the tag: just below the text (the text's rectangle last heard before it)
pos=$(grep "mode's tag EN" "$S/out.txt" | head -1 | sed -E 's/.*tag EN at ([0-9-]+),([0-9-]+) .*/\1 \2/')
txt=$(grep "mode's tag EN" "$S/out.txt" | head -1 | sed -E 's/.*the text at ([0-9-]+),([0-9-]+) ([0-9]+)x([0-9]+).*/\1 \2 \3 \4/')
echo "tag at $pos; the text at $txt"
below() { set -- $pos $txt; [ $# = 6 ] && [ "$2" = $(($4 + $6 + 3)) ] && [ "$1" = "$3" ]; }
check "... just below the text, at its left" "below"
px() { python3 -c "from PIL import Image; im=Image.open('$1').convert('RGB'); print('%02x%02x%02x' % im.getpixel(($2, $3)))"; }
set -- $pos
if [ $# = 2 ]; then
    t1=$(px "$S/tag.png" $(($1 + 3)) $(($2 + 3))); t2=$(px "$S/gone.png" $(($1 + 3)) $(($2 + 3)))
    echo "the tag's pixel: $t1 shown, $t2 after its time"
fi
check "... in the tooltip's colours (ffffe0), gone after its time" "[ '$t1' = ffffe0 ] && [ '$t2' != ffffe0 ]"
check "the Keyboard page's tag off (after the second): the mode still changes, no third tag" "grep -A3 \"mode's tag 한 at\" '$S/out.txt' | grep -q \"mode's tag off\" && [ \$(grep -c \"mode's tag [^o].* at\" '$S/out.txt') = 2 ] && echo '$modes' | grep -q 'EN 한 EN \$'"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$T/shell.log' '$T/comp.log' 2> /dev/null"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
