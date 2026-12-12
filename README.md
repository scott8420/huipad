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
- **huipad** -- the GTK 4 app: the keypad image, record a shortcut or a command
  per key, profiles, writes the keymap JSON the daemon reloads.
- **Quick Settings tile** -- switch profiles without opening the app.

Status: s001 is the base -- the Cairn starter renamed, building green. The
daemon and the keypad page come next. See `../docs/HANDOFF.md`.

## Build & run

```
./build.sh
./build/huipad_selftest
./build/huipad
./install.sh              # under ~/.local, no root
./install.sh --uninstall
```

Deps (Fedora): `gtkmm4.0-devel spdlog-devel cmake gcc-c++`.

MIT license.
