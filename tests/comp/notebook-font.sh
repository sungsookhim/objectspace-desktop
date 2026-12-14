#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# A notebook open while the Dialogs font changes (0.12 step 7), headless:
# notes.txt's Properties open (restored at login, as tests/comp/restore.sh
# has it); the scheme in use given a Dialogs font of 20 pixels: the
# notebook's window is larger at once, as one opened with that font is;
# the font taken away again: its first size again. KEEP_SHOTS=DIR keeps
# the shots.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-nbfont-XXXX")
W="$PWD/build/osdctl"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
cat > "$S/script" <<EOS
4 windows
4.2 shot $S/before.png
7 windows
7.2 shot $S/big.png
10 windows
10.2 quit
EOS
DESKENV="OSD_NO_GSETTINGS=1 OSD_NO_LAUNCHER=1 OSD_WALLPAPER=" \
PRE="mkdir -p \"\$T/state\"; printf 'N\t%s\t1\t300\t100\n' \"\$T/desk/notes.txt\" >> \"\$T/state/open-windows\"" \
SECS=13 tests/comp/run.sh "$S/script" \
    "sleep 5; cl=\$('$W' setup | python3 -c \"import json,sys; print([s['address'] for s in json.load(sys.stdin)['result']['schemes'] if s['title'] == 'Classic'][0])\");
     '$W' set \"\$cl\" 'font_dialogs=20.Sans' > \"\$T/set.log\" 2>&1; sleep 3; '$W' set \"\$cl\" 'font_dialogs=' >> \"\$T/set.log\" 2>&1; sleep 4" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
cp "$T/shell.log" "$S/shell.log" 2>/dev/null; cp "$T/set.log" "$S/set.log" 2>/dev/null
[ -n "$T" ] && rm -rf "$T"
# the notebook's size at each "windows": WxH
sizes=$(grep "window 'notes.txt - Properties'" "$S/out.txt" | sed -n "s/.*notebook \([0-9]*\)x\([0-9]*\)+.*/\1 \2/p" | tr '\n' ' ')
echo "sizes: $sizes"
set -- $sizes
check "the notebook is open (three times listed)" "[ $# = 6 ]"
check "the Dialogs font larger: the notebook wider and taller at once" "[ ${3:-0} -gt ${1:-1} ] && [ ${4:-0} -gt ${2:-1} ]"
check "the font taken away: its first size again" "[ ${5:-0} = ${1:-1} ] && [ ${6:-0} = ${2:-1} ]"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$S/shell.log'"
[ -n "$KEEP_SHOTS" ] && mkdir -p "$KEEP_SHOTS" && cp "$S"/*.png "$KEEP_SHOTS"/
echo "$fails failed ($S)"
[ $fails = 0 ]
