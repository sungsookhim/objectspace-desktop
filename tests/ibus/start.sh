#!/bin/sh
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
# A private IBus for a compositor test (0.10 step 6), run inside the test's
# session (dbus-run-session, in tests/comp/run.sh's folder $T): IBus's
# daemon with the tests' fake engine (fake-engine.py) as its only engine,
# and IBus's own panel (ibus-ui-gtk3), started as the Objectspace session
# has it; once the fake engine is IBus's engine, runs the command given
# (IBus's daemon ends with the process that started it: so it is this
# one, the command run in its place). Logs in $T.
# usage: start.sh COMMAND [ARG...]
HERE=$(cd "$(dirname "$0")" && pwd)
export IBUS_COMPONENT_PATH="$T/ibuscomp"
mkdir -p "$IBUS_COMPONENT_PATH"
cat > "$IBUS_COMPONENT_PATH/osd-fake.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<component>
  <name>org.freedesktop.IBus.OsdFake</name>
  <description>Objectspace's tests: a fake engine</description>
  <exec>/usr/bin/python3 $HERE/fake-engine.py --ibus</exec>
  <version>1</version><author>Objectspace</author><license>MIT</license>
  <homepage>https://github.com/sungsookhim/objectspace-desktop</homepage><textdomain>osd</textdomain>
  <engines><engine>
    <name>osd-fake</name><language>ko</language><license>MIT</license><author>Objectspace</author>
    <icon></icon><layout>us</layout><longname>Fake</longname><description>Fake</description><rank>0</rank>
  </engine></engines>
</component>
XML
# the panel's list of engines (it stops without one); in the test's own settings
gsettings set org.freedesktop.ibus.general preload-engines "['osd-fake']"
gsettings set org.freedesktop.ibus.general engines-order "['osd-fake']"
ibus-daemon -r --panel=/usr/libexec/ibus-ui-gtk3 --config=disable -t refresh > "$T/ibus.log" 2>&1 &
for i in $(seq 50); do ibus list-engine > /dev/null 2>&1 && break; sleep 0.2; done
for i in $(seq 20); do
    ibus engine osd-fake > /dev/null 2>&1   # (fails on setxkbmap, with no X keyboard of its own: the engine is set)
    [ "$(ibus engine 2>/dev/null)" = osd-fake ] && break
    sleep 0.2
done
echo "ibus: engine $(ibus engine 2>/dev/null)" >> "$T/ibus.log"
exec "$@"
