# Writing an Objectspace plug-in

A plug-in adds classes to Objectspace: new kinds of objects, or new behaviour for
existing ones. It runs in its own sandboxed process (`osd-plughost`: no
network, files limited to the system's libraries, the plug-in and its data
folder), and a call that takes longer than 2 seconds falls back to the
parent class's behaviour. See `docs/object-properties-design.md`, 2.7.

## Start

```
osdctl plugin new MyNotes OsdDataFile     # a folder MyNotes/ with a skeleton
cd MyNotes && make && make install       # into ~/.config/objectspace/plugins
```

Log out and in again (or restart `osdd`): `osdctl stats` lists it under
`plugins`.

## What a class declares (its `.osdi`)

```
class OsdImageFile : OsdDataFile
version 1.0
types image/png, image/jpeg, image/*      # data files of these types are its objects
property rating : choice "none,1,2,3,4,5" = none page Image label Rating
event image.rated                         # an event of its own (on:image.rated actions)
override osdModifyPopupMenu                # its code, in its host
override osdMenuItemSelected
classoverride osdclsQueryTitle
```

- **Properties** are kept by Objectspace: they appear on the object's notebook,
  can be set with setup strings (`osdctl set FILE 'rating=4'`), and for
  all objects of the class or a type through Class... (`class:OsdImageFile`),
  with no code. Its own code reads them from the object's state
  (`osd_state_get_str(self, "OsdImageFile", "rating", &v)`) and changes
  them with `osd_state_put_str`: the changes go back to Objectspace.
- **Methods** it overrides run in its host: menus, menu choices, settings
  pages of its own, setters named on its fields.
- The full grammar is at the top of `osdc.py`; the built-in classes'
  interfaces are in `classes/` here.

The sample (`sample/`) is a complete plug-in: `make OSD_SDK=.. OSD_INC=...`.

## Preview plug-ins (0.9)

A second kind: a plug-in that plays or shows a file where Objectspace
previews it (the Column view's details and the Gallery view's big one), in
place of its picture. Objectspace's own plays sounds and videos through
GStreamer (`osd-gstreamer`).

It is a shared library and a description beside it, in
`~/.config/objectspace/plugins/preview/` (or the installed folder,
`/usr/lib64/objectspace/plugins/preview/`):

```
# MyViewer.preview
[Preview]
Name=My viewer
Types=application/x-my-format;image/x-other
```

The library exports `osd_preview_v1` (`osd_preview.h`, installed with the
headers): `open()` with the file's path and the room it has, then `play()`,
`pause()`, `seek()` and `close()` as the user asks. It sends pictures with
`osd_preview_frame()` (32-bit BGRx), where it is with `osd_preview_state()`,
facts shown among the file's details with `osd_preview_info()` (`length`),
and `osd_preview_failed()` when it cannot go on. Nothing plays until
`play()`: `open()` shows the file's first picture.

```
cc -fPIC -shared -I/usr/include/objectspace -o MyViewer.so MyViewer.c
```

Each file shown gets a process of its own (`osd-plughost --preview`),
sandboxed: no network; it can read the system's libraries, its own folder
and the one file, and write only its data folder (`$OSD_PREVIEW_DATA`).
If it crashes, the file's own picture comes back, with "Not played".
Which one previews a type (the first installed that takes it, or none) is
chosen on the type's **Association** page, **Preview with**.
