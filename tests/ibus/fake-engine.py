#!/usr/bin/python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""A fake IBus engine for the tests (0.10 step 6): "h" starts composing
(the preedit "h") and shows three candidates, as Hangul's Hanja list does;
1, 2 or 3 (or Return: the first) commits one; Escape cancels; other keys
pass. "g" composes a Hangul syllable, two cells wide in a terminal (the
preedit "가", no candidates); Return commits it, Escape cancels. (0.12) It has a mode, as ibus-hangul's: the
property InputMode, its symbol 한 (or EN after "m"; "m" again: 한), told
at focus in (RegisterProperties) and when it changes (UpdateProperty).
Run by ibus-daemon through tests/ibus/osd-fake.xml (made by the
test, IBUS_COMPONENT_PATH) with --ibus."""
import sys

import gi

gi.require_version("IBus", "1.0")
from gi.repository import GLib, IBus  # noqa: E402

CANDIDATES = ["漢", "韓", "閑"]


class FakeEngine(IBus.Engine):
    __gtype_name__ = "OsdFakeEngine"

    def __init__(self):
        super().__init__()
        self.composing = False
        self.table = IBus.LookupTable.new(9, 0, True, True)
        for c in CANDIDATES:
            self.table.append_candidate(IBus.Text.new_from_string(c))
        self.hangul = True
        self.mode = self.mode_prop()
        self.props = IBus.PropList()
        self.props.append(self.mode)

    def mode_prop(self):
        sym, label = ("한", "Hangul") if self.hangul else ("EN", "English")
        return IBus.Property(key="InputMode", prop_type=IBus.PropType.NORMAL, label=IBus.Text.new_from_string(label),
                             symbol=IBus.Text.new_from_string(sym), tooltip=IBus.Text.new_from_string("Switch the mode"),
                             sensitive=True, visible=True, state=IBus.PropState.UNCHECKED)

    def do_focus_in(self):
        self.register_properties(self.props)

    def show(self):
        self.update_preedit_text(IBus.Text.new_from_string("h"), 1, True)
        self.update_lookup_table(self.table, True)

    def finish(self, text):
        self.composing = False
        self.hide_lookup_table()
        self.update_preedit_text(IBus.Text.new_from_string(""), 0, False)
        if text:
            self.commit_text(IBus.Text.new_from_string(text))

    def do_process_key_event(self, keyval, keycode, state):
        if state & IBus.ModifierType.RELEASE_MASK:
            return False
        if not self.composing:
            if keyval == IBus.KEY_m and not state & (IBus.ModifierType.CONTROL_MASK | IBus.ModifierType.MOD1_MASK):
                self.hangul = not self.hangul
                self.mode.set_symbol(IBus.Text.new_from_string("한" if self.hangul else "EN"))
                self.mode.set_label(IBus.Text.new_from_string("Hangul" if self.hangul else "English"))
                self.update_property(self.mode)
                print("fake-engine: mode %s" % ("한" if self.hangul else "EN"), file=sys.stderr, flush=True)
                return True
            if keyval == IBus.KEY_h and not state & (IBus.ModifierType.CONTROL_MASK | IBus.ModifierType.MOD1_MASK):
                self.composing = True
                self.show()
                return True
            if keyval == IBus.KEY_g and not state & (IBus.ModifierType.CONTROL_MASK | IBus.ModifierType.MOD1_MASK):
                self.composing = "가"
                self.update_preedit_text(IBus.Text.new_from_string("가"), 1, True)
                return True
            return False
        if self.composing == "가":
            if keyval in (IBus.KEY_Return, IBus.KEY_KP_Enter):
                self.finish("가")
            elif keyval == IBus.KEY_Escape:
                self.finish("")
            return True
        if keyval in (IBus.KEY_1, IBus.KEY_2, IBus.KEY_3):
            self.finish(CANDIDATES[keyval - IBus.KEY_1])
        elif keyval in (IBus.KEY_Return, IBus.KEY_KP_Enter):
            self.finish(CANDIDATES[0])
        elif keyval == IBus.KEY_Escape:
            self.finish("")
        return True

    def do_focus_out(self):
        if self.composing:
            self.finish("")

    def do_set_cursor_location(self, x, y, w, h):
        print("fake-engine: cursor at %d,%d %dx%d" % (x, y, w, h), file=sys.stderr, flush=True)


def main():
    IBus.init()
    bus = IBus.Bus()
    if not bus.is_connected():
        print("fake-engine: no IBus", file=sys.stderr)
        return 1
    factory = IBus.Factory.new(bus.get_connection())
    factory.add_engine("osd-fake", FakeEngine.__gtype__.name)
    if "--ibus" in sys.argv:
        bus.request_name("org.freedesktop.IBus.OsdFake", 0)
    loop = GLib.MainLoop()
    bus.connect("disconnected", lambda *a: loop.quit())
    loop.run()
    return 0


if __name__ == "__main__":
    sys.exit(main())
