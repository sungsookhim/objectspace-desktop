# Objectspace

**An object desktop for Linux, inspired by the Workplace Shell of OS/2.**

Every file, folder and program on the desktop is an object: it has a class, settings that stay with it when it is moved or copied, and a properties notebook. Objects can have shadows (links that follow them), templates make new ones, and a setting can be made for one object, for a file type, or for a whole class. Objectspace draws its own desktop, folder windows, menus and notebooks, and runs as its own Wayland session or as the desktop inside GNOME.

The aim is not to replicate the Workplace Shell as it was. Its object model and ways of working are the base; on them, Objectspace sets out to be useful on a modern Linux system: a Wayland session or the desktop inside GNOME, every other program's windows framed and listed, files changed by any program followed live, search, icon themes and sizes, high-resolution screens, input methods for every language, removable drives that carry their objects' settings, a terminal and a command for scripts. Where OS/2 had an answer, Objectspace starts from it; where today's systems need something OS/2 never had, it adds it in the same spirit.

![The desktop: a folder window, TheBar at the bottom, the Trash Can in its corner](docs/screenshots/desktop.png)

| An object's menu | Its properties notebook |
|---|---|
| ![An object's pop-up menu in a folder window](docs/screenshots/menu.png) | ![A folder's properties notebook, on its General page](docs/screenshots/notebook.png) |

OS/2 and Workplace Shell are trademarks of IBM. Objectspace is not affiliated with or endorsed by IBM, and uses no OS/2 code, pictures or sounds: it is a new implementation of the ideas, for Linux.

> **A note on the history.** Up to version 0.4.1 this project was private and named WPS (a Workplace Shell for Linux). 0.5, its first public version, took a name of its own for that reason. The older documents in `docs/` say WPS and use the old names; they are kept as they were written. See [docs/HISTORY.md](docs/HISTORY.md).

## What it does

