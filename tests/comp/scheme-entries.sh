#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Where the Scheme Editor opens from (0.11 step 7), headless, in the
# Objectspace session (the shell's self-test "schemeentries"): System
# Setup holds the Scheme Editor (a shadow of its desktop entry, made once
# by osdd: titled and drawn as its entry); the
# Schemes folder's icon has New scheme... (the editor, a new scheme from
# three colours); the Scheme Palette's has Edit scheme... (the editor on
# the scheme in use, Classic: a copy); the program object opened: the
# editor (a new scheme). A scheme's own menu: Edit, Export... (osd menu).
# The Programs folder holds Objectspace's own programs (a session from the
# build tree: the build's entries, make session's) in their categories.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-schentries-XXXX")
W="$PWD/build/osdctl"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
printf '16 windows\n17 quit\n' > "$S/script"
DESKENV="OSD_NO_LAUNCHER=1 OSD_WALLPAPER= GSETTINGS_BACKEND=keyfile OSD_SESSION=1 OSD_SHELL_SELFTEST=schemeentries OSD_DEBUG_SCHEMEEDIT=1" \
    SECS=20 tests/comp/run.sh "$S/script" \
    "sleep 6; for c in setup Programs/Accessories Programs/Graphics Programs/Settings Programs/System; do
       case \$c in Programs/*) c=\"\$T/xdg/data/objectspace/\$c\";; *) c=\"\$T/\$c\";; esac; echo \"== \$(basename \"\$c\")\";
       '$W' list \"\$c\" 0 80 details | python3 -c \"import json,sys; [print(i.get('title') or i.get('name')) for i in json.load(sys.stdin)['result']['items']]\"; done > \"\$T/lists.txt\" 2>&1;
     cl=\$('$W' setup | python3 -c \"import json,sys; print([s['address'] for s in json.load(sys.stdin)['result']['schemes'] if s['title'] == 'Dark'][0])\"); '$W' menu \"\$cl\" > \"\$T/menu.txt\" 2>&1; sleep 9" \
    > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
grep "selftest: schemeentries" "$T/shell.log"
win() { sed -n '/windows now/,$p' "$S/out.txt" | grep -c "window '$1'"; }
echo "windows: new $(win 'New scheme - Scheme Editor'), Classic's copy $(win 'Classic (copy) - Scheme Editor')"
check "System Setup holds the Scheme Editor (and Schemes, the Scheme Palette)" "grep -q 'in System Setup: Schemes 1, Scheme Palette 1, Scheme Editor 1' '$T/shell.log'"
sec() { sed -n "/^== $1\$/,/^==/p" "$T/lists.txt"; }
check "... a shadow titled Scheme Editor (no file of its own)" "sec setup | grep -qx 'Scheme Editor' && [ ! -e \"$T/setup/Scheme Editor.desktop\" ]"
check "the Programs folder: Text Editor, Icon Editor, Scheme Editor, Command Prompt" "sec Accessories | grep -qx 'Text Editor' && sec Graphics | grep -qx 'Icon Editor' && sec Settings | grep -qx 'Scheme Editor' && sec System | grep -qx 'Command Prompt'"
check "the Schemes folder's menu: New scheme..." "grep -q 'menu item 82: New scheme...' '$T/shell.log'"
check "the Scheme Palette's menu: Edit scheme..." "grep -q 'menu item 83: Edit scheme...' '$T/shell.log'"
# (the program object is started by osdd: its editor's log is not the shell's)
check "New scheme... and the program object: the editor, a new scheme (twice)" "grep -q \"new 'New scheme' from three colours\" '$T/shell.log' && [ \$(win 'New scheme - Scheme Editor') = 2 ]"
check "Edit scheme...: the editor on the scheme in use (Classic: a copy)" "[ \$(win 'Classic (copy) - Scheme Editor') = 1 ]"
check "a scheme's menu: Edit, Export..." "grep -q 'Edit' '$T/menu.txt' && grep -q 'Export' '$T/menu.txt'"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$T/shell.log' '$T/comp.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
