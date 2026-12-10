#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# install.sh -- install Whip for this user: the app, its desktop entry and
# icons. No root; all under ~/.local. (Cairn's / Fowler's shape.)
#
#   ~/.local/lib/whip/whip     the binary
#   ~/.local/bin/whip          a link to it, for the command line
#   ~/.local/share/...         desktop entry and icons (install-desktop.sh)
#
# Builds first (./build.sh is incremental). Re-run after pulling changes.
# Safe while Whip runs: the binary is replaced, not overwritten.
#
# ./install.sh --uninstall  takes it out. Your colours stay
# (~/.config/whip/colours.json).
# ─────────────────────────────────────────────────────────────────────────────
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"

LIB="$HOME/.local/lib/whip"
BIN="$HOME/.local/bin"

if [ "${1:-}" = "--uninstall" ]; then
    ./install-desktop.sh --uninstall
    rm -f "$BIN/whip"
    rm -rf "$LIB"
    echo ""
    echo "Whip uninstalled. Kept: ~/.config/whip (your colours)."
    exit 0
fi

./build.sh
[ -f build/whip ] || { echo "Missing build/whip after the build." >&2; exit 1; }

mkdir -p "$LIB" "$BIN"
# Copy beside, then rename: a running Whip keeps its old file.
install -m 755 build/whip "$LIB/.whip.new" && mv -f "$LIB/.whip.new" "$LIB/whip"
ln -sfn "$LIB/whip" "$BIN/whip"
echo "Installed: $LIB/whip, linked from $BIN/whip"
case ":$PATH:" in *":$BIN:"*) ;; *) echo "Note: $BIN is not on your PATH -- the app grid doesn't need it." ;; esac
echo ""

APP_EXEC="$LIB/whip" ./install-desktop.sh