- **Objects that last.** Titles, icons, positions and settings are kept with each file (in extended attributes) and in a per-user database, and follow it when it is moved, copied or renamed, by Objectspace or by any other program. Removable drives carry their objects' state with them.
- **Folders as OS/2 had them, and more.** Icon, tree and details views, a Column view (NeXT's browser) and a Gallery view; pictures shown in place of their icons; a menu bar (Alt); icons placed anywhere (OS/2's free layout) or arranged; whole titles; open icons and hatching; folder windows that remember their size, place and view; Work Area folders, whose windows open, minimize and close together.
- **Settings at every level.** Each setting is a property, looked up from the object, then its file type, its class and the classes above it, the scheme, and the default. **Class...** on any notebook opens the settings of all objects of that class.
- **Actions on events.** What happens when an object is opened, made, put in the Trash Can or deleted: a sound, a command, a method or settings.
- **Network shares as objects.** A Network folder of the shares mounted (Windows/SMB, SFTP, WebDAV, NFS), Connect to a share by its address, network templates to drag where a share is wanted, and each share's icon saying whether it is connected and its password remembered.
- **Undo and safe jobs.** Ctrl+Z undoes moves, copies, renames and the Trash Can (the last 20, across logins); a copy that will not fit is told before it starts, and one that runs out of room waits for Retry or Skip.
- **Find that knows objects:** by name or title, by kind, by a setting and its value, from an index of the home folder kept in the background.
- **Frame styles and schemes.** Seven frame styles (Warp 4's Raised, Etched, Ridge, Double, Flat, and the rounded Pipe and Slim pipe), chosen per scheme or for all, for every program's windows; dialogs in OS/2's layout; five sets of title-bar buttons; a Modern scheme beside Classic, Dark and High contrast.
- **Schemes of your own.** The Scheme Editor makes them from three colours or from any scheme, with a live preview and contrast warnings, and writes them to `.osdscheme` files to share.
- **Previews that play.** Sounds and videos play in place of their pictures in the Column and Gallery views, fonts show a sample page and PDF documents their pages, through preview plug-ins run sandboxed.
- **The desktop's own objects.** My System (System Setup: schemes, fonts, sounds, the mouse, icon themes), the Trash Can, Drives, Programs (the installed programs), Startup, Templates, the Colour and Font Palettes, Messages, a Command Prompt, the Shredder, and helper programs of its own: an Icon Editor, a Text Editor and a Scheme Editor.
- **The session shared by VNC.** The Remote Desktop object turns on wayvnc for the running session, with a password, TLS, view only, and the address to connect to; TheBar says who is connected.
- **Input methods per window.** Each window keeps its own layout or IBus engine, and candidate lists (Hanja, kanji) open at the text being typed.
- **TheBar** at the screen's edge: the desktop's menu, trays of objects (as WarpCenter had), the window list, programs, status icons, messages and the clock. A **Launcher** palette for favourite objects.
- **Its own session.** `osd-compositor` (on wlroots) runs the desktop with OS/2-style window frames for every program, a lock screen, idle handling and suspend; or the GNOME Shell extension puts the desktop inside GNOME.
- **Objectspace Terminal and the `osd` command**, for text-mode programs and for scripts that work with objects (as REXX did on OS/2).
- **A plug-in SDK** (`objectspace-devel`): new classes of objects and previews, in C, run in a sandboxed host.

## Schemes

A scheme is a set of colours, sizes, a frame style and title-bar buttons, used by every window. Classic, Dark, High contrast and Modern come with Objectspace; your own are made in the **Scheme Editor**: from three colours (face, accent, desktop) with the rest worked out, or from any scheme there is, then changed part by part with a preview and contrast warnings.

A scheme can be written to a file and read back: **Export...** (a scheme's pop-up menu, or the editor's File menu) writes `NAME.osdscheme`; opening such a file, or dropping it on the Schemes folder or the Scheme Palette, opens it in the editor as a new scheme, and **Save** adds it. The file is plain text, meant to be edited by hand as well:

```
# Objectspace scheme 1
title=Sea at night
base=dark
face=#2b3440
title_active=#1f6f8b
frame_style=pipe
title_buttons=thin lines
```

- One `key=value` a line; lines starting with `#` and blank lines are passed over.
- `base` is the built-in scheme (`classic`, `dark`, `high contrast`, `modern`) that gives whatever the file leaves out, so a file of a few lines is a whole scheme. Exported files hold every property.
- Colours are `#rrggbb`; sizes whole numbers (`font_px` 8 to 32, `border` 0 to 12, `title_h` 14 to 48, `button_w` and `button_h` 10 to 48); `frame_style` one of `raised`, `etched`, `ridge`, `double`, `flat`, `pipe`, `slim pipe`; `title_buttons` one of `warp 4`, `little windows`, `arrows`, `thin lines`, `heavy`; `bar` and `bar_text` may be left empty (the face's and the text's).
- The keys are the scheme's properties as `osd get` shows them on a scheme (`face`, `light`, `shadow`, `dark`, `text`, `client_bg`, `selection`, `title_active`, `desktop`, `tooltip_bg`, `meter_cpu`, ...).
- Unknown keys and values that do not fit are passed over and named when the file is opened; the rest of the file still counts.

## Status

Version **0.12** is the current version (0.5 was the first public one). It runs on **Fedora 45 (x86_64)**, which is where it is built and tested (RPMs for 64-bit ARM, aarch64, are offered too, as experimental); other distributions with wlroots 0.20 may work but are not tried. It is young software, used daily by its author, with known gaps listed in [docs/open-issues.md](docs/open-issues.md) and plans in [docs/roadmap.md](docs/roadmap.md).

## Installing

On Fedora 45, from the [COPR repository](https://copr.fedorainfracloud.org/coprs/calmssea/objectspace/) (x86_64, and aarch64 as experimental), so that `dnf upgrade` brings new versions:

```
sudo dnf copr enable calmssea/objectspace
sudo dnf install objectspace objectspace-gnome-shell-extension
```

Or download the RPMs from the [latest release](https://github.com/sungsookhim/objectspace-desktop/releases/latest), then `sudo dnf install ./objectspace-*.rpm` (these are not upgraded by dnf). Add `objectspace-devel` to write plug-ins.

Reboot (the login screen reads its list of sessions at start), then choose **Objectspace** on the login screen. Or, to have the desktop inside GNOME, log in to GNOME and run `gnome-extensions enable objectspace@sungsookhim.github.io`, then log out and in.

Network shares use GNOME's virtual file systems (`gvfs-fuse` and `gvfs-smb`, recommended by the RPM; `gvfs-nfs` for NFS). **Connect and remember** keeps passwords in a keyring through `secret-tool`; Objectspace does not install a keyring, the choice is yours. For GNOME Keyring: `sudo dnf install gnome-keyring gnome-keyring-pam`, then log in again. Without one, or with **Remember passwords in the keyring** turned off on the System's Network page, a share's password is asked each time.

To remove it: `sudo dnf remove objectspace objectspace-gnome-shell-extension objectspace-devel`. Your objects' state in `~/.local/share/objectspace` and `~/.config/objectspace` is kept.

## Building from source

The packages, on Fedora 45:

```
sudo dnf install gcc make git-core python3 python3-pillow sqlite-devel cairo-devel harfbuzz-devel \
    freetype-devel fontconfig-devel wayland-devel wayland-protocols-devel libxkbcommon-devel \
    pipewire-devel systemd-devel wlroots-devel pixman-devel libdrm-devel libxcb-devel \
    libsndfile-devel librsvg2-devel libvterm-devel zlib-devel pam-devel \
    gstreamer1-devel gstreamer1-plugins-base-devel gstreamer1-plugins-good poppler-glib-devel \
    xorg-x11-server-Xwayland glycin-thumbnailer xdg-user-dirs libasan libubsan
```

Then, in the checkout:

```
make && make gui && make session        # everything the session runs (after a pull, this again)
sudo tools/install-session.sh           # "Objectspace" on the login screen; then reboot
tools/install-extension.sh              # or: the desktop inside GNOME (and the osdd user service)
```

The session needs a real seat (a console, or a virtual machine's screen). To try it without logging out: `tools/try-compositor.sh` runs the compositor in a window of your session, and `tools/try-desktop.sh` a nested GNOME Shell with the extension (needs `mutter-devkit`).

`make rpm` builds the RPMs from a checkout (needs `rpm-build`); `make install DESTDIR=... PREFIX=/usr` installs into a staging root.

## Tests

```
make check          # unit tests, the service's scenarios, the strict C11 core check, the licence lines
make gui-test       # the widget set's unit tests
make comp-test      # the compositor and the desktop, headless, played by scripts
make install-check  # an install into a scratch root, run headless
make visual-baseline && make visual-check   # screenshots in each scheme, compared
```

`tests/gui/golden.sh OUT` runs every GUI self-test and `tests/gui/golden-compare.sh BASE OUT` compares two runs. The tests use AddressSanitizer and UBSan when `libasan` and `libubsan` are installed. Continuous integration runs the build and these tests on Fedora 45 for every push.

## Documents

| Document | What it holds |
|---|---|
| [docs/object-core-design.md](docs/object-core-design.md) | The object core: runtime, classes, identity, persistence, concurrency, change tracking, links, the service and its protocol |
| [docs/gui-design.md](docs/gui-design.md) | The GUI: OS/2 Warp 4 as the base, the widget set, coexisting with GNOME, the compositor |
| [docs/object-properties-design.md](docs/object-properties-design.md) | Settings as properties of objects, events and actions, plug-ins |
| [docs/cli-design.md](docs/cli-design.md) | Objectspace Terminal and the `osd` command |
| [docs/roadmap.md](docs/roadmap.md) | What is open, deferred or not yet designed, and the order proposed for it |
| [docs/open-issues.md](docs/open-issues.md) | Known problems and gaps |
| [docs/release-notes-0.12.md](docs/release-notes-0.12.md) | What 0.12 brings: the input method's own mode shown (한 \| EN), font and PDF previews, the Text Editor and the Icon Editor in My System, sort by size and two layout fixes |
| [docs/release-notes-0.11.md](docs/release-notes-0.11.md) | What 0.11 brings: the Scheme Editor (a live preview, contrast warnings, a quick start from three colours, `.osdscheme` files), title-bar buttons per scheme, Objectspace's programs in the Programs folder |
| [docs/release-notes-0.10.md](docs/release-notes-0.10.md) | What 0.10 brings: the session shared by VNC (the Remote Desktop object), input sources per window, candidate lists at the text, the Shredder, a box over TheBar's tray icons |
| [docs/release-notes-0.9.md](docs/release-notes-0.9.md) | What 0.9 brings: frame styles (the Pipes) and the Modern scheme, the window's icon, dialogs, notebooks and progress redrawn, a share that stops answering, the Icon Editor and the Text Editor, preview plug-ins for sound and video |
| [docs/release-notes-0.8.md](docs/release-notes-0.8.md) | What 0.8 brings: network shares as objects (Network, Connect to a share, templates, the LED and key on their icons), undo, disk full, Find by title, kind and setting with an index, the Terminal object |
| [docs/release-notes-0.7.md](docs/release-notes-0.7.md) | What 0.7 brings: more than one screen and the Screens object, sharp X11 programs, other programs in Objectspace's look (GTK 3, libadwaita, Qt, pointers, icons) |
| [docs/release-notes-0.6.md](docs/release-notes-0.6.md) | What 0.6 brings: TheBar's trays, a folder menu bar, Column and Gallery views, pictures for icons, suspend after idle |
| [docs/release-notes-0.5.md](docs/release-notes-0.5.md) | What 0.5 brings, and what is called what for those coming from WPS 0.4.1 |
| [docs/v0.6-design.md](docs/v0.6-design.md), [docs/v0.6-plan.md](docs/v0.6-plan.md) | 0.6's design and plan; the design's parts for 0.7 (screens and themes) |
| [docs/v0.7-plan.md](docs/v0.7-plan.md) | 0.7's plan, step by step |
| [docs/v0.8-design.md](docs/v0.8-design.md), [docs/v0.8-plan.md](docs/v0.8-plan.md) | 0.8's design and plan, step by step |
| [docs/v0.9-design.md](docs/v0.9-design.md), [docs/v0.9-plan.md](docs/v0.9-plan.md) | 0.9's design and plan, step by step |
| [docs/v0.10-design.md](docs/v0.10-design.md), [docs/v0.10-plan.md](docs/v0.10-plan.md) | 0.10's design and plan, step by step |
| [docs/v0.11-design.md](docs/v0.11-design.md), [docs/v0.11-plan.md](docs/v0.11-plan.md) | 0.11's design and plan, step by step |
| [docs/v0.12-design.md](docs/v0.12-design.md), [docs/v0.12-plan.md](docs/v0.12-plan.md) | 0.12's design and plan, step by step |
| [docs/HISTORY.md](docs/HISTORY.md) | The project's history, its old name, and the old names next to today's |
| `docs/v0.*-design.md`, `docs/v0.*-plan.md`, `docs/release-notes-*.md` | Each version's design, plan and release notes |
| [sdk/README.md](sdk/README.md) | Writing plug-ins |

## Layout

| Path | Contents |
|---|---|
| `runtime/` | The object runtime (`osdo.h`, `osdo.c`: C11, the C library only), the main loop and plug-in loading |
| `classes/` | The classes, each an `.osdi` interface file and its C |
| `tools/osdc.py` | Generates C bindings from `.osdi` files |
| `service/` | `osdd` (the per-user object service), `osdctl` and `osd` (its command-line clients), `osd-watchd` (an optional root helper for change tracking), `osd-plughost` (runs a plug-in, sandboxed) |
| `gui/` | The widget set (`gui/ui_*.c`), the desktop and folder windows (`gui/shell/`, `osd-shell`), Objectspace Terminal (`gui/terminal/`) |
| `compositor/` | `osd-compositor`, the session's Wayland compositor (wlroots) |
| `gnome-extension/` | The GNOME Shell extension that runs the desktop inside GNOME |
| `data/`, `packaging/` | Pictures, man pages, session and service files; the RPM spec |
| `sdk/` | The plug-in SDK and a sample plug-in |
| `tests/` | Unit tests, scenarios, headless compositor and GUI tests |
| `proto/` | The first prototypes (kernel behaviour, a folder window, sound latency) and their findings |

## Contributing

Issues and pull requests are welcome; see [CONTRIBUTING.md](CONTRIBUTING.md) for building, testing and the code's style. Everyone taking part follows the [Code of Conduct](CODE_OF_CONDUCT.md). To report a security problem, see [SECURITY.md](SECURITY.md).

## Authorship and license

This project started from fond memories of using OS/2, from Warp 3.0 through WSeB to eComStation, and of missing its Workplace Shell. The original design and ideas are OS/2's, from IBM; this is a new implementation of them for Linux, not affiliated with IBM or with the current owners of OS/2.

Objectspace is designed and built by Sungsoo Khim. Its code was written with the assistance of Claude (Anthropic's AI model) through Claude Code; the design, decisions and testing are the author's.

Released under the MIT License: see [LICENSE](LICENSE) and [NOTICE](NOTICE).
