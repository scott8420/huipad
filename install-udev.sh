#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install-udev.sh -- once, with sudo: let huipadd read the KD100 and send
# keys through /dev/uinput as you.
#
#   sudo ./install-udev.sh               install data/70-huipad.rules, reload, re-trigger
#   sudo ./install-udev.sh --uninstall   take it out
#
# If huipadd still says "Permission denied" afterwards, unplug and replug the
# keypad (the ACL is applied when the node appears).
# ─────────────────────────────────────────────────────────────────────────────
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"
DEST=/etc/udev/rules.d/70-huipad.rules

[ "$(id -u)" = 0 ] || { echo "Run with sudo: sudo $0 $*" >&2; exit 1; }

if [ "${1:-}" = "--uninstall" ]; then
    rm -f "$DEST" /etc/modules-load.d/huipad-uinput.conf
    udevadm control --reload-rules
    echo "Removed $DEST"
    exit 0
fi

install -m 644 data/70-huipad.rules "$DEST"
# uinput is usually a module loaded on demand; load it now and at every boot.
modprobe uinput 2>/dev/null || true
echo uinput > /etc/modules-load.d/huipad-uinput.conf
udevadm control --reload-rules
udevadm trigger --action=change --subsystem-match=hidraw
udevadm trigger --action=change --subsystem-match=input
udevadm trigger --action=change --subsystem-match=misc --sysname-match=uinput
udevadm settle
echo "Installed $DEST"
for n in /dev/hidraw*; do
    [ -e "$n" ] || continue
    name=$(grep -h '^HID_NAME=' "/sys/class/hidraw/$(basename "$n")/device/uevent" 2>/dev/null | cut -d= -f2-)
    case "$name" in *KD100*) echo "  $n  $name  $(getfacl -p "$n" 2>/dev/null | grep -c '^user:[^:]' || true) user ACL(s)";; esac
done
[ -e /dev/uinput ] && echo "  /dev/uinput  $(getfacl -p /dev/uinput 2>/dev/null | grep -c '^user:[^:]' || true) user ACL(s)"
echo "If /dev/uinput shows 0 user ACLs, log out and back in."
echo "Now, as yourself: ./install.sh   (or ./build/huipadd to run it in a terminal)"
