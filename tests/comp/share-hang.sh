#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# A share that stops answering (0.9 step 7), headless: a window open on a
# share (a gvfs folder, OSD_GVFS_DIR) when its server stops answering
# (OSD_SHARE_HANG: every look at it waits while the file is there; the
# limit 2 s), and again when its looks fail at once with an input/output
# error (GNOME's shares, the owner's VM): its status line says "Not
# answering"; the server answering again, the line cleared and the folder
# read again (a file made meanwhile shown). The shots are kept with
# KEEP_SHOTS=DIR.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-sharehang-XXXX")
SHARE="smb-share:server=filer,share=projects"
export OSD_GVFS_DIR="$S/gvfs" OSD_NET_NO_XATTR=1 OSD_NET_POLL_MS=1000 OSD_SHARE_HANG="$S/hang" OSD_SHARE_LIMIT_MS=2000
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
# measures: the status line's text (dark pixels, 106..400 x 408..424: "Not
# answering" is wider than "1 object"/"2 objects"); later.txt's title (dark
# pixels at 222..282 x 184..200, in the second place)
dark() { python3 -c "
from PIL import Image
im = Image.open('$S/$1.png').convert('RGB')
print(sum(1 for x in range($2, $3) for y in range($4, $5) if sum(im.getpixel((x, y))) < 200))"; }
for mode in hang error; do
    rm -rf "$S/gvfs"
    mkdir -p "$S/gvfs/$SHARE"
    echo plan > "$S/gvfs/$SHARE/plan.txt"
    cat > "$S/script" <<EOS
3.5 shot $S/$mode-before.png
9 shot $S/$mode-hung.png
13 shot $S/$mode-back.png
13.5 quit
EOS
    # the window on the share at 100,80 (500x350), opened at login; the
    # server stops answering at 4 s (hang: the looks wait; error: they fail
    # at once), answers again at 10 s
    PRE="printf 'F\t%s\t0\t500\t350\t100\t80\t0\n' '$S/gvfs/$SHARE' > \"\$T/state/open-windows\"" \
    DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=16 \
        env -u OSD_SESSION tests/comp/run.sh "$S/script" "sleep 4; echo $mode > '$S/hang'; sleep 3; echo made > '$S/gvfs/$SHARE/later.txt'; sleep 3; rm -f '$S/hang'; sleep 30" > "$S/out.txt" 2>&1
    T=$(sed -n 's/^T=//p' "$S/out.txt")
    grep -q "is not answering" "$T/osdd.log" 2>/dev/null && said=1 || said=0
    b=$(dark $mode-before 106 400 408 424); h=$(dark $mode-hung 106 400 408 424); a=$(dark $mode-back 106 400 408 424)
    l0=$(dark $mode-hung 222 282 184 200); l1=$(dark $mode-back 222 282 184 200)
    echo "  $mode: status text: before $b, not answering $h, back $a; later.txt: not answering $l0, back $l1"
    check "$mode: the server stopped answering: the share not answering (osdd's log)" "[ $said = 1 ]"
    check "$mode: ... the window's status line says so (Not answering)" "[ $h -gt \$(( $b + 40 )) ]"
    check "$mode: answering again: the line cleared, the folder read again (later.txt shown)" "[ $a -lt \$(( $h - 40 )) ] && [ $l0 -lt 20 ] && [ $l1 -gt 40 ]"
    [ -n "$T" ] && rm -rf "$T"
done
[ -n "$KEEP_SHOTS" ] && cp "$S"/*.png "$KEEP_SHOTS"/ ; rm -rf "$S"
echo "$fails failed"
[ $fails = 0 ]
