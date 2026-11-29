#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Network resources as templates (0.8 step 10, the owner's), headless:
# Templates (a link to it on the desktop) shows Windows share, SFTP
# server, WebDAV folder and NFS export with the network share's icon;
# Windows share dragged out onto the desktop asks for its address
# (Connect to a share), smb:// filled in (tests/network: the address,
# the connection and its shadow where it was dropped).
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-nettpl-XXXX")
# Templates (150,40) opens at 320,106: Windows share at 520,295.
cat > "$S/script" <<EOS
2.5 dclick 150 40
4 shot $S/templates.png
4.2 down 520 295 right
4.4 move 400 500
4.6 move 200 600
4.8 up 200 600 right
6 windows
6.3 shot $S/asked.png
6.8 quit
EOS
PRE="ln -s \"\$T/templates\" \"\$T/desk/Templates\"" DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=10 \
    tests/comp/run.sh "$S/script" true > "$S/out.txt" 2>&1
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# the network share's icon: its blue globe (in Windows share's icon, 497..545, 270..315)
globe() { python3 -c "
from PIL import Image
im = Image.open('$S/templates.png').convert('RGB')
exit(0 if sum(1 for x in range(497, 545) for y in range(270, 315) if (lambda p: p[2] > 150 and p[0] < 120)(im.getpixel((x, y)))) > 10 else 1)"; }
check "the network resources' templates, a share's icon" "globe"
check "Windows share dragged out: its address asked" "grep -q \"window 'Connect to a share'\" '$S/out.txt'"
echo "$fails failed ($S)"
[ $fails = 0 ]
