#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The Remote Desktop object (0.10 step 7), headless: its password in the
# file (the keyring off), its port 5979, turned on with osdctl: keys made
# (only the user's), wayvnc started by the compositor, on this computer
# only; a VNC client (tests/vnc/rfb-client.py) logs in with TLS and the
# password, reads a window's colour, clicks it and types into it; the
# object says one is connected and the desktop logs it; a wrong password
# is refused; another program is not offered the screen or the virtual
# keyboard and pointer; view only: nothing typed arrives; turned off: the
# port closed and wayvnc's configuration (the password in it) gone.
cd "$(dirname "$0")/../.."
for need in wayvnc wayvncctl openssl; do
    command -v $need > /dev/null || { echo "skipped: no $need"; exit 0; }
done
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-remote-XXXX")
W=$PWD/build/osdctl
C=$PWD/tests/vnc/rfb-client.py
U=$(id -un)
echo "30 quit" > "$S/script"
cat > "$S/inner.sh" << EOF
#!/bin/sh
L="\$T/vnc.log"
mkdir -p "\$T/config/vnc"; printf 'pass word' > "\$T/config/vnc/password"; chmod 600 "\$T/config/vnc/password"
SSD_LIST_GLOBALS=1 $PWD/build/tests/ssd-client Alpha 3060a0 2> "\$T/alpha.log" &
sleep 3
objs=\$($W setup)
sys=\$(echo "\$objs" | python3 -c "import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdSystem']['address'])")
rdo=\$(echo "\$objs" | python3 -c "import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdRemoteDesktop']['address'])")
$W set "\$sys" keyring=0 > /dev/null
$W set "\$rdo" port=5979 > /dev/null
$W set "\$rdo" share=1 > /dev/null
sleep 4
cf=\$(ls -t "\$XDG_RUNTIME_DIR"/osd-wayvnc-*.conf 2>/dev/null | head -1)
echo "conf \$cf" >> "\$L"; echo "confmode \$(stat -c %a "\$cf" 2>/dev/null)" >> "\$L"
command -v ss > /dev/null && ss -ltn | grep ':5979 ' | sed 's/^/listen /' >> "\$L"
echo "== login" >> "\$L"
python3 $C 127.0.0.1 5979 --user $U --password 'pass word' pixel 640 330 click 640 330 type abc wait 3 >> "\$L" 2>&1 &
cl=\$!
sleep 2
echo "state \$($W get "\$rdo" state)" >> "\$L"
wait \$cl
$W settings "\$rdo" > "\$T/settings.json" 2>&1
echo "== wrong" >> "\$L"
python3 $C 127.0.0.1 5979 --user $U --password nope pixel 5 5 >> "\$L" 2>&1; echo "wrong: exit \$?" >> "\$L"
echo "== view only" >> "\$L"
$W set "\$rdo" view_only=1 > /dev/null
sleep 3
python3 $C 127.0.0.1 5979 --user $U --password 'pass word' pixel 640 330 click 640 330 type xyz wait 1 >> "\$L" 2>&1
echo "== off" >> "\$L"
$W set "\$rdo" share=0 > /dev/null
sleep 2
python3 $C 127.0.0.1 5979 --user $U --password 'pass word' pixel 5 5 >> "\$L" 2>&1; echo "off: exit \$?" >> "\$L"
echo "state \$($W get "\$rdo" state)" >> "\$L"
EOF
chmod +x "$S/inner.sh"
DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER=" SECS=34 tests/comp/run.sh "$S/script" "$S/inner.sh" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
L="$T/vnc.log"
cat "$L"
grep "sharing:" "$S/out.txt"
grep "remote desktop" "$T/shell.log"
grep "^key Alpha" "$T/alpha.log"
conf=$(sed -n 's/^conf //p' "$L")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
section() { sed -n "/^== $1/,/^== /p" "$L"; }
mode() { stat -c %a "$T/config/vnc/$1" 2>/dev/null; }
check "turned on: wayvnc started by the compositor" "grep -q 'sharing: wayvnc started$' '$S/out.txt'"
check "its keys made, only the user's" "[ \"\$(mode tls.key)\" = 600 ] && [ \"\$(mode rsa.pem)\" = 600 ] && [ -s '$T/config/vnc/tls.crt' ]"
check "its configuration only the user's" "grep -q '^confmode 600$' '$L'"
check "on this computer only" "! grep -q '^listen' '$L' || grep -q '^listen.*127.0.0.1:5979 ' '$L'"
check "logged in with TLS and the password" "section login | grep -q 'rfb: logged in' && section login | grep -q 'rfb: TLS'"
check "the window's colour read" "section login | grep -q 'rfb: pixel 640,330 3060a0'"
check "typed into the window" "grep -q '^key Alpha: a,' '$T/alpha.log' && grep -q '^key Alpha: c,' '$T/alpha.log'"
check "the object says one is connected" "grep -q '^state.*1 connected (127.0.0.1)' '$L'"
check "the desktop logged it (and Messages)" "grep -q 'remote desktop: 127.0.0.1 connected' '$T/shell.log'"
check "a wrong password refused" "grep -q '^wrong: exit 2' '$L'"
check "another program not offered the screen, keyboard or pointer" \
      "grep -q '^global wl_compositor' '$T/alpha.log' && ! grep -qE '^global (zwlr_screencopy|zwp_virtual_keyboard|zwlr_virtual_pointer)' '$T/alpha.log'"
check "view only: started again so" "grep -q 'sharing: wayvnc started (view only)' '$S/out.txt'"
check "view only: the screen read" "section 'view only' | grep -q 'rfb: pixel 640,330 3060a0'"
check "view only: nothing typed arrives" "! grep -qE '^key Alpha: [xyz],' '$T/alpha.log'"
check "turned off: the port closed" "grep -q '^off: exit 3' '$L'"
check "turned off: the object says so" "tail -1 '$L' | grep -q 'not shared'"
check "turned off: its configuration (the password) gone" "[ -n '$conf' ] && [ ! -e '$conf' ]"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error' '$T/shell.log' '$T/comp.log'"
# Its page open while sharing is turned on and off: the Now line follows
# (the self-test "remotepage" in gui/shell/selftest.c)
cat > "$S/pre.sh" << EOF
mkdir -p "\$T/config/vnc"; printf 'pass word' > "\$T/config/vnc/password"; chmod 600 "\$T/config/vnc/password"
objs=\$($W setup)
sys=\$(echo "\$objs" | python3 -c "import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdSystem']['address'])")
rdo=\$(echo "\$objs" | python3 -c "import json,sys; print(json.load(sys.stdin)['result']['objects']['OsdRemoteDesktop']['address'])")
$W set "\$sys" keyring=0 > /dev/null; $W set "\$rdo" port=5979 > /dev/null
EOF
echo "20 quit" > "$S/script2"
PRE="sh '$S/pre.sh'" DESKENV="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER= OSD_SHELL_SELFTEST=remotepage" SECS=24 \
    tests/comp/run.sh "$S/script2" "sleep 19" > "$S/out2.txt" 2>&1
T2=$(sed -n 's/^T=//p' "$S/out2.txt")
grep "selftest: remotepage" "$T2/shell.log"
check "its page open: Now follows sharing turned on" "grep -q \"remotepage: turned on: Now 'shared, no one connected', Connect to 'localhost:5979\" '$T2/shell.log'"
check "... and turned off" "grep -q \"remotepage: turned off: Now 'not shared'\" '$T2/shell.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
