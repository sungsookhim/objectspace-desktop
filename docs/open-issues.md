# Open issues

Known problems and gaps found while building and trying the GUI (G2–G5), as of 2026-11-21; gathered with the deferred work in [roadmap.md](roadmap.md). Each says where it showed up and what is planned. Fixed items move to the change log of the design document they belong to.

## Reported by hand (trying the desktop and folder windows)

- *Fixed in G4:* the Window List (Ctrl+Esc, the desktop's menu) brings minimized windows back. Was: **Recalling minimized windows is awkward.** A minimized window disappears, as in OS/2, but getting it back means GNOME's Activities overview (top left), which does not feel like OS/2. OS/2 had the window list (Ctrl+Esc or both mouse buttons on the desktop) and the Minimized Window Viewer. Both are planned for G4 (window list, launch bar, minimized window viewer); consider moving the window list forward. In a GNOME session the window events come through the `wps@wps-linux` extension.
- **The desktop has no status line**, so messages a folder window shows there ("Moved to the trash: 2 objects", errors such as "Cannot delete: ...") are not shown on the desktop. Needs a place: a transient message, or a notification.
- **The desktop's pop-up menu is the folder's own.** OS/2's desktop menu adds Lockup now, Shut down, System setup and the like; not there yet.

- **Other programs keep GNOME's look.** Programs started from WPS work, but look like GNOME, not like WPS. The goal is that they follow WPS's visual cues too. Two parts:
  - *Window frames*: already planned for stage 2 (gui-design.md: the WPS session's compositor draws our frames for every program that accepts server-side decorations; GTK 4 / libadwaita programs draw their own title bars, left as they are by default, with a per-program setting to put our frame around them). In stage 1 (inside GNOME) GNOME draws the frames.
  - *Contents* (controls, menus, scroll bars, icons, cursors, fonts, colours): not designed yet. Likely pieces: a WPS GTK 3 theme; a stylesheet for GTK 4 and libadwaita (which allow only limited theming: colours, accent, some CSS through `~/.config/gtk-4.0/gtk.css`); a Qt style (a Kvantum theme or a Qt style plug-in); a WPS icon theme and cursor theme; fonts and colours through the GNOME settings WPS already shares. All of it driven by the scheme objects (G3), so changing the WPS scheme changes the programs too. To be decided: how far to go with libadwaita programs, which resist theming by design.

## Desktop and GNOME (stage 1)

- **The Background page works but is not yet intuitive** (the owner's check of 0.3 step 3, 2026-11-22: "knobs are there", good enough for now). To polish later:
  - An empty colour swatch looks white, while the desktop shows OS/2's teal without a colour: the swatch should show what is used (or a "none" mark).
  - The picture's field shows a path: a small preview of the picture would read better.
  - Colours by dragging from a Colour Palette (roadmap, for later).
- **An extra icon at a new user's first start** (seen once on the VM with the 0.2.0 RPM: four icons, then the three defaults). Not reproduced headless: `tests/gui/selftest.sh first` (with `SHELL_ARGS=--desktop`) records the desktop's icons through a first start and reports the most seen; three runs, with and without a Templates folder, went from none to the three defaults. wpsd's listing goes from empty to the three at once.
- **Primary monitor only.** The desktop covers the primary monitor's work area; other monitors show GNOME's own background. One desktop window per monitor (or one spanning them) is needed.
- **Without the extension** the desktop is an ordinary full-screen window: it covers other windows when clicked and is in Alt+Tab.
- **The desktop once ended by itself** about 10 s after starting (exit status 0) in the nested session; the extension restarted it. Not seen since. `try-desktop.sh` sets `WPS_UI_DEBUG_EXIT=1`, so the next occurrence logs why the main loop ended.
- **Toolkit: a scroll layer that covers a whole surface stops its frame callbacks in Mutter** (Mutter holds the callbacks of a surface its subsurface hides). The desktop avoids it by drawing without a scroll layer; the general fix is to take frame timing from the layer when it covers the window.
- **Programs started by wpsd get no activation token**, so GNOME may open them behind the active window or without focus. The shell should pass an xdg-activation token with `open` (as it now passes its display).
- **One process per desktop.** Folder windows opened from the desktop live in the desktop's process; `wps-shell FOLDER` started separately is another process, so "one window per folder and view" does not hold across the two. Later: a second `wps-shell` hands its request to the running one.
- **Self-tests on a real session need their windows visible**: GNOME sends no frame callbacks to windows it does not show (behind a maximized window, or during the overview), and the frame-driven self-tests then stall. The desktop self-test runs in the headless GNOME instead (`SELFTEST=desktop tests/gnome/run.sh`).

## Opening and in-use emphasis

- **To do (the goal, agreed 2026-11-20): icon titles as OS/2 lays them out.** Now (the first step): titles wrap at spaces and line breaks onto two lines in a fixed cell, and a selected icon's whole title is shown over its neighbours. OS/2's way: the whole title always, on as many lines as it needs, each row of the icon grid as tall as its tallest title (and Arrange spacing to suit), so long names never overlap. Needs the icon layout (gui/shell/layout.c, hit testing, arrange) to work with rows of varying height.

- **To do (deferred by the user, 2026-11-20): details view sorting and columns.** Clicking a column heading sorts by it (again: reversed); which columns show is set globally (System Setup) and per folder (its Settings notebook). Sorting belongs in wpsd (rows are paged and the listing is shared by every window on a folder). Open choices: a sort kept per folder (OS/2's Sort page, "Always maintain sort order", also used by Arrange) or per window only; OS/2's column set (Icon, Title, Object class, Name, Size, Last write, Last access, Created, Flags) or today's plus Type.

- **Programs that hand the file to an instance already running** (most single-window GNOME apps, Firefox) exit at once, so the file shows as open only for a moment unless the program writes a lock file.
- **Types with no default application** still go through `xdg-open`, untracked.
- **Text-mode or not is guessed** from the ELF dynamic section: programs that load their window library at run time (some Rust and Go programs) get a terminal window they do not need; scripts always get one, even those that only start a GUI program. OS/2 had a per-program "Program type" setting; add it to program settings.
- **Done (2026-11-20): dropping objects on a program opens them with it** (folder windows, the desktop, LaunchPad buttons): `%F`/`%U` take every file, `%f`/`%u` too when several are dropped (most programs accept them), no field code: after the command; an executable gets them as arguments. A program takes only what it opens (gui/shell/mime.c: its desktop entry's MimeType, a file's type by shared-mime-info's globs, subclasses such as text/x-csrc of text/plain; no MimeType: files only if its Exec has a field code; an executable: any); otherwise the drop is refused while dragging (from WPS) or at the drop (from other programs), and nothing moves.
- **A text-mode program's window closes when it ends**, so a script that prints and exits flashes by. OS/2's program setting "Close window on exit" belongs with the above.
- **The terminal is chosen by `WPS_TERMINAL`** (or the first installed); it should be a setting of the System object.
- **Lock files are listed as icons** (`.~lock.NAME#`, `.NAME.swp`, `.#NAME`), since hidden files are listed. A "show hidden files" setting (off by default?) is undecided.
- **Open With** in the menu still says "comes in G2".

## Delete and trash

- **No WPS Trash object** yet to browse, restore from or empty (GNOME's Trash works on the same folders), and no dropping onto a trash or shredder icon.
- **Delete in tree view** deletes only the item with the cursor, not a selection.
- **Confirmations are read from `<config>/system.conf`** (`confirm_delete`, `confirm_folder_delete`) until the System object exists.

## Network (0.8)

- Done in 0.9: a share whose server stops answering is shown as not answering (its LED dark), and requests there are refused at once instead of holding osdd's workers.
- No network browsing (by design for 0.8): a share is reached by its address, or a server's address lists its shares.
- Passwords are remembered only where a keyring service (GNOME Keyring or another Secret Service) runs; Objectspace installs none (the owner's: the user's choice).

## Previews (0.9)

- Videos are decoded in software.
- A preview's sound needs the PulseAudio protocol (`pipewire-pulse`); PipeWire's own GStreamer sink stops after a pause in GStreamer 1.28, so it is only the second choice. Without either, previews are silent.
- A type's **Preview with** changed while one of its files is shown applies when the file is chosen again.

## Remote Desktop (0.10)

- One screen shared at a time (wayvnc serves one output); no sound; no headless session for a login from afar.
- The firewall is not opened for "the network"; the page shows the command.
- A viewer's keys go through wayvnc's keymap, not the session's input sources.

## Central objects

- Done in 0.8: `.osdobj` files win over central objects with the same identity; central objects whose folder was deleted outside Objectspace are cleaned up in the catch-up scan; a central object moved into a folder that keeps objects as files becomes an `.osdobj` file, and back.
- A folder's "keep objects as files" turned on does not convert the central objects already there.
- Shadows made before central objects stay as they are (old symlinks are plain links; old `.wpobj` shadows still work).

## Templates (built 2026-11-19)

- **No way to move a template by dragging**: every drag of a template makes a new object (OS/2 moved a template with Shift held, but GNOME does not tell a program which keys are held during a drag). Move templates with cut and paste once that exists, or turn the template mark off first.
- **Create another makes the object beside the original**, its name ready to edit; OS/2 asked for a name and a folder in a dialog.
- **No "New" cascade** in folder menus listing the templates (XWorkplace had one; GNOME Files has "New Document").
- **Titles of new data files include the extension** when made by Create another ("New Data File.txt").

## Big folders (built 2026-11-19)

- Each batch of changes still costs the window time in proportion to the folder (moving rows after a removal, matching icon spots by name); a batch of more than 64 changes reads the folder again instead. Fine at 200,000 entries; a million-entry folder under constant change would want a cheaper structure.
- The selection survives a change by name only when at most 256 items are selected (as with reading the folder again).

## G3 (built 2026-11-19)

- **Sounds need libsndfile-devel** at build time for the sound theme's Ogg files (WAV plays without it), and an audio output (this machine's is a dummy).
- **Window events and settings sync need the desktop process** (the extension starts it): without the desktop, other programs' windows make no sounds and GNOME's settings are only read (the font), not kept in step.
- **Fonts**: WPS follows GNOME's interface font; it has no font setting (OS/2's Font Palette) of its own yet.
- **The Sound object's events are text fields** (a theme sound name or a file path); a list to pick from, with a Play button, would be friendlier.
- **Shadows** are drawn by WPS for its own windows only (GNOME draws none for windows with their own frames); menus have none.

## Remaining G2 work

G2's planned items are all built. What remains are the issues above.

## Tests

- **M4 scenario 38** (a job paused at logout resumes at the next start) timed out once without a result; not investigated.
- **The two-window drag self-test** (`WPS_SHELL_SELFTEST=dnd`) was not rerun after the latest drag-and-drop changes; the headless GNOME drags (`PROBE_MODE=interact tests/gnome/run.sh`) cover dropping within the desktop and into a folder window.

## LaunchPad (G4)

- *Fixed (2026-11-20):* buttons are reordered by dragging them along the bar (button 2).
- No tooltips: titles are drawn under the icons, cut short.
- Not yet a setting: shown on every desktop start (`WPS_NO_LAUNCHPAD` turns it off); OS/2 had it as an object with its own notebook (orientation, small icons, text, float on top).
- Drawers are read when opened, not followed; a duplicate in a drawer is not refused.

## Find (G4 search)

- Names only: object titles (which can differ from file names), classes and settings are not searched yet; the design asks for all four.
- No search field inside folder windows: Ctrl+F opens a Find window on that folder, which searches as you type. Filtering a folder's own view in place would need the folder model to show a subset (it maps view rows to listing rows one to one).
- *Fixed (2026-11-20/21):* results can be dragged out, and saved as a folder of shadows on the desktop.
- Each search walks the file system; nothing is indexed. A home folder of about 13,000 entries (hidden ones skipped) takes about 50 ms; very large trees stop at 2,000 results.

## Input methods and text (G4)

- Tried with ibus-hangul in a real session (0.10, the owner's, Hanja included); the headless tests use a fake engine of their own (`tests/ibus/fake-engine.py`). Not yet tried with ibus-anthy or other engines.
- Candidate lists need IBus's panel (`ibus-panel`), which the RPM does not pull in (the owner's: the user's choice); without it they are not shown. So does the engine's own mode (0.12: TheBar's two halves and the tag at the text): IBus tells an engine's properties to its panel only.
- The mode's halves are switched by the engine's keys (ibus-hangul's Hangul key or Shift+Space); a click on TheBar's button still goes to the next input source.
- Text is laid out left to right: right-to-left scripts are shaped within a run, but there is no bidirectional reordering of mixed text, and the caret moves by bytes in visual order.
- The input method's text being composed is dropped (not committed) when focus moves to another field.

## Accessibility (G4)

- The LaunchPad gets the keyboard only from a click (GNOME keeps it out of Alt+Tab); there is no shortcut to reach it yet.
- Alt+Space is GNOME's own window menu (mutter's activate-window-menu); WPS's system menu is on Shift+Esc.
- Screen readers follow the focus only: a window's other contents (the rest of a folder's items, labels, the status line) are not exposed, so a reader cannot explore a window, only hear where the keyboard is. Not tried with Orca itself (tested with libatspi, as Orca uses it).
- No Action interface yet (a reader cannot press a button itself), and component extents are in window coordinates (Wayland gives no screen positions).

## Icons (G4 follow-up)

- The self-test (`selftest.sh icons`) hands the dropped image straight to the Properties code; the drop itself (text/uri-list on the Icon page's picture) is not driven by a headless drag yet.
- The icon library is a plain folder: no drop on the picker to add an image to it (open it with "Open library folder" and drop there).
- An object's icon is a copy: changing the source image later does not change it. Icons no object uses any more stay in `wps/icons`.
- Templates copy their icon setting (the same PNG); deleting an object leaves its PNG.

## wps-compositor (G5)

- GTK 4 / libadwaita programs (Ptyxis, Text Editor, ...) keep their own title bars; the per-application setting to put WPS's frame around them is still to come.
- One headless run in about ten saw an X11 test window never appear (XWayland's first start, slow?); not seen again.
- One screen only for the desktop. Scaled screens (GNOME's per-screen scale from `~/.config/monitors.xml`, or `WPS_SCALE`): programs, WPS's toolkit and the compositor's frames, menu and lock panel are sharp; a change saved by GNOME's Settings applies at once (monitors.xml is watched). X11 programs are drawn at 1 and enlarged (blurry): wlroots 0.20 has no way to have XWayland draw at the screen's scale (it would need the compositor's own scaling of X11 windows, or XWayland options wlroots does not pass).
- The session has not been started from the login screen in tests (it needs a console): the headless tests cover the compositor, the desktop, the lock screen (with a test password) and the scheme lines; `tools/wps-session` was only checked for its syntax and its reading of GNOME's settings.
- The lock screen needs pam-devel at build time; without it Lockup says so and does nothing. Fingerprint and smart-card logins go through PAM as configured (not tried).
- No on-screen keyboard; IBus input methods (e.g. Hangul) work in GTK, Qt and X11 programs (IBus's modules, XIM; Super+Space switches GNOME's sources, IBus ones included) and in WPS's own text fields (gui/ui_ibus.c: the toolkit talks to IBus directly, as GTK's IBus module does, where GTK_IM_MODULE=ibus); no candidate window position is given to IBus yet (Hanja lists show where IBus's panel puts them); the idle and lock times are read when the session starts (a change in GNOME's settings needs a new session). Suspend after idle time (GNOME's power settings) is not done: logind's own IdleAction works, as the session keeps logind's idle hint.
- Fixed (2026-11-21): icons' order across logins - when an object comes into a folder after its first arrangement, every icon's spot there is stored (folders up to 2000 objects), so the folder comes back the same.
- Over RDP the WPS session shows nothing: GDM starts remote logins headless (no seat), and the compositor needs a seat; GNOME Remote Desktop streams only GNOME's own compositor (through Mutter's RemoteDesktop and ScreenCast D-Bus interfaces). Options: implement those interfaces in wps-compositor (the remote login then works as with GNOME), or a headless compositor served by wayvnc (VNC, by hand). Testing continues on a VirtualBox machine with its own screen.

