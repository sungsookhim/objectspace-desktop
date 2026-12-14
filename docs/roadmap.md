# Roadmap

Draft, 2026-11-21. Version 0.2 is released (tag `v0.2`; [release notes](release-notes-0.2.md)); it was designed in [v0.2-design.md](v0.2-design.md) and planned in [v0.2-plan.md](v0.2-plan.md). Version 0.1 is the baseline: everything below is what is open, deferred or not yet designed after it, with 0.2's objectives marked done. The owner adds objectives to this draft; the next design and implementation plan follows from it.

## Version 0.1 (the baseline)

Tagged `v0.1`. What it holds:

- **Object core (M0–M5).** Persistent objects for files, folders and abstract items with identity that survives moves, copies and edits; change tracking (`wps-watchd` or inotify); persistence with volume sync; shadows, templates, the trash; streaming listings for million-entry folders; jobs with a journal; programs and `.desktop` files with launch confirmation; events, menus and settings as data; sandboxed plug-in hosts; several logged-in users.
- **GUI (G0–G5).**
  - Desktop, folder windows in icon, tree and details views; settings notebooks.
  - Drag and drop: move, copy, shadow, ask; to and from other programs.
  - Templates, shadows, the trash.
  - Scheme, sound and system settings objects, kept in step with GNOME's.
  - LaunchPad with drawers, reordering, and drops on programs; Window List; Find, with dragging and saving results; per-object icons.
  - Accessibility through AT-SPI; input methods, IBus included; type-ahead.
- **Two ways to run.** Inside GNOME (stage 1, with the GNOME Shell extension), or as its own session from the login screen (stage 2: `wps-compositor` on wlroots 0.20):
  - WPS's frames for every program that accepts them: xdg-decoration, GTK 3 through KDE's protocol, X11.
  - XWayland; drag and drop; clipboard and primary selection; data control for clipboard helpers.
  - Lock screen through PAM; screen blanking and idle lock; logind's lock and sleep.
  - Fullscreen; scaled screens, changed live.
  - GNOME's keyboard layouts and IBus sources followed live, with Super+Space to switch.
  - XDG autostart; VirtualBox guest support: software drawing on vmwgfx, its shared clipboard.
- **Tried by hand** on Fedora 45 in a VirtualBox VM, Korean locale: logins between GNOME and WPS both ways, programs (Firefox, Ptyxis, Text Editor, xterm), Hangul input.

## Version 0.2 (released 2026-11-21)

Tagged `v0.2`; the RPMs are attached to its GitHub release. The objectives below (1–6, the RPM, open windows restored at login) are done, and the tray too; COPR was left out (the owner's choice). What it holds is in the [release notes](release-notes-0.2.md).

## Version 0.3 (released 2026-11-22)

Tagged `v0.3`; the RPMs are attached to its GitHub release. All eleven steps of [v0.3-plan.md](v0.3-plan.md) are done, with the owner's changes along the way; Work Area folders and icon packages moved to 0.4. What it holds is in the [release notes](release-notes-0.3.md).

## Version 0.4 (released as 0.4.1, 2026-11-24)

The object-property refactor (R0-R6) and the eleven steps of [v0.4-plan.md](v0.4-plan.md) are done, with the owner's changes along the way (a folder's own title bar colour; folder windows joining a work area's group); 0.4.0 was built but not released (the owner's): 0.4.1 adds WPS Terminal and the `wps` command ([cli-design.md](cli-design.md), steps 12 to 14) and is the release: tagged `v0.4.1`, the RPMs (with `wps-devel`) attached to its GitHub release. What it holds is in the [release notes](release-notes-0.4.1.md).

## Version 0.5 (released 2026-11-24)

The project made public under a name of its own, **Objectspace** (the repository `objectspace-desktop`, the commands `osd`, TheBar and Launcher), with the licences, notices, documents for newcomers and contributors, and continuous integration; the seven steps of [v0.5-plan.md](v0.5-plan.md). Tagged `v0.5.0`, the RPMs attached to its GitHub release; what it holds is in the [release notes](release-notes-0.5.md). The project's history before it: [HISTORY.md](HISTORY.md).

## Version 0.6 (released 2026-11-25)

TheBar's trays (and Find as an object), a menu bar in folder windows, the Column and Gallery views, Show pictures with the shared thumbnail cache, and suspend after idle; the seven steps of [v0.6-plan.md](v0.6-plan.md), each checked by the owner. 0.6.0-alpha.1 was a preview of the first two. Tagged `v0.6.0`, the RPMs attached to its GitHub release; what it holds is in the [release notes](release-notes-0.6.md).

## Version 0.6.1 (released within 0.7)

The owner's, 2026-11-25: the Column view's details of a file. Its picture (the thumbnail, for whatever a thumbnailer is installed for) or its icon, as large as the column leaves room for; after its size, type and last write, more chosen on the folder's **Column view** page: owner, group, permissions, created, last access, last change, MIME type, location, link target. **Verified by the owner** (2026-11-25).

## Version 0.7 (released 2026-11-28)

