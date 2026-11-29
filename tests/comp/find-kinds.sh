#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Find by kind (0.8 step 8), headless: Ctrl+Shift+F on the desktop, Type
# Shadows (by the keyboard): the desktop's three shadows (central objects:
# My System, Trash Can, Programs) found, titled as the desktop shows them,
# typed Shadow, without a size or a date.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-fkinds-XXXX")
cat > "$S/script" <<EOS
2.5 click 600 400
3 key ctrl+shift+f
4.5 key Tab
4.6 key Tab
4.7 key Tab
4.9 key Down
5 key Down
5.1 key Down
5.2 key Down
6.3 windows
6.5 shot $S/find.png
7 quit
EOS
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=10 tests/comp/run.sh "$S/script" true > "$S/out.txt" 2>&1
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# a result row drawn: text in its Title cell (the rows at 297, 317, 337, 357)
row() { python3 -c "
from PIL import Image
im = Image.open('$S/find.png').convert('RGB')
n = sum(1 for x in range(360, 500) for y in range($1 - 6, $1 + 6) if sum(im.getpixel((x, y))) < 450)
exit(0 if (n > 20) == ($2 == 1) else 1)"; }
check "the Find window" "grep -q \"window 'Find\" '$S/out.txt'"
check "Shadows: the desktop's three found" "row 297 1 && row 317 1 && row 337 1 && row 357 0"
echo "$fails failed ($S)"
[ $fails = 0 ]
