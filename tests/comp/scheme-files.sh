#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# Schemes as files (0.11 step 6), headless, in the Objectspace session:
# a hand-written .osdscheme (five lines: a base, a colour, a size out of
# range, an unknown key) dropped on the Schemes folder (the shell's
# self-test "schemedrop"): the Scheme Editor opens it as a new scheme,
# the two bad lines named, the rest from its base (Dark); with a .txt in
# the same drop nothing is imported. Ctrl+S (its name asked, "Rust"
# kept): saved, listed. A scheme's menu has Export...; the editor started
# as it starts it (--scheme Rust --export) asks where, Enter: the file (base dark: its face is)
# written, every property in it, and read back the same scheme.
cd "$(dirname "$0")/../.."
S=$(mktemp -d "${TMPDIR:-/tmp}/osd-schfiles-XXXX")
W="$PWD/build/osdctl"
fails=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fails=$((fails + 1)); fi; }
printf '# by hand\ntitle=Rust\nbase=dark\nface=#B7410E\nfont_px=99\nsparkle=yes\n' > "$S/rust.osdscheme"
cat > "$S/script" <<EOS
11 windows
11.5 key ctrl+s
12.4 key Return
13.5 windows
18.5 key Return
19.5 windows
21 quit
EOS
SCH="python3 -c \"import json,sys; [print('%s|%s|%s' % (s['title'], s['address'], s['values'])) for s in json.load(sys.stdin)['result']['schemes']]\""
DESKENV="OSD_NO_LAUNCHER=1 OSD_WALLPAPER= GSETTINGS_BACKEND=keyfile OSD_SESSION=1 OSD_SHELL_SELFTEST=schemedrop OSD_SELFTEST_SCHEME=$S/rust.osdscheme OSD_DEBUG_DND=1 OSD_DEBUG_SCHEMEEDIT=1" \
    SECS=24 tests/comp/run.sh "$S/script" \
    "sleep 14.5; '$W' setup | $SCH > \"\$T/schemes.txt\"; r=\$(grep '^Rust|' \"\$T/schemes.txt\" | cut -d'|' -f2); '$W' menu \"\$r\" > \"\$T/menu.txt\" 2>&1;
     mkdir -p \"\$T/home\"; HOME=\"\$T/home\" OSD_DEBUG_SCHEMEEDIT=1 '$PWD/build/osd-schemeedit-asan' --scheme Rust --export 2> \"\$T/se2.log\" &
     sleep 8" > "$S/out.txt" 2>&1
T=$(sed -n 's/^T=//p' "$S/out.txt")
grep -E "schemedrop|scheme imported|schemeedit: (imported|made|exported)" "$T/shell.log" "$T/se2.log" | sed "s|$T/||"
check "dropped on the Schemes folder: imported (the editor started on it)" "grep -q 'dnd: scheme imported: $S/rust.osdscheme' '$T/shell.log'"
check "... once only (with a .txt in the drop: nothing imported)" "[ \$(grep -c 'dnd: scheme imported' '$T/shell.log') = 1 ]"
check "the editor: Rust, a new scheme, the bad lines named" "grep -q \"imported 'Rust' from .*passed over: font_px (99), sparkle\" '$T/shell.log'"
check "Ctrl+S, the name kept: Rust saved" "grep -q \"made .* 'Rust': saved\" '$T/shell.log'"
check "... listed: its face, the rest Dark's (Dark's text, font size 13)" "grep -q '^Rust|.*face=#b7410e;' '$T/schemes.txt' && grep '^Rust|' '$T/schemes.txt' | grep -q 'text=#e6e6e6;' && grep '^Rust|' '$T/schemes.txt' | grep -q 'font_px=13;'"
check "a scheme's menu: Export..." "grep -q 'Export' '$T/menu.txt'"
F="$T/home/Rust.osdscheme"
check "--export, Enter: written to ~/Rust.osdscheme" "[ -s '$F' ] && grep -q 'exported $F: ok' '$T/se2.log'"
check "... its first lines: what it is, the title, the base" "[ \"\$(head -3 '$F' | tr '\\n' '|')\" = '# Objectspace scheme 1|title=Rust|base=dark|' ]"
check "... every property in it (42)" "[ \$(tail -n +4 '$F' | grep -c '=') = 42 ]"
# read back: the same values as the scheme saved (the service's, in its order)
same=$(python3 - "$F" "$T/schemes.txt" << 'PY'
import sys
f = dict(l.rstrip('\n').split('=', 1) for l in open(sys.argv[1]) if '=' in l and not l.startswith('#'))
for l in open(sys.argv[2]):
    t, a, v = l.rstrip('\n').split('|', 2)
    if t == 'Rust':
        s = dict(kv.split('=', 1) for kv in v.split(';') if '=' in kv)
        diff = [k for k in s if f.get(k) != s[k]]
        print('same' if not diff else 'differs: ' + ','.join(diff))
PY
)
echo "the file against the scheme: $same"
check "... the file holds the scheme as saved" "[ '$same' = same ]"
check "no sanitizer errors" "! grep -qE 'ERROR: AddressSanitizer|runtime error|LeakSanitizer' '$T/shell.log' '$T/se2.log' '$T/comp.log'"
echo "$fails failed ($S, logs: $T)"
[ $fails = 0 ]
