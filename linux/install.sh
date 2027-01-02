#!/usr/bin/env bash
# Per-user install for the portable tarball (no root needed).
#   ./install.sh              install into ~/.local
#   ./install.sh --uninstall  remove it again (settings in ~/.config/catcursor are kept)
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}"
BIN="$HOME/.local/bin/catcursor"
UUID="catcursor@nemo-tutu.github.io"
EXT="$DATA/gnome-shell/extensions/$UUID"
DESKTOP="$DATA/applications/catcursor.desktop"
ICON="$DATA/icons/hicolor/256x256/apps/catcursor.png"

if [[ "${1:-}" == "--uninstall" ]]; then
  [[ -x "$BIN" ]] && "$BIN" --quit 2>/dev/null || true
  gnome-extensions disable "$UUID" 2>/dev/null || true
  rm -f "$BIN" "$DESKTOP" "$ICON" "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/catcursor.desktop"
  rm -f "$EXT/extension.js" "$EXT/metadata.json" "$EXT/current" "$EXT"/bridge-*.js
  rmdir "$EXT" 2>/dev/null || true
  echo "CatCursor removed."
  exit 0
fi

install -Dm755 "$HERE/catcursor" "$BIN"
install -Dm644 "$HERE/catcursor.png" "$ICON"
KNOWN="$([[ -e "$EXT/metadata.json" ]] && echo yes || true)"
rm -f "$EXT"/bridge-*.js
install -Dm644 -t "$EXT" "$HERE/$UUID"/*
mkdir -p "$(dirname "$DESKTOP")"
sed "s|^Exec=.*|Exec=\"$BIN\"|" "$HERE/catcursor.desktop" > "$DESKTOP"

echo "Installed. Start CatCursor from the app grid, or run: $BIN"
if [[ "${XDG_SESSION_TYPE:-}" == "wayland" && -z "$KNOWN" ]]; then
  echo "Wayland session: log out and back in once so GNOME can load the CatCursor extension."
fi
