# Objectspace 0.10: the session shared by VNC, input methods per window, and the Shredder

Released 2026-12-04. The running session can be shared with another computer over VNC: a Remote Desktop object in System Setup turns it on, with a password, TLS and view only if wanted. Each window keeps its own input source, and IBus's candidate lists (Hanja, kanji) open at the text being typed instead of in the middle of the screen. OS/2's Shredder is back on the desktop. TheBar's tray icons get a button's box under the pointer. This release covers the steps of [v0.10-plan.md](v0.10-plan.md), each checked by the owner on a VM.

## Install

On Fedora 45, download the RPMs from this release, then:

```
sudo dnf install ./objectspace-0.10.0-1.fc45.x86_64.rpm ./objectspace-gnome-shell-extension-0.10.0-1.fc45.noarch.rpm
```

Add `./objectspace-devel-0.10.0-1.fc45.x86_64.rpm` to write plug-ins.

The RPM now recommends `wayvnc` (the VNC server the Remote Desktop object starts) and `openssl` (which makes its keys). dnf installs them with it unless weak dependencies are turned off.

**Candidate lists (Hanja and others)** need IBus's panel, `ibus-panel`. It is not a dependency, not even a recommended one, because you may not want it. Install it to see the lists:

```
sudo dnf install ibus-panel
```

Without it, Enter and the arrow keys still pick a candidate; the list is only not shown.

**64-bit ARM (aarch64), experimental:** the `aarch64` RPMs here are built on GitHub's ARM machines in Fedora 45 and pass the package's own tests there. No session has been tried on ARM hardware yet. Install them the same way; reports welcome.

**Upgrading from 0.9.0:** log out and in again afterwards. Your objects and settings are kept. At the next login the Shredder is put on the desktop once, left of the Trash Can; delete it if you do not want it, and it will not come back. Each window now keeps its own input source; the System's Keyboard page turns that off.

**New install:** reboot first, because the login screen reads its list of sessions at start. Then choose **Objectspace** on the login screen.

To remove: `sudo dnf remove objectspace objectspace-gnome-shell-extension objectspace-devel`; your objects' state in `~/.local/share/objectspace` and `~/.config/objectspace` is kept.

## What's new since 0.9

- **Sharing the session by VNC** (the Remote Desktop object in System Setup):
  - **Share this session** starts wayvnc on the running session; turning it off, or logging out, stops it.
  - **Set password...** in the object's menu. The password goes to the keyring where the System's Network page keeps passwords there, otherwise to a file only you can read. The user name is your login name.
  - Connections use TLS (VeNCrypt) or RSA-AES; the keys are made once with openssl. Tried with TigerVNC; a viewer that offers neither cannot connect.
  - **View only**, the **Port** (5900), **Listen on** this computer only (for an SSH tunnel) or the network, and the **Screen** shown.
  - The page shows what is shared **Now**, the address to **Connect to** (with the SSH tunnel's command, or the firewall's), and where the password is kept.
  - While someone is connected, TheBar shows the object's icon, with a menu: who is connected, **Disconnect all**, **Stop sharing**. Each connection gets a line in Messages.
  - Only that wayvnc can read the screen or type into it: other programs are not offered the protocols.
  - The lock screen shows to the viewer as it does at the screen, and a password typed from afar unlocks it.
- **Input sources per window:** each window keeps the layout or IBus engine it had, and switching windows switches back; a new window starts on the first source. Super+Space switches the window that has the keyboard. Wayland and X11 programs alike. The System's **Keyboard** page has **Input source: the same for all windows / each window its own** (each its own by default), and keeps GNOME's `per-window` key in step.
- **Candidate lists at the text:** IBus's candidate window (Hangul's Hanja on F9, Japanese kanji) opens below the text being typed, or above it near the screen's bottom, in Objectspace's windows, GTK programs and X11 programs. It has no frame and never takes the keyboard, so composing goes on. Before, it opened framed in the middle of the screen. Needs `ibus-panel` (above).
- **The Shredder:** an object on the desktop that deletes what is dropped on it, for good: not to the Trash Can, and not undone. A drop asks once, naming what goes (**Delete**, **Cancel**); **Before shredding** on the System's Confirmations page turns the question off. A shadow dropped deletes the shadow, not its original. The desktop's own objects, read-only files and anything with Prevent delete are refused, and named. Another one can be made from Templates. A **Shredded** sound event.
- **TheBar's tray icons:** the icon under the pointer, in a tray and among the status icons, gets a button's box, pressed in while pressed. In the Pipes, the window list's and the system buttons' icons get it too.

## Known issues

- The Remote Desktop object shares one screen at a time (wayvnc serves one); **Screen** chooses which.
- No sound over the VNC connection, and no headless session for a login from afar.
- Listening on the network needs the port opened in the firewall; Objectspace does not open it itself (the page shows the command).
- A VNC viewer's keys go through wayvnc's own keymap, not the session's input sources.
- Text being composed in an input method is still dropped when the focus moves to another window.
- The aarch64 RPMs are experimental (above).
- See [roadmap.md](roadmap.md) and [open-issues.md](open-issues.md).

## Next

See [roadmap.md](roadmap.md). On the list: title-bar button designs per scheme, more preview plug-ins (fonts, documents' pages), and a headless session for a login from afar.