More than one screen (the compositor; one desktop across them; the Screens object writing GNOME's `monitors.xml`), sharp X11 programs on scaled screens, and other programs in Objectspace's look: libadwaita programs following the scheme (light or dark, accent, high contrast), a GTK 3 theme from the scheme, Objectspace's pointers and icons for every program, Qt programs' colours through qt6ct; the ten steps of [v0.7-plan.md](v0.7-plan.md), each checked by the owner, and 0.6.1's Column view details. Tagged `v0.7.0`, the RPMs attached to its GitHub release, with aarch64 RPMs marked experimental (the owner's); what it holds is in the [release notes](release-notes-0.7.md).

## Version 0.8 (released 2026-11-29)

Network shares as objects (the Network folder, Connect to a share by address, network templates, the share's state on its icon: an LED for connected, a key for a remembered password; the keyring the user's choice, the owner's), Refresh in folders, undo for jobs (a history of 20), disk full and quota handled, central objects tidied, Find by title, kind and setting with an index, file types from `user.mime_type`, and the Terminal object; the steps of [v0.8-plan.md](v0.8-plan.md), each checked by the owner. Tagged `v0.8.0`, the RPMs attached to its GitHub release, aarch64 experimental; what it holds is in the [release notes](release-notes-0.8.md).

## Version 0.9 (released 2026-12-03)

The look (six new frame styles beside Raised: Etched, Ridge, Double, Flat, Pipe and Slim pipe, the scheme's or one for all; the Modern scheme; the window's own icon on its system menu's button; dialogs in OS/2's layout with forms; notebook pages in group boxes; a progress window; the selection rectangle and TheBar redrawn), a share whose server stops answering shown as not answering (carried from 0.8), the Icon Editor and the Text Editor, and preview plug-ins (sound and video through GStreamer, in the Column and Gallery views; one chosen per type); the steps of [v0.9-plan.md](v0.9-plan.md), each checked by the owner. Tagged `v0.9.0`, the RPMs attached to its GitHub release, aarch64 experimental; what it holds is in the [release notes](release-notes-0.9.md).

## Version 0.10 (released 2026-12-04)

The running session shared by VNC (wayvnc, started by the compositor and offered its protocols alone; the Remote Desktop object in System Setup: password in the keyring or a private file, TLS, view only, port, listen on, screen; TheBar's icon and Messages while someone is connected), input sources per window (the System's Keyboard page and GNOME's `per-window` key), IBus's candidate window placed at the text (`ibus-panel` the user's choice), OS/2's Shredder on the desktop (asking once; Before shredding), and a button's box over TheBar's tray icons; the steps of [v0.10-plan.md](v0.10-plan.md), each checked by the owner. Tagged `v0.10.0`, the RPMs attached to its GitHub release, aarch64 experimental; what it holds is in the [release notes](release-notes-0.10.md).

**Next:** see **Proposed order**.

## Version 0.11 (released 2026-12-05)

The **Scheme Editor** (the owner's, 2026-12-04): a program for making schemes of one's own, with a live preview (its parts clicked to edit), contrast warnings, a quick start from three colours, and `.osdscheme` files to export and import; in System Setup, the Programs folder and the Schemes folder's and Scheme Palette's menus; the steps of [v0.11-plan.md](v0.11-plan.md) ([v0.11-design.md](v0.11-design.md)), each checked by the owner. Objectspace's own programs listed in the Programs folder with their icons. Tagged `v0.11.0`, the RPMs attached to its GitHub release, aarch64 experimental; what it holds is in the [release notes](release-notes-0.11.md). Also in it (the owner's):

- **Done** (2026-12-04, a0df204; the owner checked it on the VM): the Hangul syllable being composed is shown in Objectspace Terminal (ㄱ, 가, 간 as typed). The toolkit drew again only the cursor's cell, and a syllable is two cells wide. `tests/comp/ime-terminal.sh`.
- **Title-bar buttons per scheme** (the owner's to-do of 2026-11-30; VERIFIED by the owner 2026-12-04). Five glyph sets, drawn as a sheet and chosen by the owner: **Warp 4** (today's: a dot, a window, an X), **little windows**, **arrows**, **thin lines**, **heavy**. Each scheme has **Title-bar buttons** on its Sizes page, beside its frame style; the button round the glyph stays the frame style's (a beveled square, a round one in the Pipes). The defaults, the owner's: Classic and Dark Warp 4, High contrast heavy, Modern thin lines. Existing High contrast and Modern schemes get theirs once at the first start after the upgrade, and a choice made after that is kept. Other programs' frames (drawn by the compositor) follow. `tests/comp/title-buttons.sh`.

## Version 0.12 (released 2026-12-14)

The input method's own mode shown (ibus-hangul's 한 or EN: TheBar's two-part button, and a tag at the text when it changes), the Text Editor and the Icon Editor in My System beside Command Prompt, preview plug-ins for fonts and for documents' pages (PDF, through Poppler; the page bar), and three small fixes (sort by size, a notebook's size when the Dialogs font changes, free rows of one-line titles shorter); the steps of [v0.12-plan.md](v0.12-plan.md) ([v0.12-design.md](v0.12-design.md)), each checked by the owner. Tagged `v0.12.0`, the RPMs attached to its GitHub release and built in COPR, aarch64 experimental; what it holds is in the [release notes](release-notes-0.12.md).

## Open and deferred work

Still open after 0.12 (updated 2026-12-14), by area; the version each goes into is in **Proposed order** below. Smaller known problems are in [open-issues.md](open-issues.md). **D** marks something the owner deferred; **?** a choice still to make.

**Done since 0.4** (and taken off this list): pictures in place of their icons, the menu bar, the Column and Gallery views, suspend after idle (0.6); more than one screen, sharp X11 programs (0.7); file types from `user.mime_type`, network shares as objects, undo, disk full and quota, central objects' clean-up, Find by title, kind and setting with an index, the Terminal's own settings (0.8); window borders and frame styles, the title bar's own icon, the selection rectangle, TheBar re-spaced, preview plug-ins for sound and video (0.9); the session shared by VNC, input sources per window, the candidate window at the text, the Shredder (0.10); title-bar buttons per scheme, the Scheme Editor (0.11); the input method's mode shown, font and document previews, sort by size, a notebook's size with the Dialogs font, free rows' height (0.12).

### Choices for the owner

- **?** **Run** (the owner's, 2026-12-06; to think over): in TheBar's Desktop menu (Super), above Lockup and Log off: typing shows a cascading list of programs whose names hold what is typed (executables on the PATH, desktop entries' names and descriptions, program objects); a click on **Run** opens a small Run dialog, as Windows' Win+R. Waits because typing in a menu would break the menus' consistency (a menu's letters choose its items).
- **?** **Hatching an open object whose notebook opens:** now it keeps its open icon, unhatched.

### Icons

- An object's icon is a copy: a changed source image does not follow; icons no object uses stay in the icon library; templates copy their icon's PNG.
- No drop on the icon picker to add an image to the library.
- Left from 0.4 step 3: the LaunchPad drawers' rows (24), an object's own open icon kept as the path chosen (not copied).

### Folder windows

- **Sort by size:** folders sort by name, not by the size of what is in them (no index keeps those sizes).
- In lists an `.otf` file shows the plain file icon (a listing's icon goes by the name alone; its type and preview go by its contents since 0.12).
- **Big folders:** a batch of changes costs time in proportion to the folder; the selection survives a change by name only up to 256 items.

### Objects and programs

- **Programs that hand the file to a running instance** (most GNOME apps, Firefox, Ptyxis) show it in use only for a moment, and do not join a work area's group.
- **More preview plug-ins:** 3D models and Office documents (sound and video are there since 0.9, fonts and PDF pages since 0.12); keys to turn a document's pages.

### Palettes and fonts

- Other programs' title bars take only the font for all title bars, not a folder's (by design: they are not folders).

### Windows, session and the compositor

- **A task switcher in TheBar** (the owner's, 2026-12-13; **0.13**, its main part): TheBar has much empty room after the tray; to the right of the tray, the open windows as buttons, as Windows' taskbar shows the running programs' windows. By default every window has its own button, with its icon; a click brings that window forward. As an option, **Group by program**: one button for all of a program's windows (all folders together, all terminals together); a click on a group opens a vertical box listing its windows, to choose the one wanted.
- **D** **A headless session** for a login from afar (0.10 shares the running session only); the VNC limits are in [open-issues.md](open-issues.md).
- **GTK 4 / libadwaita programs keep their own title bars** (decided: their header bars hold their buttons and menus).
- **Inside GNOME:** float on top and Super for the menu are the Objectspace session's only; without the extension the desktop is an ordinary window; a second `osd-shell` does not hand over to the first; Mutter holds frame callbacks for a scroll layer that covers a surface.

- **To-do: KDE** (the owner's, 2026-12-13; for later): the Objectspace session tried on a machine with Plasma and without GNOME (Fedora KDE), and what is missing or odd listed: the session reads GNOME's settings (the screens' `monitors.xml`, the input sources, the settings program) and the RPM requires GNOME's schemas and Adwaita's icons. Plasma's settings read where GNOME's are now only if that shows gaps. Not planned: Objectspace inside a Plasma session, as it runs inside GNOME (the session of its own is the desktop). KDE's and Qt's programs following the scheme are the look of other programs, below.

### Look of other programs (not designed)

- **Contents following the scheme:** controls, menus, scroll bars, icons, cursors, fonts and colours in GTK 3 and Qt programs, driven by the scheme objects.
- **libadwaita (GTK 4) programs** follow the scheme through what libadwaita supports (light or dark, the nearest accent colour, high contrast, fonts and text size; [v0.6-design.md](v0.6-design.md) 9); colours beyond those (a stylesheet over libadwaita's) dropped, perhaps later as an experiment.
- **Themes beyond a scheme** (not in 0.11, the owner's: separate, as in OS/2): the desktop's picture, sounds, icons and cursors together; sharing schemes online.

### Object core

- **Network file systems:** no network browsing (a share is reached by its address); extended attributes vary by server.
- **Scale:** a per-folder index beyond about a million entries; the watch helper with many thousands of folders.
- **Opt-in shared layouts** for team folders.
- **Plug-ins:** calls between objects inside a plug-in; classes for abstract objects; one host for several packages; a real third-party plug-in (1.0).
- **Editors not yet tested** for identity across saves: Kate, VS Code.

### Input methods and accessibility (1.0)

- Text being composed is dropped when focus moves; no bidirectional text; no on-screen keyboard; tried with ibus-hangul only (not ibus-anthy or others).
- Screen readers follow the focus only (no exposed contents, no Action interface); not tried with Orca itself. Alt+Space inside GNOME is GNOME's window menu (Objectspace's: Shift+Esc).

### Tests and quality (1.0)

- **The visual check** (`make visual-check`) differs from run to run in where the first start's desktop icons land: the first start's placement races.
- **Unchecked or flaky:** M4 scenario 38 (a job resumed after logout) timed out once; the two-window drag self-test was not rerun; one headless run in ten once missed an X11 window; under headless GNOME the real pointer can hide a LaunchPad tooltip.
- **Not automated:** the session from the login screen (by hand); fingerprint and smart-card logins through PAM (not tried).
- **Speed:** Open With's list and New's templates are read when the menu opens: fine so far, worth watching.

### Packaging (1.0)

- Publishing beyond Fedora. (Done 2026-12-06: the COPR repository [calmssea/objectspace](https://copr.fedorainfracloud.org/coprs/calmssea/objectspace/), releases only, Fedora 45 x86_64 and aarch64, 0.11.0 the first build.)
- A first-run tour.

## Objectives for 0.2 (the owner's, 2026-11-21; done)

Version 0.2 is about the desktop OS/2 users knew - the objects on it from the first start - and being installable. Each objective with what it overlaps in the lists above, how doable it is, and what is still to decide. Sizes are relative: **S** small, **M** medium, **L** large.

### 1. Trash can (on the desktop by default)

OS/2's Shredder is not carried over; a trash can is. (Reversed by the owner on 2026-12-03: the Shredder comes in 0.10.)

- **What:** a Trash Can object on the desktop. Opening it shows what is in the trash, with each item's original folder.
  - Its menu and the folder view's menu have **Empty trash**.
  - Items in it have **Restore**.
  - Dropping objects on it trashes them.
  - Its icon shows empty or full.
- **Overlaps:** replaces "No WPS Trash object" above.
- **Doable: yes, M.**
  - wpsd already moves to and from the freedesktop trash (`service/trash.c`, the same folders GNOME's Trash uses): one Trash Can for both.
  - Empty is a delete job.
  - New: the class, its listing (trash/files with info/*.trashinfo), Restore, and the drop target.

### 2. Computer, Drives and disk objects

- **What:**
  - A **Computer** object (the machine itself).
  - Opening it shows **Drives**, a folder with one object per volume, as the partitions are: internal, external and removable.
  - A **/ (root)** object as well.
  - A drive object opens its file system (mounted on demand), and its menu has Mount, Unmount, Eject and Properties (size, free space, file system, device).
- **Overlaps:** takes "More OS/2 objects: Drives" from 0.3; Network is left for later (objective 7).
- **Doable: yes, M–L.**
  - wpsd already follows mounted volumes by UUID (`service/volumes.c`, from mountinfo).
  - Volumes not mounted, and mounting without root, go through **udisks2** over D-Bus (what GNOME's Files uses; installed on Fedora): Mount, Unmount, Eject, and change signals for drives plugged in.
  - Fixed internal partitions may need polkit's administrator password to mount; udisks asks for it.
- **?** Drives as a live folder of central objects (not stored), or stored objects that remember their place and icon. OS/2 kept them; proposed: central objects, identified by the volume's UUID.

### 3. WarpCenter

A bar along the top or bottom of the screen, as OS/2 Warp 4's WarpCenter.

- **What, from left to right:**
  - **Start menu:** OS/2's WarpCenter "Desktop" menu, the desktop's objects as cascades (folders open into submenus).
  - **Tray and system resources** in the middle: other programs' status icons; CPU, memory, disk and network meters.
  - **Keyboard / input method:** the current source (EN, 한 ...); clicking switches, as Super+Space.
  - **Messages:** a count; clicking opens the **Messages** object, which lists every message (notifications from programs, WPS's own: "Moved to the trash: 2 objects", errors).
  - **Clock** at the right end.
- **Placement:** top or bottom; left or right later.
- **Overlaps:**
  - Replaces "the desktop has no status line": WPS's messages go to Messages.
  - Covers the keyboard indicator the input methods lacked.
  - Lives beside the LaunchPad (both are OS/2's).
- **Doable: yes, in parts; L in all.**
  - **The bar, start menu, clock, meters, keyboard indicator: M.** Our toolkit; the compositor keeps windows clear of it (the usable screen area), as it already places the LaunchPad.
  - **Messages: M.** The WPS session has no notification service at all today: programs' notifications go nowhere. WPS becomes it (org.freedesktop.Notifications): pop-ups near the WarpCenter, and the Messages object keeps them.
  - **Tray: M–L.** Programs' status icons are StatusNotifierItem/AppIndicator (D-Bus), with their menus over dbusmenu. Few Fedora programs use it, so it can come last within 0.2, or in 0.3.
- **Inside GNOME (stage 1):** GNOME has its own top bar, and a program cannot reserve screen space under GNOME. Proposed: the WarpCenter in the WPS session only for 0.2; inside GNOME, GNOME's own bar stands in.
- **Decided by the owner:** the WarpCenter is shown by default and the LaunchPad is not (in the WPS session); the LaunchPad is later updated to share features with the WarpCenter.

### 4. The System folder (on the desktop by default)

Today's "System Setup" becomes OS/2's System folder.

- **What it holds:**
  - **Drives** (2).
  - **Minimized Window Viewer:** an object that opens the minimized windows, today the desktop menu's "Minimized windows".
  - **LaunchPad** and **WarpCenter** objects: their notebooks (orientation, placement, small icons, float on top, what the WarpCenter shows).
  - **System Setup** (today's settings objects).
  - **Startup**, a folder whose objects are opened at login, as OS/2's Startup folder.
- **Overlaps:**
  - Takes "the LaunchPad as a settings object" from 0.3.
  - The Startup folder meets **XDG autostart**, which the WPS session already runs (`~/.config/autostart`).
- **Doable: yes, M.** The folder and moving objects into it are small; the LaunchPad and WarpCenter notebooks come with 3; the Viewer exists as a menu item.
- **?** Startup and XDG autostart. Proposed: the Startup folder shows `~/.config/autostart`'s entries as objects. Dropping a program or a script there makes an entry; the login runs them, as now. Objects that are not programs (a folder, a document) are opened by the desktop at login, as OS/2 did. One place for both.
- **Existing desktops:** a desktop made by 0.1 has a "setup" shadow; the first 0.2 start puts the System folder in its place.

### 5. Programs (on the desktop by default)

- **What:** a **Programs** folder of the installed programs (the desktop entries in `/usr/share/applications`, `~/.local/share/applications`, Flatpak's), grouped into folders by category (Office, Internet, Graphics, ...). Kept up to date as programs are installed and removed.
- **Overlaps:** the WarpCenter's start menu can show it too.
- **Doable: yes, M.** A live folder like Drives: wpsd already reads desktop entries (programs, file types). Categories come from their `Categories=`.
- **?** Whether the user can rearrange it (OS/2's Programs folders were ordinary folders the user owned). Proposed: generated, with user shadows allowed alongside.

### 6. Trash can on the desktop by default

With 1. A desktop made by 0.1 gets it at its first 0.2 start.

### 7. Network object

A to do, after 0.2 (with network file systems below).

### An RPM: installed with `dnf install`

- **What:** an RPM built from the tree. It installs:
  - the programs into `/usr` (`/usr/bin`, `/usr/libexec/wps`);
  - the user service; the session on the login screen; the PAM file for the lock screen; the GNOME Shell extension;
  - the default icons, sounds and schemes.
- **Overlaps:** "Packaging and first run" above moves from 1.0 into 0.2.
- **Doable: yes, M.**
  - Today everything runs from the source checkout: `tools/wps-session`, `wpsd.service` and `install-session.sh` point at `build/`. They move to installed paths, and a `make install` with `DESTDIR`.
  - A `.spec` with the build dependencies, built with `rpmbuild` (or mock).
  - **Upgrades:** the object database and attribute formats get a version, and 0.2 reads 0.1's.
  - **First start:** the default desktop objects (1–6) are made for a new user.
- **Decided:** RPM files attached to the GitHub release; COPR after 0.2.

### Open windows restored at login (added 2026-11-21)

- **What:** as OS/2 did, the windows open when the session ends come back at the next login: WPS's own windows - folder windows (view, size, position), Find windows, settings notebooks. A setting turns it off.
- **Where:** 0.2, plan step 7 (with Startup: both are what happens at login).
- **Doable: yes, M.**
  - The desktop records its windows as they change and reopens them at login.
  - In the WPS session the compositor places them where they were: Wayland does not let programs place their own windows, so one command on the desktop's link.
  - Inside GNOME they reopen, and GNOME places them.
- **Not in 0.2:** other programs' windows (Firefox, Text Editor). Wayland has no settled session-management protocol and most programs do not support one; restarting them belongs with Work Area folders.

### Still deferred for 0.2

- **RDP:** after 0.2.
- **Window borders for programs that draw their own** (GTK 4 / libadwaita): deferred.

## Proposed order

1. **0.2 The OS/2 desktop, installable** (the owner's objectives). **Released 2026-11-21.** Suggested sequence, each step usable on its own:
   1. **Groundwork:** `make install` and installed paths; versioned database and attributes. This makes every later step installable.
   2. **The System folder;** the default desktop objects made at the first start, and 0.1's desktops brought along.
   3. **Trash Can.**
   4. **Computer and Drives,** with udisks2.
   5. **Programs.**
   6. **WarpCenter:**
      - the bar, start menu, clock and keyboard indicator;
      - Messages, with WPS as the notification service;
      - meters;
      - the tray last (it can move to 0.3).
   7. **The LaunchPad and WarpCenter notebooks; Startup;** the Minimized Window Viewer.
   8. **The RPM** (`.spec`, RPM files on the release), tried on a fresh Fedora VM.
2. **0.3 Daily use and OS/2 fidelity** (designed in [v0.3-design.md](v0.3-design.md), planned in [v0.3-plan.md](v0.3-plan.md)):
   - Details-view sorting and columns; the folder search field; Open With.
   - Program settings: type, close on exit, terminal.
   - The desktop's own menu (Lockup, Shut down, System Setup with the settings objects); a Background page for the desktop's image (both the owner's).
   - The icon layout; locking icon positions.
   - Templates' "New" cascade and moving templates.
   - The Font Palette; the Sound object's picker; the tray if not in 0.2.
   - **The Colour Palette** (OS/2's; the owner's, 2026-11-22, for later): colours dragged onto a folder's or the desktop's background, a window's parts or a notebook's colour field, as fonts are from the Font Palette. The Background page has a click palette meanwhile.
   - The LaunchPad updated to share features with the WarpCenter (its parts, settings and code), with tooltips.
3. **0.4 Icons, folders and objects** (WPS's own; one new build dependency, librsvg). **Released 2026-11-23**, built on the object-property base ([object-properties-design.md](object-properties-design.md)) as [v0.4-plan.md](v0.4-plan.md) planned it. Grouped so each step touches one part of the code:
   1. **Icons** (M–L; `icons.c`, wpsd's icon fields, the Icon page):
      - **A package per icon:** `NAME.wpsicon`, a zip holding PNGs named by their size (`SIZE.png`, square, any size) and optionally `icon.svg`; no manifest. **The standard sizes are 256 (the master), 128, 96, 64 and 32** (the owner's, 2026-11-22): WPS's own packages always hold all five, and `wpsctl icon pack` makes any of them missing from the largest picture given. **Any other size a package holds (16, 40, 48, 80, ...) is used too**, as its exact match. A single picture still works (a package of one); `.ico` and `.icns` are unpacked into theirs. `wpsctl icon pack DIR OUT.wpsicon`; Choose... takes packages.
      - **Choosing a size**, in device pixels (a 16 px menu icon at scale 2 wants 32), best first:
        1. the exact size;
        2. the SVG;
        3. a size that is a whole multiple of it (2x, 3x, ...; the smallest such), averaged down n x n - clean, no uneven steps (48 from 96, 16 from 32);
        4. the nearest larger, scaled down smoothly (40 from 64);
        5. the nearest smaller, scaled up: by a whole factor with nearest-neighbour (pixel art stays sharp: 64 from 32), else smoothly.
        Never a fractional nearest-neighbour scale (uneven pixels).
      - **SVG drawn by librsvg** in the process, sharp at any size.
      - **The tool chain (done 2026-11-22):** `gui/shell/wpsicon.c` reads and writes packages and picks a size by the rules above (the SVG waits for librsvg); `wpsctl icon pack INPUT... OUT.wpsicon` (PNGs, an SVG or folders of them; the standard sizes added), `wpsctl icon list PACKAGE`, `wpsctl icon render PACKAGE SIZE OUT.png`; `tools/icons/make_theme.py` packs the isometric set into a theme per variant; `make icons` builds the themes into `build/icon-themes` (`wps-flat`, `wps-outline`, and `classic` from 0.2's pictures by `wpsctl icon pack`), `make install` and the RPM put them in `/usr/share/wps/icon-themes/THEME/` (`theme.ini` and `NAME.wpsicon`); `tests/test_wpsicon.c`.
      - **Icon themes, a System choice** (the owner's, 2026-11-22): **Icon theme** on the System object: WPS (flat) - the default -, WPS (outline), Classic, and themes added to `~/.local/share/wps/icon-themes`. Applying one changes every object kind's and WPS's own icons at once; an object's own icon (its Icon page) stays.
      - **Sizes are a starting point** (the owner's): the default icon size will be adjusted later; the themes hold 256, 128, 96, 64, 48, 40, 32 and 16, each drawn on its own.
      - **WPS's own icons become packages of the isometric set** drawn by `tools/icons/make_iso.py` (2026-11-22: BeOS / Warp 4 style; sets A System Setup objects, B special folders (closed and open), C data files, D the basic kinds, E WPS's own icons redrawn; outline and flat variants). Every size is drawn on its own from the same shapes, not scaled from the master: the five standard sizes by default (`--sizes` adds others); sizes 48 and under get the small design (a bigger identifying feature, fewer details). The generator writes `.wpsicon` packages (its per-size PNGs; no SVG needed) into `data/icons`, and the RPM installs them; the flat variant is the default, the outline one a choice (the owner's).
      - **The open icon** (OS/2's animation icon): a second icon, shown while the object is open; the Icon page's second field, "Open".
      - **Icon size** for icon views and the desktop (System: Small 32/16/16, Default 64/32/16, Large 96/48/24): a package's exact size first; otherwise the rules (with the standard sizes, 16 from 32, 48 and 24 from 96).
   2. **Folder layout and windows** (M; `layout.c`, the container, the folder's settings):
      - **OS/2's free icon layout** (cells as wide as their titles), grid or free per folder;
      - **folder windows remember** their position, size and view;
      - the search field's place (top, bottom, floating); the resize pointer on column edges;
      - positions from 0.2 that overlap long titles: arranged once, if the folder has never been arranged in 0.3;
      - **the desktop's status line:** its messages shown for a moment at the bottom of the desktop.
   3. **Objects: safety and types** (M; wpsd's delete and rename, WPDataFile, WPProgram):
      - **Prevent delete** (General page; WPS's own objects on);
      - **confirm an extension change on rename;**
      - (`user.mime_type` and the Type page: after 0.4, the owner's);
      - **a Program page for executable files** (type, close on exit, working directory, as for programs);
      - **a shadow's menu is its original's** (Open With on a shadow of a file);
      - programs started by wpsd get an **activation token** (they come to the front).
   4. **The Colour Palette and fonts everywhere** (M; the palettes, `ui_notebook`, `ui_dialog`):
      - **the Colour Palette** (OS/2's): colours dragged onto backgrounds (a folder's, the desktop's), a window's title bar and frame, a notebook's colour field;
      - **the Background page's polish:** the swatch shows the colour in use; a preview of the picture;
      - **the Font Palette's fonts in every WPS window** (notebooks, dialogs, Find, the window list: a font dropped there sets "dialogs");
      - font sizes follow GNOME's text scaling; Edit font gets a style list.
   5. **Work Area folders** (M–L; the compositor, wpsd's tracking, the session): a folder set as a work area groups the programs opened from it; opening, minimizing and closing the folder do the same to their windows; restored at login. Builds on the in-use tracking, the compositor's per-program window control and the restored windows of 0.2; inside GNOME through the extension.
   6. **Fixes and tests carried** (S): the flaky and unrerun tests above; Open With's list read off wpsd's loop; the LaunchPad drawer cascade opening outward on the left; the release (RPMs, notes, tag).
4. **0.5 Ready to be public.** **Released 2026-11-24** as Objectspace 0.5.0 ([release notes](release-notes-0.5.md)); the repository public the same day. (The owner's, 2026-11-24: the repository opens to the public when 0.5 is done; the name **Objectspace**, the repository `objectspace-desktop`, the commands `osd`, TheBar and Launcher: [v0.5-names.md](v0.5-names.md); the steps: [v0.5-plan.md](v0.5-plan.md)). No new features; the project made safe and welcoming to publish:
   1. **A name of its own** (L; the whole tree, mostly mechanical). The code is written from scratch, but some names are IBM's products' (trademarks) or mirror IBM's interfaces; they are replaced, OS/2 kept only as a description of where the ideas come from:
      - **The product:** WPS and "Workplace Shell" become the new name, everywhere a user or another program sees it: the commands (`wps`, `wpsd`, `wpsctl`, `wps-shell`, `wps-terminal`, `wps-compositor`, `wps-session`, `wps-watchd`, `wps-plughost`), the packages and the session's name on the login screen, the app IDs and D-Bus names (`org.wps.*`), the GNOME extension (`wps@wps-linux`), the folders and files (`~/.config/wps`, `~/.local/share/wps`, `.wpsicon`, `.wpobj`), the extended attributes (`user.wps.*`), the environment (`WPS_*`), the repository (`wps-linux`). Today about 290 files, 4,700 lines.
      - **IBM's product names for parts:** the WarpCenter and the LaunchPad (OS/2's; also another company's "Launchpad") get names of their own (61 and 54 files). Generic words stay (Font Palette, Colour Palette, Scheme Palette, Work Area, Templates, Shadows, System Setup).
      - **IBM's class names:** WPObject, WPFolder, WPDataFile... (the names of OS/2's SOM classes; 144 files) and the runtime's `wpo_` (78 files) take the new prefix; the method names (`wpQueryTitle`, ...) too.
      - **What the user reads:** menus, notebooks, dialogs and messages say no "OS/2" or "Warp"; the release notes and README describe the project as inspired by OS/2's Workplace Shell, with a trademark notice (OS/2 and Workplace Shell are IBM's; no affiliation).
      - **Code comments and the design documents** keep "as OS/2 did" where it explains why something is so (a description, not a name), trimmed where it says nothing.
      - **A clean break** (the owner's, 2026-11-24): nothing carried over from 0.4.1. Every name to change, by importance, with the candidates: [v0.5-names.md](v0.5-names.md).
   2. **What is in the repository** (S-M):
      - Every source file says its license (an SPDX line, MIT); third parties' notices (the Wayland protocol files in `proto/`; the libraries linked, none copied in).
      - **The pictures:** every icon checked to be drawn here (the isometric set by `tools/icons/make_iso.py`; the Classic set, 0.2's pictures; the sounds, the theme's or none).
      - **Internal documents kept as the project's history** (the owner's): the discussion notes, the AI review, the plans; the README and `docs/` say that up to 0.4.1 the project was private and named WPS, and that 0.5, the first public version, took its own name for that reason.
      - **A new repository under the new name, with the old history in it** (the owner's); the old one stays private. Nothing private was found in the history (no host names, addresses or keys; the owner's GitHub name and e-mail only, as now).
   3. **For people who come to it** (M):
      - A README for strangers: what it is and is not, screenshots, installing, building from source, the status; a CONTRIBUTING guide (how to build, test, the code's style, the design documents' role), a code of conduct, a security policy (how to report), issue and pull request templates.
      - **Continuous integration:** GitHub Actions building on Fedora 45 and running the unit tests and the headless suites that need no GPU (`make check`, `gui-test`, the compositor's tests where the runner allows).
      - The authorship note kept (designed by the owner, code written with Claude through Claude Code).
   4. **Checks:** a search for the old names finds none outside the history notes; the RPMs build and install under the new names; an upgrade from 0.4.1 (if moving over is chosen); the suites green under the new names.
5. **0.6 TheBar's trays and folder windows** (released 2026-11-25; the owner's, 2026-11-24: 0.6 split in two; [v0.6-design.md](v0.6-design.md), [v0.6-plan.md](v0.6-plan.md)):
   - **TheBar's trays** (the owner's, 2026-11-24; WarpCenter's object trays, not the status icons): named trays of shadows of folders and programs on the bar; the tray button shows the current one's name, a click goes to the next, its menu chooses one, adds, renames, deletes; objects dropped on the bar join the tray, an icon's menu removes it; one made at the first start, kept in the user's settings; a headless test.
   - **A Preview view** (pictures in place of their icons), and with it a **Gallery view** (large previews).
   - **Folder windows: a menu bar** (on or off, shown while Alt is held) and **a Column view** (NeXT's browser).
   - **Later (the owner's, 2026-11-25):** a menu bar's menu chosen by pressing a title, dragging into the menu and releasing on an item (the menu takes the pointer when it opens); TheBar's tray icons dragged off the bar (the shadow moved) and along it (the order).
   - **Suspend after idle.**
6. **0.7 The look of other programs and more screens** (released 2026-11-28; the compositor and themes; was 0.6, before that 0.5; started 2026-11-25, [v0.7-plan.md](v0.7-plan.md); the owner's: one desktop across all screens, all four looks, X11 programs scaled by themselves by default):
   - **Themes driven by the scheme objects:** a GTK 3 theme, an icon theme (from 0.4's packages) and cursor theme, a Qt style.
   - **libadwaita programs keep their own look and title bars** (the owner's), and follow the scheme where libadwaita lets them: light or dark, the nearest accent colour, high contrast, fonts and text size (the owner's, 2026-11-25; no stylesheet over them).
   - **More than one monitor** (the desktop on each; the bar on one) (**D** until then).
   - **Sharp X11 programs on scaled screens.**
7. **0.8 Network and jobs** (released 2026-11-29; the service and the object core; was 0.7, before that 0.6; started 2026-11-28, [v0.8-design.md](v0.8-design.md), [v0.8-plan.md](v0.8-plan.md); the owner's: the shares mounted and connecting by address, no discovery; undo with a history of 20; RDP deferred; Objectspace Terminal's settings in 0.8):
   - **The Network object** and network file systems (NFS, SMB).
   - **Undo for jobs;** disk full and quota errors.
   - **Central objects:** deduplication, cleanup, becoming `.osdobj` files.
   - **Find** in titles, classes and settings; an index.
   - **File types from `user.mime_type`** and the Type page (after 0.4, the owner's).
   - ~~**RDP**~~: deferred past 0.8 (the owner's, 2026-11-28; Mutter's RemoteDesktop/ScreenCast interfaces, which Objectspace's compositor has not, or wayvnc's VNC: a project of its own, a slot to be chosen).
   - **Objectspace Terminal's own settings** (the owner's to-do of 2026-11-27, slotted here 2026-11-28).
8. **0.9 The look, helper programs and preview plug-ins** (released 2026-12-03; started 2026-11-29, [v0.9-design.md](v0.9-design.md), [v0.9-plan.md](v0.9-plan.md); the look's updates of 2026-11-26 and 2026-11-29 first). Helper programs (the owner's, 2026-11-24): a few programs of Objectspace's own, as OS/2 came with its own (System Editor, Icon Editor), so a new system has what everyday objects need, drawn in Objectspace's frames, fonts and schemes. Objectspace Terminal (0.4.1) is the first. Next:
   - **Icon Editor** (the easier, first): opened from an object's Icon page (**Edit...**) or on an `.osdicon` file; draws and edits each size of a package (256 to 16), imports PNG and SVG, and saves the object's own icon or a package for a theme.
   - **Text Editor** (OS/2's System Editor): plain text in UTF-8, the default program for text files (set as the type's **Opens with**), with undo, find and replace, line wrap, and the System's fonts.
   - Each a program object in Programs, with its file types' associations made at the first start; Command Prompt and these together as the System's own programs.
   - **Preview plug-ins** (the owner's, 2026-11-25): a kind of plug-in (the SDK's, run in the sandboxed host) that plays or shows a file in place of its picture where a file is previewed: the Column view's details and the Gallery view's big one. Sounds and videos first (play, pause, a position bar; nothing plays until asked), then others a plug-in can show (fonts, documents' pages, 3D models). One chosen per file type, as **Opens with** is; none installed: the thumbnail, as in 0.6.1. In 0.9 because it builds on the helper programs' players and on 0.6's previews, and the first preview plug-ins prove the plug-in SDK as 1.0 asks.
   - **To-do (the owner's, 2026-12-02):** TheBar's tray icons: under the pointer, a box over the icon like the one over the Desktop button and the tray's name button.
9. **0.10 Remote, input and the Shredder** (released 2026-12-04; started 2026-12-03, [v0.10-design.md](v0.10-design.md), [v0.10-plan.md](v0.10-plan.md)): the session shared by VNC; TheBar's tray icons' box; input sources per window, the candidate window at the text; the Shredder.
10. **0.11 The Scheme Editor** (released 2026-12-05; started 2026-12-04, [v0.11-design.md](v0.11-design.md), [v0.11-plan.md](v0.11-plan.md)): schemes of one's own from three colours, a live preview, contrast warnings, `.osdscheme` files; title-bar buttons per scheme.
11. **0.12 Input modes, helper programs, previews** (released 2026-12-14; started 2026-12-06, [v0.12-design.md](v0.12-design.md), [v0.12-plan.md](v0.12-plan.md)): the input method's own mode shown; the Text Editor and the Icon Editor in My System; font and document previews; sort by size and two font fixes.
12. **0.13 TheBar's task switcher** (the owner's, 2026-12-13; not started): the open windows as buttons to the right of the tray, each with its icon; as an option grouped by program, a group's click opening a vertical box of its windows. A sheet for the owner's choices first (the button with or without a title, what happens when the room runs out, minimized windows, where the option is).
13. **1.0 Release:** accessibility beyond focus (exposed contents, the Action interface, tried with Orca); input methods (the candidate window at the text, composing kept across focus, bidirectional text); a first-run tour; the deferred tests; COPR and publishing beyond Fedora; plug-ins proven by a third-party one.
