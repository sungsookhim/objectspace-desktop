#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# IBus's candidate window at the text (0.10 step 6), headless, at
# 1280x720, with a private IBus, its own panel (ibus-ui-gtk3) and the
# tests' fake engine ("h" shows three candidates; 1, 2, 3 commit one;
# Escape cancels; tests/ibus): in the Text Editor, on its first line the
# list below the text; on its last line (near the screen's bottom) above
# it; in a GTK 3 program, below its entry. Each time without a frame,
# never taking the keyboard, and what is picked typed in the window.
# Skipped where IBus's panel is not installed.
cd "$(dirname "$0")/../.."
REPO=$PWD
for need in ibus-daemon ibus gsettings dbus-run-session; do
    command -v $need > /dev/null || { echo "skipped: no $need"; exit 0; }
done
[ -x /usr/libexec/ibus-ui-gtk3 ] || { echo "skipped: no IBus panel (ibus-panel)"; exit 0; }
python3 -c "import gi; gi.require_version('IBus', '1.0'); gi.require_version('Gtk', '3.0'); from gi.repository import IBus, Gtk" 2> /dev/null || { echo "skipped: no IBus or GTK 3 for Python"; exit 0; }
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-cand-XXXX")
seq 1 40 | sed 's/^/line /' > "$S/a.txt"
# The Text Editor once IBus is up (by 3 s; on the first line: below),
# Ctrl+End (the last line, near the bottom: above), the GTK program 11
# seconds after it (it takes the keyboard as it comes: not before the
# Text Editor's last key at 9.4 s, which it once took in CI; typed into
# at 20 s: slow to start in CI).
cat > "$S/script" <<EOS
6 click 640 300
6.3 key ctrl+Home
6.6 key End
7 key h
7.6 windows
7.8 key Escape
8.2 key ctrl+End
8.5 key h
9.1 windows
9.2 shot $S/bottom.png
9.4 key 2
20 key h
20.6 windows
20.7 shot $S/gtk.png
20.9 key 1
22 quit
EOS
SIZE=1280x720 DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=30 tests/comp/run.sh "$S/script" \
    "GTK_IM_MODULE=ibus dbus-run-session -- '$REPO/tests/ibus/start.sh' sh -c 'OSD_DEBUG_IM=1 \"$REPO/build/osd-textedit\" \"$S/a.txt\" 2> \"\$T/te.log\" & sleep 11; python3 \"$REPO/tests/ibus/gtk-entry.py\" 2> \"\$T/gtk.log\" & sleep 12; ibus exit'" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
grep "IBus\|ibus" "$S/out.txt" | grep -v "^dbus-daemon"
tail -1 "$T/ibus.log"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# the lists, in order: "IBus's candidates at X,Y WxH (the text at TX,TY TWxTH)", one per window listing
grep "windows now\|IBus's candidates at\|window 'ibus-ui-gtk3'" "$S/out.txt" > "$S/cand.txt"
# the placement last logged before the Nth listing of the windows
at() { awk -v n="$1" '/windows now/ { k++; if (k == n) { print last; exit } } /candidates at/ { last = $0 }' "$S/cand.txt"; }
geom() { echo "$1" | sed -E "s/.*candidates at ([0-9-]+),([0-9-]+) ([0-9]+)x([0-9]+) \(the text at ([0-9-]+),([0-9-]+) ([0-9]+)x([0-9]+)\).*/\1 \2 \3 \4 \5 \6 \7 \8/"; }
listed() { awk -v n="$1" '/windows now/ { k++ } k == n && /window .ibus-ui-gtk3./' "$S/cand.txt"; }
below() { set -- $(geom "$(at "$1")"); [ $# = 8 ] && [ "$2" = $(($6 + $8 + 2)) ] && [ "$1" = "$5" ]; }
above() { set -- $(geom "$(at "$1")"); [ $# = 8 ] && [ $(($2 + $4 + 2)) = "$6" ]; }
check "the Text Editor, first line: the list below the text" "below 1"
check "... shown as IBus's candidates: no frame, not taking the keyboard" "listed 1 | grep -q ' candidates\$' && ! listed 1 | grep -q 'framed\|active'"
check "... the Text Editor keeps the keyboard" "grep -A9 'windows now' '$S/out.txt' | grep -q \"Text Editor' .* active\""
check "the last line, near the screen's bottom: the list above the text" "above 2"
check "... and 2 typed its candidate (韓)" "grep -q \"IBus commits '韓'\" '$T/te.log'"
check "a GTK 3 program: the list below its entry" "below 3 && listed 3 | grep -q ' candidates\$'"
check "... and 1 typed its candidate (漢)" "grep -q \"gtk-entry: text '漢'\" '$T/gtk.log'"
if [ $fails != 0 ]; then   # (for CI, where the logs are not kept)
    echo "--- IBus:"; grep -v '^$' "$T/ibus.log" 2>/dev/null | tail -20
    echo "--- its address files:"; find "$T" -path '*ibus/bus*' 2>/dev/null; ls -l /etc/machine-id /var/lib/dbus/machine-id 2>&1
    echo "--- the Text Editor:"; tail -8 "$T/te.log" 2>/dev/null
    echo "--- the GTK program:"; grep -v '^$' "$T/gtk.log" 2>/dev/null | tail -8
    echo "--- the session:"; grep -v "xkbcomp\|^> \|Warning\|Errors from\|MESA\|glamor\|cursor shape" "$S/out.txt" | grep -i "ibus\|dbus\|gsettings\|dconf\|error\|not found" | head -20
fi
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
