#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install.sh -- install Huipad for this user: the app, its desktop entry and
# D-Bus service, the keypad daemon and the focus extension. No root; all under ~/.local.
# (Fowler's shape.)
#
#   ~/.local/lib/huipad/huipad   the binary
#   ~/.local/lib/huipad/huipadd  the keypad daemon, run by the systemd user
#                                service ~/.config/systemd/user/huipadd.service
#                                (logs: journalctl --user -u huipadd -f)
#   ~/.local/bin/huipad         a link to it, for the command line
#   ~/.local/share/...         desktop entry, D-Bus service, icons (install-desktop.sh)
#   ~/.local/share/gnome-shell/extensions/huipad-tile@...   the focus extension (install-extension.sh)
#
# Builds first (./build.sh rebuilds from scratch when the sources changed).
# Safe while Huipad runs: the binary is replaced, not overwritten; quit and
# reopen Huipad to use the new one. An extension change needs a log out / in.
#
# ./install.sh --release  build an optimised copy in build-release/, install that
# ./install.sh --uninstall  takes all of it out. The keymap stays
# (~/.config/huipad/keymap.json).
# ─────────────────────────────────────────────────────────────────────────────
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"

# --release (see above) may go anywhere on the line: note it, drop it from the
# options the rest of this script reads.
RELEASE=0
BUILD_TREE=build
rel_args=()
for a in "$@"; do
    if [ "$a" = --release ]; then RELEASE=1; BUILD_TREE=build-release; else rel_args+=("$a"); fi
done
set -- ${rel_args[@]+"${rel_args[@]}"}

# A build-release/ made in another folder (the project moved) makes CMake refuse.
# It is only a build folder: start it fresh.
if [ "$RELEASE" = 1 ] && [ -f build-release/CMakeCache.txt ]; then
    was="$(sed -n 's/^CMAKE_HOME_DIRECTORY:INTERNAL=//p' build-release/CMakeCache.txt)"
    if [ "$(realpath -m "$was")" != "$(realpath .)" ]; then
        echo "build-release/ was made for $was -- starting it fresh"
        rm -rf build-release
    fi
fi

LIB="$HOME/.local/lib/huipad"
BIN="$HOME/.local/bin"

UNIT="$HOME/.config/systemd/user/huipadd.service"

if [ "${1:-}" = "--uninstall" ]; then
    systemctl --user disable --now huipadd.service 2>/dev/null || true
    rm -f "$UNIT"
    systemctl --user daemon-reload || true
    ./install-extension.sh --uninstall
    ./install-desktop.sh --uninstall
    rm -f "$BIN/huipad"
    rm -rf "$LIB"
    echo ""
    echo "Huipad uninstalled. Kept: ~/.local/share/huipad (recents), ~/.config/huipad (keymap)."
    echo "The udev rule stays until: sudo ./install-udev.sh --uninstall"
    exit 0
fi

if [ "$RELEASE" = 1 ]; then
    [ "${SKIP_DEPS:-0}" = 1 ] || ./build.sh --deps
    rm -rf build-release   # always from scratch, for the reason build.sh gives
    cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
    cmake --build build-release --target huipad huipadd -j"$(nproc)"
else
    ./build.sh
fi
[ -f $BUILD_TREE/huipad ] || { echo "Missing $BUILD_TREE/huipad after the build." >&2; exit 1; }

mkdir -p "$LIB" "$BIN"
# Copy beside, then rename: a running Huipad keeps its old file, nothing is
# half-written ("Text file busy" never happens).
install -m 755 $BUILD_TREE/huipad "$LIB/.huipad.new" && mv -f "$LIB/.huipad.new" "$LIB/huipad"
# A Huipad window left open keeps the old code: launching again only raises
# it (one instance per session). Close it so the next launch is this build.
if pkill -x huipad 2>/dev/null; then echo "Closed the running Huipad -- start it again for the new build."; fi
ln -sfn "$LIB/huipad" "$BIN/huipad"
echo "Installed: $LIB/huipad, linked from $BIN/huipad"
[ -f $BUILD_TREE/huipadd ] || { echo "Missing $BUILD_TREE/huipadd after the build." >&2; exit 1; }
install -m 755 $BUILD_TREE/huipadd "$LIB/.huipadd.new" && mv -f "$LIB/.huipadd.new" "$LIB/huipadd"
mkdir -p "$(dirname "$UNIT")"
sed "s|@EXEC@|$LIB/huipadd|" data/huipadd.service.in > "$UNIT"
systemctl --user daemon-reload
systemctl --user enable huipadd.service
systemctl --user restart huipadd.service   # picks up the new binary
echo "Daemon: $LIB/huipadd, running as huipadd.service (journalctl --user -u huipadd -f)"
[ -w /dev/uinput ] || echo "Note: /dev/uinput isn't writable yet -- sudo ./install-udev.sh, then log out and in."
case ":$PATH:" in *":$BIN:"*) ;; *) echo "Note: $BIN is not on your PATH -- the tile and app grid don't need it." ;; esac
echo ""

APP_EXEC="$LIB/huipad" ./install-desktop.sh
echo ""
./install-extension.sh
