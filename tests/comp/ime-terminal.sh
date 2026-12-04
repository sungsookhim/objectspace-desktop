#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# A Hangul syllable being composed in Objectspace Terminal (after 0.10.0,
# the owner's report: typing 가, the syllable was not shown until it was
# done): the toolkit drew again only the text's rectangle IBus was given,
# the Terminal's cursor cell, and a syllable is two cells wide. Headless,
# with a private IBus and the tests' fake engine ("g" composes 가;
# Return commits it; tests/ibus): while composing, what changed on the
# screen is wider than one cell (both of the syllable's cells drawn);
# committed, it is typed.
cd "$(dirname "$0")/../.."
REPO=$PWD
for need in ibus-daemon ibus gsettings dbus-run-session; do
    command -v $need > /dev/null || { echo "skipped: no $need"; exit 0; }
done
[ -x /usr/libexec/ibus-ui-gtk3 ] || { echo "skipped: no IBus panel (ibus-panel)"; exit 0; }
python3 -c "import gi; gi.require_version('IBus', '1.0'); from gi.repository import IBus" 2> /dev/null || { echo "skipped: no IBus for Python"; exit 0; }
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-imeterm-XXXX")
cat > "$S/script" <<EOS
7 click 640 360
8 shot $S/before.png
8.3 key g
9 shot $S/composing.png
9.3 key Return
10 shot $S/committed.png
10.5 quit
EOS
SIZE=1280x720 NODESK=1 SECS=16 tests/comp/run.sh "$S/script" \
    "GTK_IM_MODULE=ibus dbus-run-session -- '$REPO/tests/ibus/start.sh' sh -c 'OSD_DEBUG_IM=1 \"$REPO/build/osd-terminal\" -- env PS1=\"$ \" sh 2> \"\$T/term.log\" & sleep 30'" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
tail -1 "$T/ibus.log"
grep -E "composes '.+'|commits" "$T/term.log"
# the cell's width: the text's rectangle IBus is told (the cursor's cell)
cw=$(sed -n 's/.*IBus: the text at [0-9-]*,[0-9-]* \([0-9]*\)x.*/\1/p' "$T/term.log" | tail -1)
# how wide the part of the screen that changed is, between two shots
changed() { python3 -c "
from PIL import Image, ImageChops
a = Image.open('$1').convert('RGB'); b = Image.open('$2').convert('RGB')
bb = ImageChops.difference(a, b).getbbox()
print(bb[2] - bb[0] if bb else 0)"; }
w=$(changed "$S/before.png" "$S/composing.png")
echo "cell $cw px; changed while composing: $w px wide"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
check "IBus composes 가 in the Terminal" "grep -q \"composes '가'\" '$T/term.log'"
check "while composing, both of the syllable's cells drawn (not the cursor's cell only)" "[ -n '$cw' ] && [ \$(( $w * 2 )) -gt \$(( $cw * 3 )) ]"
check "committed: typed" "grep -q \"commits '가'\" '$T/term.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
