# huipad

A keypad programmer for the **Huion KD100 Mini Keydial** on Linux (GNOME,
Wayland), built for Krita and Klimt. Colorful utility look, a picture of the
keypad you click to program, custom commands per key, and a programmable dial
(brush size by default).

Why it exists: Huion's own driver is Ubuntu/x86 only, and the kernel's
`hid-uclogic` driver passes through only the first 9 of the KD100's keys. All
of them, and the dial, do arrive on the raw HID device, so huipad reads that
directly.

## Shape

- **huipadd** -- a small GTK-free daemon (systemd user service): reads the
  KD100's hidraw node and the dial, sends keystrokes / wheel / commands through
  uinput. Keys work with the app closed.
- **huipad** -- the GTK 4 app: profiles in the left panel, a drawing of the
  keypad (the dial as a ring with a button inside), record a shortcut, scroll
  or command per key and give each key its own colour; writes the keymap JSON
  the daemon reloads.
- **Focus extension** -- a GNOME Shell extension that tells huipadd which app
  has focus, so app profiles switch by themselves, and shows a profile
  switched by hand on screen.

Status: s003 -- `huipadd` reads every key and the dial and acts on them
(keystrokes, scroll, commands) from `~/.config/huipad/keymap.json`: a System
profile for everywhere, plus app profiles (Krita and Klimt to start) that override it.
The Shell extension tells it which app has focus, so profiles switch by
themselves (s004). The app opens on the Keypad page: a drawing of the KD100
where you click a key and set what it does, per profile (s005). s006: profiles
in the left panel, the drawn dial, Rouster's colours and per-key colours.
s007: add / rename / delete app profiles from the app, and a key or the dial
button can switch profile by hand (shown on screen). s008: the wireless
dongle works like the cable. s009: an app logo and an About window (About,
Credits, Licence, System). s010: the editor picks a kind first, marks app keys
that cover System's, and reloads when keymap.json changes. s011: a key pressed on the pad lights
up on the drawing; s012: and selects it. s013: keys can have names. s014: export a profile to a file and import it
back (or someone else's). s015: the profile in charge in the top bar, with a
menu to switch. s016: ready-made GIMP, Inkscape and Blender profiles. See
`../docs/HANDOFF.md`.

## Build & run

```
./build.sh
./build/huipad_selftest
./build/huipad
./install.sh              # under ~/.local, no root
./install.sh --uninstall
```

The keypad (once, so huipadd runs as you):

```
sudo ./install-udev.sh    # udev rule: KD100 hidraw + evdev, /dev/uinput; then log out/in
./install.sh              # also installs + starts huipadd.service
journalctl --user -u huipadd -f
./build/huipadd --list    # nodes and files it uses
./build/huipadd --dry-run --app krita   # log what each key would do, send nothing
```

Deps (Fedora): `gtkmm4.0-devel spdlog-devel cmake gcc-c++`.

MIT license.
