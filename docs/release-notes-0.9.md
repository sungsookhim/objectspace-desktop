# Objectspace 0.9: the look, two helper programs, and previews that play

Released 2026-12-03. Windows can take one of seven frame styles, the rounded Pipe and Slim pipe among them, and a new Modern scheme shows the rounded look whole. A window's own icon sits on its system menu's button. Dialogs, notebook pages, the progress of long jobs, the selection rectangle and TheBar have been redrawn. Objectspace comes with an Icon Editor and a Text Editor of its own. Sounds and videos play in place of their pictures in the Column and Gallery views, through a new kind of plug-in. A share whose server stops answering is now shown as not answering. This release covers the steps of [v0.9-plan.md](v0.9-plan.md), each checked by the owner on a VM.

## Install

On Fedora 45, download the RPMs from this release, then:

```
sudo dnf install ./objectspace-0.9.0-1.fc45.x86_64.rpm ./objectspace-gnome-shell-extension-0.9.0-1.fc45.noarch.rpm
```

Add `./objectspace-devel-0.9.0-1.fc45.x86_64.rpm` to write plug-ins. The RPM now requires GStreamer's base and good plug-ins (`gstreamer1-plugins-base`, `gstreamer1-plugins-good`) for previews; dnf installs them with it. Other formats need GStreamer's other plug-in packages (for example `gstreamer1-plugins-bad-free`, or `gstreamer1-plugin-openh264` for H.264).

**64-bit ARM (aarch64), experimental:** the `aarch64` RPMs here are built on GitHub's ARM machines in Fedora 45 and pass the package's own tests there. No session has been tried on ARM hardware yet. Install them the same way; reports welcome.

**Upgrading from 0.8.0:** log out and in again afterwards. Your objects and settings are kept. At the next login the Modern scheme is added among the schemes. The first time the Text Editor starts, it becomes Objectspace's program for text files in Objectspace's sessions (`objectspace-mimeapps.list`; GNOME's own choice is left alone), unless one is already set there.

**New install:** reboot first, because the login screen reads its list of sessions at start. Then choose **Objectspace** on the login screen.

To remove: `sudo dnf remove objectspace objectspace-gnome-shell-extension objectspace-devel`; your objects' state in `~/.local/share/objectspace` and `~/.config/objectspace` is kept.

## What's new since 0.8

- **Frame styles:** Raised (Warp 4's, as before), Etched, Ridge, Double (with OS/2 Warp 3's corner notches), Flat, **Pipe** (a rounded tube in the title bar's colour, with round shaded buttons) and **Slim pipe** (a thin rounded frame). Each scheme has its own style, set on its Sizes page; the System's Window page can choose one for all. Buttons, fields and tabs follow the style. Other programs' frames, drawn by the compositor, follow it too, as does the GTK 3 theme made from the scheme.
- **The Modern scheme:** the Pipe, a light face and a blue-grey title bar. Classic stays the default.
- **The window's own icon** on its system menu's button (top left): a folder's icon on its window; another program's icon, from its `.desktop` file, on its frame.
- **Dialogs** in OS/2's layout, in every style:
  - an icon for the message's kind, and the gist in bold;
  - buttons centred and equally wide, with Alt+letter mnemonics;
  - a width that fits the text, and **Details** that can be copied;
  - forms with several fields. **Connect to a share** asks the user, domain, password and **Remember** in one dialog, and its reconnect form names the share.
- **Notebook pages** on a grid, in group boxes, labels beside their fields; Alt+letter goes to a field. Tabs that do not fit go on further rows.
- **A progress window** for copies, moves and deletes that take more than two seconds, with Pause and Cancel.
- **The selection rectangle** and a menu's source outline: a translucent fill in the selection colour with a solid edge, rounded in the Pipes. **TheBar** has been re-spaced, and its icons sit flat on the bar in the Pipes.
- **A share that stops answering:** each connected share is checked every 5 seconds on a thread of its own. Past 10 seconds without an answer, or after an input/output error, it is "Not answering": its LED goes dark and the status line says so. Requests there are refused at once instead of hanging, and the service's workers are never held up. When the server answers again, its folders are read again.
- **Icon Editor** (in Programs; it opens `.osdicon` files):
  - every size from 256 to 16, each shown at its own size and one edited big;
  - pencil, line, rectangle, ellipse, fill, picker, eraser, select and move;
  - undo, zoom, a size made from another, and PNG or SVG import;
  - saved as an icon package. **Edit...** on an object's Icon page edits that object's icon and sets the result.
- **Text Editor** (in Programs; text files):
  - undo, and Find and Replace in one form, plus Go to line;
  - line wrap and a choice of font;
  - input methods (Korean and others);
  - files saved as they were (UTF-8, their line ends and BOM, atomically);
  - a file changed by another program offered to reload;
  - a file not in UTF-8 read-only, saved as a UTF-8 copy.
- **Preview plug-ins:** a sound or a video chosen in the Column view's details, or shown big in the Gallery view, shows its first picture, with a bar beneath:
  - play and pause, by a click or Space; nothing plays until asked;
  - a position you can drag, and the time;
  - one plays at a time.

  Objectspace's own plug-in plays through GStreamer. Each plug-in runs in the sandboxed plug-in host, with no network and only its own file to read; a crash shows the file's own picture and "Not played". **Preview with** on a file's Association page chooses the plug-in for its type, or none. Plug-in writers: `sdk/osd_preview.h` and [the SDK's README](../sdk/README.md).
- **The plug-in sandbox is stricter** for every plug-in: other programs' sockets (D-Bus, the display) are refused where the kernel's Landlock allows it (ABI 9).

## Known issues

- Videos are decoded in software; a large video can be slow on a small machine.
- A preview's sound goes to the PulseAudio protocol (PipeWire's `pipewire-pulse`, as Fedora runs it). Without it the preview is silent and says "sound none".
- A type's **Preview with** changed while one of its files is shown applies when the file is chosen again.
- Title-bar button designs per scheme are for later (the owner's); the beveled styles keep today's buttons.
- The aarch64 RPMs are experimental (above).
- See [roadmap.md](roadmap.md) and [open-issues.md](open-issues.md).

## Next

See [roadmap.md](roadmap.md). On the list: a hover box over TheBar's tray icons, more preview plug-ins (fonts, documents' pages), and RDP, still deferred.
