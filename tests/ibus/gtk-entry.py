#!/usr/bin/python3
# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Sungsoo Khim
"""A GTK 3 program for the tests (0.10 step 6): a window with one entry,
which has the keyboard; logs the entry's text as it changes. With
GTK_IM_MODULE=ibus, GTK's IBus module tells IBus where the entry is."""
import sys

import gi

gi.require_version("Gtk", "3.0")
from gi.repository import Gtk  # noqa: E402

win = Gtk.Window(title="GTK Entry")
win.set_default_size(360, 80)
entry = Gtk.Entry()
box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, margin=12)
box.pack_start(entry, False, False, 0)
win.add(box)
entry.connect("changed", lambda e: print("gtk-entry: text '%s'" % e.get_text(), file=sys.stderr, flush=True))
win.connect("destroy", Gtk.main_quit)
win.show_all()
entry.grab_focus()
Gtk.main()
