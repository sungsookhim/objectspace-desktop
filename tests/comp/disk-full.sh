#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Disk full (0.8 step 6), headless, in a user namespace (a 1 MB tmpfs
# folder, Small, on the desktop; skipped where no user namespaces are
# allowed): big.bin (1.5 MB) copied onto Small (Ctrl): told first that it
# will not fit; Copy anyway: the job stops when full and asks (Retry,
# Skip, Cancel); Skip: nothing half-written left in Small.
cd "$(dirname "$0")/../.."
if ! unshare -rm true 2>/dev/null; then echo "skipped: no user namespaces here (unshare -rm)"; exit 0; fi
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-full-XXXX")
cat > "$S/script" <<EOS
3 press Control_L
3.1 down 244 40 right
3.3 move 220 100 right
3.5 move 160 60 right
3.7 move 148 45 right
4 up 148 45 right
4.2 release Control_L
5.3 windows
5.5 shot $S/before.png
5.8 click 709 349
7 windows
7.2 shot $S/full.png
7.5 click 736 349
9 windows
10 quit
EOS
unshare -rm env PRE="mkdir -p \"\$T/desk/Small\" && mount -t tmpfs -o size=1m tmpfs \"\$T/desk/Small\" && head -c 1500000 /dev/urandom > \"\$T/desk/big.bin\"" \
    DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=13 tests/comp/run.sh "$S/script" \
    "sleep 9.5; ls -A \"\$T/desk/Small\" > \"\$T/small.txt\"; sleep 3" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# a dialog's title bar (the active window's colour) at the screen's middle
titlebar() { python3 -c "from PIL import Image; r,g,b = Image.open('$1').convert('RGB').getpixel((640, 224)); exit(0 if b > 100 and r < 60 else 1)"; }
check "told before it starts (a Copy dialog)" "grep -q \"window 'Copy'\" '$S/out.txt' && titlebar '$S/before.png'"
differs() { python3 -c "from PIL import Image, ImageChops; exit(0 if ImageChops.difference(Image.open('$1').convert('RGB'), Image.open('$2').convert('RGB')).getbbox() else 1)"; }
check "Copy anyway: when full, asked (Retry, Skip, Cancel: another dialog)" "titlebar '$S/full.png' && differs '$S/before.png' '$S/full.png'"
check "Skip: nothing half-written left in Small" "[ -f '$T/small.txt' ] && [ ! -s '$T/small.txt' ]"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
