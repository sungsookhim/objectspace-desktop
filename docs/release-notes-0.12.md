# Objectspace 0.12: input modes, font and document previews

Released 2026-12-14. TheBar shows the mode of the input method itself (ibus-hangul's 한 or EN), with a small tag at the text when it changes. Font files and PDF documents are previewed in the Column and Gallery views, as sounds and videos are. The Text Editor and the Icon Editor are in My System, and three small things are put right: sorting by size, a notebook's size when the Dialogs font changes, and the height of rows of icons. This release covers the steps of [v0.12-plan.md](v0.12-plan.md), each checked by the owner on a VM.

## Install

On Fedora 45, from the [COPR repository](https://copr.fedorainfracloud.org/coprs/calmssea/objectspace/) (x86_64, and aarch64 as experimental):

```
sudo dnf copr enable calmssea/objectspace
sudo dnf install objectspace objectspace-gnome-shell-extension
```

With the repository enabled already, `sudo dnf upgrade` brings 0.12.0.

Or download the RPMs from this release, then:

```
sudo dnf install ./objectspace-0.12.0-1.fc45.x86_64.rpm ./objectspace-gnome-shell-extension-0.12.0-1.fc45.noarch.rpm
```

Add `objectspace-devel` to write plug-ins.

**64-bit ARM (aarch64), experimental:** the `aarch64` RPMs are built on GitHub's ARM machines and in COPR, in Fedora 45, and pass the package's own tests there. No session has been tried on ARM hardware yet. Reports welcome.

**Upgrading from 0.11.0:** log out and in again afterwards. Your objects and settings are kept. At the next login the Text Editor and the Icon Editor are put in My System once; delete either if you do not want it, and it will not come back. Icons that the layout places itself sit a little closer together (rows of one-line titles are shorter); icons you placed stay where they are.

**New install:** reboot first, because the login screen reads its list of sessions at start. Then choose **Objectspace** on the login screen.

To remove: `sudo dnf remove objectspace objectspace-gnome-shell-extension objectspace-devel`; your objects' state in `~/.local/share/objectspace` and `~/.config/objectspace` is kept.

## What's new since 0.11

- **The input method's own mode:** with an input method that has modes of its own (ibus-hangul's Hangul and English, a Japanese engine's あ, ア and A), TheBar's input button shows them as two halves, the one in use pressed in and bold: **한 | EN**. When the mode changes, a small tag with the new mode shows at the text for a second, in the tooltip's colours; **Show the input method's mode at the text when it changes** on the System's Keyboard page turns it off. Each window keeps its own mode. It needs `ibus-panel` (not installed by Objectspace; the choice is yours).
- **Font previews:** a font file chosen in the Column view or the Gallery view shows a page in the font itself: its name, a sample line at three sizes, a line in your language where the font has its letters (Korean, Japanese, Chinese, Cyrillic, Greek), the capitals, the small letters and the digits; a symbol font shows its glyphs. The Column view's details name the **Font**, its **Glyphs** and its **Scripts**.
- **Document previews:** a PDF shows its first page in place of its picture, and the others through a page bar beneath it: the page before, "3 of 12", the next. Its details say how many pages it has. Through Poppler, in the sandboxed plug-in host as every preview is.
- **The Text Editor and the Icon Editor in My System**, beside Command Prompt (they were in the Programs folder only).
- **Sort by size:** folders stay first and in name order whichever way the sort runs (they were ordered by a size that said nothing); a shadow of a file sorts by its original's size.
- **A notebook open while the Dialogs font changes** takes its size for the new font at once, and an icon field's hint no longer runs over its Default button at a large font.
- **Rows of icons:** in the free layout a row whose titles are all one line is a line shorter; a row with a two-line title keeps its height.
- **`.otf` files** are fonts again: the ending is shared with OpenDocument formula templates, and the name alone chose the template. Where an ending belongs to more than one type (`.otf`, `.json`, `.ogg`, `.doc` and others), the file's contents now decide.
- **For plug-in writers** (`objectspace-devel`, `osd_preview.h`; ABI 1 kept): a preview plug-in that says `pages` shows pages, not moments: `seek()` is given the page, and the host draws the page bar; `osd_preview_info` keys of your own are shown as lines among the file's details; of the pictures sent while one is still being drawn, the latest is kept.

## Known issues

- In lists an `.otf` file still shows the plain file icon (its preview and its type are right).
- Folders are not sorted by the size of what is in them: by name.
- A document's pages turn with the page bar only (no keys); a PDF that needs a password is not shown.
- Text being composed in an input method is still dropped when the focus moves to another window.
- The aarch64 RPMs are experimental (above).
- See [roadmap.md](roadmap.md) and [open-issues.md](open-issues.md).

## Next

See [roadmap.md](roadmap.md). 0.13: a task switcher in TheBar (the open windows as buttons, optionally grouped by program). After it: a Run entry in the Desktop menu (being thought over), the session tried on Fedora KDE, more preview plug-ins, and the road to 1.0.
