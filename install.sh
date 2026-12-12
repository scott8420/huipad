#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install.sh -- install Huipad for this user: the app, its desktop entry and
# D-Bus service, and the quick-settings tile. No root; all under ~/.local.
# (Fowler's shape.)
#
#   ~/.local/lib/huipad/huipad   the binary
#   ~/.local/bin/huipad         a link to it, for the command line
#   ~/.local/share/...         desktop entry, D-Bus service, icons (install-desktop.sh)
#   ~/.local/share/gnome-shell/extensions/huipad-tile@...   the tile (install-extension.sh)
#
# Builds first (./build.sh is incremental). Re-run after pulling changes.
# Safe while Huipad runs: the binary is replaced, not overwritten; quit and
# reopen Huipad to use the new one. A new tile needs a log out / in.
#
# ./install.sh --uninstall  takes all of it out. Recents stay
# (~/.local/share/huipad).
# ─────────────────────────────────────────────────────────────────────────────
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"

LIB="$HOME/.local/lib/huipad"
BIN="$HOME/.local/bin"

if [ "${1:-}" = "--uninstall" ]; then
    ./install-extension.sh --uninstall
    ./install-desktop.sh --uninstall
    rm -f "$BIN/huipad"
    rm -rf "$LIB"
    echo ""
    echo "Huipad uninstalled. Kept: ~/.local/share/huipad (recents)."
    exit 0
fi

./build.sh
[ -f build/huipad ] || { echo "Missing build/huipad after the build." >&2; exit 1; }

mkdir -p "$LIB" "$BIN"
# Copy beside, then rename: a running Huipad keeps its old file, nothing is
# half-written ("Text file busy" never happens).
install -m 755 build/huipad "$LIB/.huipad.new" && mv -f "$LIB/.huipad.new" "$LIB/huipad"
ln -sfn "$LIB/huipad" "$BIN/huipad"
echo "Installed: $LIB/huipad, linked from $BIN/huipad"
case ":$PATH:" in *":$BIN:"*) ;; *) echo "Note: $BIN is not on your PATH -- the tile and app grid don't need it." ;; esac
echo ""

APP_EXEC="$LIB/huipad" ./install-desktop.sh
echo ""
./install-extension.sh
