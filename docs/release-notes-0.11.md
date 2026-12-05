# Objectspace 0.11: the Scheme Editor

Released 2026-12-05. Schemes of your own: the **Scheme Editor** makes them from three colours or from any scheme there is, with a live preview and contrast warnings, and writes them to `.osdscheme` files to share and read back. Each scheme now has its own title-bar buttons. Objectspace's own programs show in the Programs folder with their icons, and the Terminal shows a Hangul syllable as it is composed. This release covers the steps of [v0.11-plan.md](v0.11-plan.md), each checked by the owner on a VM.

## Install

On Fedora 45, download the RPMs from this release, then:

```
sudo dnf install ./objectspace-0.11.0-1.fc45.x86_64.rpm ./objectspace-gnome-shell-extension-0.11.0-1.fc45.noarch.rpm
```

Add `./objectspace-devel-0.11.0-1.fc45.x86_64.rpm` to write plug-ins.

**64-bit ARM (aarch64), experimental:** the `aarch64` RPMs here are built on GitHub's ARM machines in Fedora 45 and pass the package's own tests there. No session has been tried on ARM hardware yet. Install them the same way; reports welcome.

**Upgrading from 0.10.0:** log out and in again afterwards. Your objects and settings are kept. At the next login the Scheme Editor is put in System Setup once; delete it if you do not want it, and it will not come back. High contrast and Modern schemes get their new title-bar buttons once (heavy and thin lines); a choice you make after that is kept.

**New install:** reboot first, because the login screen reads its list of sessions at start. Then choose **Objectspace** on the login screen.

To remove: `sudo dnf remove objectspace objectspace-gnome-shell-extension objectspace-devel`; your objects' state in `~/.local/share/objectspace` and `~/.config/objectspace` is kept.

## What's new since 0.10

- **The Scheme Editor** (`osd-schemeedit`), a program of its own:
  - **A live preview** of the scheme being edited: the desktop, an active and an inactive window with a menu bar and a list (a selected row, a disabled one, a shadow), an open menu, a tooltip, an urgent notification and TheBar, drawn as the desktop draws them. The scheme in use does not change until it is saved.
  - **Every property in a list** beside it, grouped (window, title bars, menus, desktop, bars, sizes and style, fonts), each with its control. Click a part of the preview to choose it, double-click to change it; the part under the pointer is outlined and named.
  - **Contrast warnings:** text that is hard to read on its background gets an orange mark (under 4.5:1) or a red one (under 3:1) in the list, and the chosen part's warning shows in the status line.
  - **A quick start from three colours:** **New scheme...** starts with four rows at the top of the list (**Face**, **Accent**, **Desktop**, and **Style like**, a scheme whose sizes and frame style to take) and works out the rest from them: the edges, the title bars, the text colours, all readable. Or start from any scheme there is (File ▸ New scheme ▸ Like). A new scheme's first **Save** asks its name.
  - Colours dropped from the Colour Palette, undo and redo, **Save**, **Use this scheme**, and a question on closing with changes. A built-in scheme (Classic, Dark, High contrast, Modern) opens as a copy, so it stays as it came.
  - Where it opens: **Scheme Editor** in System Setup and in the Programs folder (Settings); **New scheme...** on the Schemes folder's menu; **Edit scheme...** on the Scheme Palette's (the scheme in use); **Edit** on a scheme's own menu.
- **Schemes as files:** **Export...** (a scheme's menu, or the editor's File menu) writes `NAME.osdscheme`, plain text meant to be edited by hand too. Opening one, or dropping it on the Schemes folder or the Scheme Palette, opens it in the editor as a new scheme; **Save** adds it. A file may name only a few properties and a `base`; the rest come from the base, and lines it cannot use are named, not fatal. See the README's **Schemes** section.
- **Title-bar buttons per scheme:** five sets of glyphs (**Warp 4**, **little windows**, **arrows**, **thin lines**, **heavy**), on each scheme's Sizes page beside its frame style. Classic and Dark keep Warp 4's; High contrast gets heavy, Modern thin lines. Other programs' frames follow.
- **The Programs folder** lists Objectspace's own programs with their icons: Text Editor (Accessories), Icon Editor (Graphics), Scheme Editor (Settings), Command Prompt (System). Their icons were not found before.
- **Objectspace Terminal** shows the Hangul syllable being composed (ㄱ, 가, 간 as typed); before, only half of it was drawn.

## Known issues

- A scheme is colours, sizes, the frame style and the title-bar buttons only: the desktop's picture, sounds, icons and cursors are set apart from it, as in OS/2.
- The four built-in schemes open in the editor as copies; their own notebooks still change them.
- Text being composed in an input method is still dropped when the focus moves to another window.
- The aarch64 RPMs are experimental (above).
- See [roadmap.md](roadmap.md) and [open-issues.md](open-issues.md).

## Next

See [roadmap.md](roadmap.md). On the list: more preview plug-ins (fonts, documents' pages), a headless session for a login from afar, and the road to 1.0 (accessibility, a first-run tour, publishing beyond Fedora).
