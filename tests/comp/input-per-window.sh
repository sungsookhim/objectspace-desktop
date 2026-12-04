#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Input sources per window (0.10 step 5), headless, with two layouts (us,
# de: the key Y types z in German): Beta switched to German with
# Super+Space keeps it, Alpha (a new window: the first source) keeps
# English; clicking back and forth switches with them; an X11 window
# starts on the first source and keeps its own too; the System's Keyboard
# page set to the same for all windows: a click switches nothing.
cd "$(dirname "$0")/../.."
REPO=$PWD
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-perwin-XXXX")
W="$REPO/build/osdctl"
# Alpha at 436,156 and Beta over it at 460,180 (408x330): Alpha's left
# strip at 445,300; Beta at 800,400 while in front, its right strip at
# 855,400 after; Gamma (X11, at 7.5 s, while Beta has German) at
# 456,176 (368x270), under Alpha: Alt+Tab brings it (the window behind
# longest). Keyboard page set at 12.3 s.
cat > "$S/script" <<EOS
4 click 800 400
4.3 key y
4.6 key super+space
4.9 key y
5.3 click 445 300
5.6 key y
6 click 855 400
6.3 key y
9 windows
9.6 key super+space
10.3 click 445 300
10.6 key y
11 key alt+Tab
11.3 click 445 300
11.6 key alt+Tab
13 click 445 300
13.3 key y
14 quit
EOS
XKB_DEFAULT_LAYOUT=us,de DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=17 tests/comp/run.sh "$S/script" \
    "'$REPO/build/tests/ssd-client' Alpha 3060a0 2> \"\$T/alpha.log\" & sleep 0.7; '$REPO/build/tests/ssd-client' Beta a03060 2> \"\$T/beta.log\" & sleep 6.8; '$REPO/build/tests/x11-client' Gamma 60a030 2> \"\$T/gamma.log\" & sleep 4.8; sys=\$('$W' setup | python3 -c \"import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdSystem']['address'])\"); '$W' set \"\$sys\" 'input_per_window=the same for all windows' > \"\$T/set.log\" 2>&1; sleep 4" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
A="$T/alpha.log" B="$T/beta.log"
grep -h "^key" "$A" "$B" 2>/dev/null
grep "input source" "$S/out.txt"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
check "Beta: English first, German after Super+Space" "grep -q '^key Beta: y, layout 1' '$B' && grep -q '^key Beta: z, layout 2' '$B'"
check "Alpha (a new window): the first source, not Beta's" "grep -q \"input source 1 back with 'Alpha'\" '$S/out.txt' && [ \"\$(grep -E '^key Alpha: [a-z],' '$A' | sed -n 1p)\" = 'key Alpha: y, layout 1' ]"
check "back to Beta: German again" "grep -q \"input source 2 back with 'Beta'\" '$S/out.txt' && [ \"\$(grep -c '^key Beta: z, layout 2' '$B')\" = 2 ]"
check "an X11 window: starts on the first source" "grep -q \"input source 1 back with 'Gamma'\" '$S/out.txt'"
check "... Alpha back on English after it" "[ \"\$(grep -E '^key Alpha: [a-z],' '$A' | sed -n 2p)\" = 'key Alpha: y, layout 1' ]"
check "... and the X11 window keeps its own (German)" "grep -q \"input source 2 back with 'Gamma'\" '$S/out.txt'"
check "the same for all windows (the System's Keyboard page): a click switches nothing" \
      "grep -q 'input source: the same for all windows' '$S/out.txt' && [ \"\$(grep -E '^key Alpha: [a-z],' '$A' | sed -n 3p)\" = 'key Alpha: z, layout 2' ]"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
