#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Dialogs (0.9 step 5), headless, against a running desktop, through
# osd ask: a question (its green icon; Alt+K chooses Keep both), a warning
# (yellow; Enter chooses the default), an error (red; Alt+D opens Details:
# the dialog taller, the server's words in a white box; Escape: Cancel),
# information (blue; Enter: OK), and a question in the scheme Modern (the
# Pipe). The shots are kept with KEEP_SHOTS=DIR.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-dialogs-XXXX")
W="$PWD/build/osd"
C="$PWD/build/osdctl"
cat > "$S/script" <<EOS
5 shot $S/question.png
5.5 key alt+k
7 shot $S/warning.png
7.5 key Return
9 shot $S/error.png
9.5 key alt+d
10.5 shot $S/details.png
11 key Escape
13 shot $S/info.png
13.5 key Return
17 shot $S/modern.png
17.5 key Return
19 quit
EOS
cat > "$S/cmd.sh" <<EOS
W='$W'; S='$S'
sleep 3
\$W ask "\$(printf 'Replace plan.txt?\nReports already has a plan.txt, changed later than this one.')" Replace "Keep both" Skip Cancel > "\$S/a1.txt" 2>&1
sleep 0.5
\$W ask --warning "\$(printf 'The copy will not fit on USB stick.\nIt needs 4.2 GB and 1.1 GB is free.')" "Copy anyway" Cancel > "\$S/a2.txt" 2>&1
sleep 0.5
\$W ask --error --details "gio: smb://fileserver/projects: Failed to mount Windows share: Permission denied" \\
    "\$(printf 'The share could not be connected.\nThe server refused the password.')" Retry Cancel > "\$S/a3.txt" 2>&1
sleep 0.5
\$W ask --info "3 objects were copied to Reports." > "\$S/a4.txt" 2>&1
pal=\$('$C' setup | python3 -c "import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdSchemePalette']['address'])")
'$C' set "\$pal" 'scheme=Modern' > /dev/null
sleep 1.5
\$W ask "Replace plan.txt?" Replace Cancel > "\$S/a5.txt" 2>&1
sleep 60
EOS
env -u OSD_SESSION DESKENV="OSD_NO_GSETTINGS=1 OSD_NO_LAUNCHER=1 OSD_WALLPAPER=" SECS=21 tests/comp/run.sh "$S/script" "sh '$S/cmd.sh'" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# pixels of a colour in a shot (the icons' colours, give or take rounding)
count() { python3 -c "
from PIL import Image
im = Image.open('$1').convert('RGB')
c = tuple(int('$2'[i:i + 2], 16) for i in (0, 2, 4))
print(sum(1 for p in im.get_flattened_data() if max(abs(p[i] - c[i]) for i in range(3)) <= 2))" 2>/dev/null || echo 0; }
q=$(count "$S/question.png" 3da84a); w=$(count "$S/warning.png" f2c42b); e=$(count "$S/error.png" d13b30)
i=$(count "$S/info.png" 3b6bd1); m=$(count "$S/modern.png" 3da84a)
w0=$(count "$S/error.png" ffffff); w1=$(count "$S/details.png" ffffff)
echo "  icons: question $q, warning $w, error $e, information $i, Modern's question $m; white: $w0 -> $w1 with Details"
check "a question: its green icon; Alt+K chose Keep both" "[ $q -gt 200 ] && [ \"\$(cat '$S/a1.txt')\" = 'Keep both' ]"
check "a warning: its yellow icon; Enter chose the default (Copy anyway)" "[ $w -gt 150 ] && [ \"\$(cat '$S/a2.txt')\" = 'Copy anyway' ]"
check "an error: its red icon; Alt+D: Details opened (the server's words in a box); Escape: Cancel" \
    "[ $e -gt 200 ] && [ $w1 -gt \$(( $w0 + 3000 )) ] && [ \"\$(cat '$S/a3.txt')\" = Cancel ]"
check "information: its blue icon; Enter: OK" "[ $i -gt 200 ] && [ \"\$(cat '$S/a4.txt')\" = OK ]"
check "the scheme Modern (the Pipe): the dialog drawn, answered" "[ $m -gt 200 ] && [ \"\$(cat '$S/a5.txt')\" = Replace ]"
[ -n "$T" ] && rm -rf "$T"
[ -n "$KEEP_SHOTS" ] && cp "$S"/*.png "$KEEP_SHOTS"/ ; rm -rf "$S"
echo "$fails failed"
[ $fails = 0 ]
