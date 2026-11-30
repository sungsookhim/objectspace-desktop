# Objectspace 0.8: the network, undo, and a Find that knows objects

Released 2026-11-29. Network shares are objects now: the shares mounted show in a Network folder, a share is connected to by its address (or made from a template where it is wanted), and its icon shows whether it is connected and whether its password is remembered. Moves, copies, renames and the Trash Can can be undone. A copy that will not fit is told before it starts, and one that runs out of room waits instead of failing. Find looks at titles, kinds and settings, from an index kept in the background. Objectspace Terminal has its own settings object. The steps of [v0.8-plan.md](v0.8-plan.md), each checked by the owner on a VM.

## Install

On Fedora 45, download the RPMs from this release, then:

```
sudo dnf install ./objectspace-0.8.0-1.fc45.x86_64.rpm ./objectspace-gnome-shell-extension-0.8.0-1.fc45.noarch.rpm
```

Add `./objectspace-devel-0.8.0-1.fc45.x86_64.rpm` to write plug-ins. Network shares use GNOME's virtual file systems: the RPM recommends `gvfs-fuse` and `gvfs-smb` (Windows shares); NFS needs `gvfs-nfs` (`sudo dnf install gvfs-nfs`).

**Passwords and the keyring are your choice.** **Connect and remember** keeps a share's password in the keyring through `secret-tool` (libsecret, recommended by the RPM), which needs a keyring service such as GNOME Keyring: `sudo dnf install gnome-keyring gnome-keyring-pam` (the second opens it with your login password), then log in again. Objectspace does not install one. Without one, a share connects and you are told its password was not remembered; or turn **Remember passwords in the keyring** off on the System's Network page, and you are asked each time.

**64-bit ARM (aarch64), experimental:** the `aarch64` RPMs here are built on GitHub's ARM machines in Fedora 45 and pass the package's own tests there, but no session has been tried on ARM hardware yet. Install them the same way; reports welcome.

Over 0.7.0 it is an upgrade: log out and in again afterwards. Your objects and settings are kept; at the first login My Storages gets Network, Templates the four network templates, and System Setup the Terminal object. On a new install, reboot first (the login screen reads its list of sessions at start), then choose **Objectspace** on the login screen.

To remove: `sudo dnf remove objectspace objectspace-gnome-shell-extension objectspace-devel`; your objects' state in `~/.local/share/objectspace` and `~/.config/objectspace` is kept.

## What's new since 0.7

- **Network** (in My Storages): every network share mounted (Windows/SMB, SFTP, WebDAV, NFS; GNOME's or the kernel's) as a share object, titled "share on server". Opening one opens its folder; its menu has **Connect**, **Disconnect** and **Forget**. Titles, icons and settings of the objects on a share are kept by the share's address, so they come back wherever it is mounted again.
- **Connect to a share** (in Network): type an address (`smb://server/share`, `sftp://user@host`, `dav://`, `nfs://`, or `server/share` for Windows). A server's address alone lists its shares to choose from. The user name and password are asked when the server wants them; an SSH key file can be used instead. Questions the server asks (an unknown host's identity) are asked of you. Errors are said in words. A connection is remembered in Network and connects again when opened.
- **A share's state on its icon:** a green LED, lit while connected, dark when not; a gold key when its password is in the keyring.
- **Network templates:** Windows share, SFTP server, WebDAV folder and NFS export in Templates. Drag one where you want it: it asks for the address (its kind's start filled in), connects, keeps the share in Network and puts a shadow of it where it was dropped.
- **Shares tidied as you work:** a share put in the Trash Can or deleted is disconnected; a share dragged out of Network leaves a shadow (the share stays in Network); a connection left half made can be let go and made again from the "already connected" dialog.
- **Refresh** in every folder's pop-up menu (and View on the menu bar): the folder read again; in Network, the connections looked at again; in Drives, the drives.
- **Undo** (Ctrl+Z, Edit > Undo, Undo in folders' pop-up menus): a move, copy, rename, Trash Can or a new object (from a template) undone, the last 20 kept across logins. An object changed since is left as it is and named.
- **Disk full and quota:** a copy or move that will not fit is told before it starts (Copy anyway, Cancel). One that runs out of room waits with Retry, Skip and Cancel, the half-written copy removed.
- **Find** looks at titles as well as names, and finds by **Type** (Shadows, Network shares, Work areas, any class) and by **Setting** (a setting's name or label, and its value). The home folder (and folders you add on the System's Find page) is indexed in the background at low priority, so searches there need no walk.
- **The Terminal object** in System Setup: Objectspace Terminal's background and text colours, the 16 colours programs use, the font and size, the size at start and the scrollback. Open terminals follow at once. A Colour Palette sample dropped on a terminal sets its background.
- **File types from `user.mime_type`:** a type set on a file wins over its name and contents (its icon, the programs it opens with). A data file's **Type** page shows its type and where it comes from, and sets or clears one.
- **Central objects tidied:** a central object that is also an `.osdobj` file in its folder is shown once; those whose folder was deleted outside Objectspace are cleaned up; one moved into a folder that keeps objects as files becomes an `.osdobj` file there, and back.

## Fixed

- Clicking an icon after a drag could start renaming it (a mouse button was still thought held).
- A dialog's text box took no mouse click.
- A copy onto a nearly full disk could lose the end of a file without saying so.
- The folder bar kept "Making 1 new object..." after a template's object was made.

## Known issues

- A share whose server stops answering is not shown as unavailable, and can hold up one of the service's workers until it answers.
- No network browsing: a share is reached by its address (the owner's choice for 0.8).
- Undo does not cover deleting for good, or central objects (abstract objects' moves).
- A folder's "keep objects as files" turned on does not convert the central objects already there.
- The aarch64 RPMs are experimental (above).
- See [roadmap.md](roadmap.md) and [open-issues.md](open-issues.md).

## Next

0.9: helper programs of Objectspace's own, and preview plug-ins. RDP stays deferred. See [roadmap.md](roadmap.md).
