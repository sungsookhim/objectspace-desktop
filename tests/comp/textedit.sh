#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# The Text Editor (0.9 step 9), headless, in its sanitizer build:
#  1. a CRLF file: typed at its end, saved (Ctrl+S): the bytes, CRLF kept;
#     undone and saved: as it was;
#  2. Find and Replace (Ctrl+F; the form stays open): Replace all, whole
#     words; saved: the bytes;
#  3. Korean through the input method (OSD_TEXTEDIT_SELFTEST=ime: "한"
#     composed, shown; "한글" committed): saved in UTF-8;
#  4. the file changed by another program: asked, Reload; typed, saved;
#  5. a Latin-1 file: read-only; Ctrl+S asks Save as (a copy in UTF-8);
#     the original untouched.
# The shots are kept with KEEP_SHOTS=DIR.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-textedit-XXXX")
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
ED="$PWD/build/osd-textedit-asan"
ENVS="OSD_NO_LAUNCHER=1 OSD_NO_GSETTINGS=1 OSD_WALLPAPER="
# keys for text typed (letters, digits, space), one every 0.05 s from $1
typekeys() {
    t=$1; shift
    printf '%s' "$*" | python3 -c "
import sys
t = float(sys.argv[1])
names = {' ': 'space', '.': 'period', ',': 'comma', '!': 'exclam'}
for ch in sys.stdin.read():
    k = names.get(ch, ch)
    if ch.isupper(): k = 'shift+' + ch.lower()
    print('%.2f key %s' % (t, k)); t += 0.05" "$t"
}
run() {   # SCRIPT SECS COMMAND
    DESKENV="$ENVS" NODESK=1 SECS=$2 env -u OSD_SESSION XDG_CONFIG_HOME="$S/cfg" tests/comp/run.sh "$1" "$3" > "$1.out" 2>&1
    T=$(sed -n 's/^T=//p' "$1.out"); [ -n "$T" ] && rm -rf "$T"
}
hex() { od -An -tx1 "$1" | tr -d ' \n'; }

# 1. typed, saved, undone
printf 'one\r\ntwo\r\n' > "$S/crlf.txt"
{ echo "3 key ctrl+End"; typekeys 3.2 "Three"; echo "3.8 key ctrl+s"; echo "4.2 shot $S/typed.png"
  echo "4.4 key ctrl+z"; echo "4.6 key ctrl+s"; echo "5 quit"; } > "$S/one"
cp "$S/crlf.txt" "$S/crlf-1.txt"
run "$S/one" 7 "'$ED' '$S/crlf.txt' 2> '$S/one.log'; sleep 30"
# (the typed state checked by a second run that does not undo)
{ echo "3 key ctrl+End"; typekeys 3.2 "Three"; echo "3.8 key ctrl+s"; echo "4.4 quit"; } > "$S/one2"
run "$S/one2" 6 "'$ED' '$S/crlf-1.txt' 2> '$S/one2.log'; sleep 30"
check "typed at the end, saved: the bytes, CRLF kept" "[ \"\$(hex '$S/crlf-1.txt')\" = \"\$(printf 'one\r\ntwo\r\nThree' | od -An -tx1 | tr -d ' \n')\" ]"
check "... undone and saved: as it was" "[ \"\$(hex '$S/crlf.txt')\" = \"\$(printf 'one\r\ntwo\r\n' | od -An -tx1 | tr -d ' \n')\" ]"

# 2. Find and Replace: "cat" with "dog", whole words (catalog kept)
printf 'cat and catalog, Cat\n' > "$S/find.txt"
{ echo "3 key ctrl+f"; typekeys 3.4 "cat"; echo "3.7 key Tab"; typekeys 3.8 "dog"
  echo "4.1 key alt+o"; echo "4.4 key alt+a"; echo "4.8 shot $S/find.png"; echo "5 windows"
  echo "5.2 key Escape"; echo "5.5 key ctrl+s"; echo "6 quit"; } > "$S/two"
run "$S/two" 8 "'$ED' '$S/find.txt' 2> '$S/two.log'; sleep 30"
check "Find and Replace: open after Replace all" "grep -q \"window 'Find and Replace - Text Editor'\" '$S/two.out'"
check "... replaced, whole words, any case; saved" "[ \"\$(cat '$S/find.txt')\" = 'dog and catalog, dog' ]"

# 3. Korean through the input method
echo "4.5 shot $S/korean.png" > "$S/three"; echo "5.5 quit" >> "$S/three"
run "$S/three" 7 "OSD_TEXTEDIT_SELFTEST=ime '$ED' '$S/korean.txt' 2> '$S/three.log'; sleep 30"
check "Korean being composed: shown at the cursor" "grep -q 'selftest ime: preedit shown' '$S/three.log'"
check "... committed and saved in UTF-8" "[ \"\$(cat '$S/korean.txt' 2>/dev/null)\" = '한글' ]"

# 4. changed by another program: Reload, typed, saved
printf 'mine\n' > "$S/disk.txt"
{ echo "4.5 shot $S/disk.png"; echo "4.7 windows"; echo "5 key Return"; echo "5.4 key ctrl+End"; typekeys 5.6 "Z"
  echo "6 key ctrl+s"; echo "6.5 quit"; } > "$S/four"
run "$S/four" 8 "'$ED' '$S/disk.txt' 2> '$S/four.log' & sleep 3.5; printf 'theirs\n' > '$S/disk.txt'; sleep 30"
check "changed by another program: asked" "grep -q \"window 'Text Editor'\" '$S/four.out'"
check "... Reload: theirs read, then typed and saved" "[ \"\$(cat '$S/disk.txt')\" = \"\$(printf 'theirs\nZ')\" ]"

# 5. Latin-1: read-only; Ctrl+S: Save as, a copy in UTF-8
printf 'Caf\351\n' > "$S/latin.txt"
{ echo "3 windows"; typekeys 3.2 "x"; echo "3.5 shot $S/latin.png"; echo "3.8 key ctrl+s"; echo "4.3 key Return"; echo "5 quit"; } > "$S/five"
run "$S/five" 7 "'$ED' '$S/latin.txt' 2> '$S/five.log'; sleep 30"
check "a Latin-1 file: read-only (its title)" "grep -q \"window 'latin.txt - Text Editor (read-only)'\" '$S/five.out'"
check "... typing refused; the original untouched" "[ \"\$(hex '$S/latin.txt')\" = '436166e90a' ]"
check "... Save as: a copy in UTF-8" "[ \"\$(cat '$S/latin-utf8.txt' 2>/dev/null)\" = 'Café' ]"

check "no sanitizer reports" "! grep -q 'Sanitizer\|runtime error' '$S'/*.log"
[ -n "$KEEP_SHOTS" ] && cp "$S"/*.png "$KEEP_SHOTS"/ 2>/dev/null
rm -rf "$S"
echo "$fails failed"
[ $fails = 0 ]
