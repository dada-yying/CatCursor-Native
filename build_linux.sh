#!/usr/bin/env bash
# Builds CatCursor for Ubuntu / Debian: dist_linux/catcursor, a .deb and a portable .tar.gz
set -euo pipefail

cd "$(dirname "$0")"
BUILD_DIR="build_linux"
DIST_DIR="dist_linux"
APP_VERSION="${APP_VERSION:-$(tr -d '[:space:]' < linux/VERSION)}"
ARCH="$(dpkg --print-architecture 2>/dev/null || uname -m)"
UUID="catcursor@nemo-tutu.github.io"
PKGS=(x11 xfixes xi xrandr xcursor xcomposite libsystemd)
CXX="${CXX:-g++}"

if ! command -v "$CXX" >/dev/null || ! command -v pkg-config >/dev/null || ! pkg-config --exists "${PKGS[@]}"; then
  echo "Missing build dependencies. Install them with:" >&2
  echo "  sudo apt install g++ pkg-config libx11-dev libxext-dev libxfixes-dev libxi-dev libxrandr-dev libxcursor-dev libxcomposite-dev libsystemd-dev" >&2
  exit 1
fi

mkdir -p "$BUILD_DIR" "$DIST_DIR"
BIN="$DIST_DIR/catcursor"

echo "==> Compiling CatCursor v$APP_VERSION ($ARCH)..."
# shellcheck disable=SC2046
"$CXX" -std=c++20 -O3 -flto=auto -ffast-math -fno-finite-math-only -fvisibility=hidden \
  -ffunction-sections -fdata-sections -fstack-protector-strong -D_FORTIFY_SOURCE=2 \
  -Wall -Wextra -DNDEBUG "-DCATCURSOR_VERSION_STR=\"$APP_VERSION\"" \
  $(pkg-config --cflags "${PKGS[@]}") linux/main_linux.cpp -o "$BIN" \
  -static-libstdc++ -static-libgcc -Wl,--gc-sections,--as-needed,-z,relro,-z,now \
  $(pkg-config --libs "${PKGS[@]}")
strip "$BIN"

"$BIN" --render-icon "$BUILD_DIR/catcursor.png" 256

# The running GNOME session can only load a changed bridge under a new name (see extension.js).
EXT="$BUILD_DIR/extension/$UUID"
SRC="linux/gnome-extension/$UUID"
BRIDGE="bridge-$(sha256sum "$SRC/bridge.js" | cut -c1-12).js"
rm -rf "$BUILD_DIR/extension"
install -Dm644 -t "$EXT" "$SRC/metadata.json" "$SRC/extension.js"
install -m644 "$SRC/bridge.js" "$EXT/$BRIDGE"
echo "$BRIDGE" > "$EXT/current"
chmod 644 "$EXT/current"

if command -v dpkg-deb >/dev/null; then
  echo "==> Packaging .deb..."
  ROOT="$BUILD_DIR/deb"
  rm -rf "$ROOT"
  install -Dm755 "$BIN" "$ROOT/usr/bin/catcursor"
  install -Dm644 linux/catcursor.desktop "$ROOT/usr/share/applications/catcursor.desktop"
  install -Dm644 "$BUILD_DIR/catcursor.png" "$ROOT/usr/share/icons/hicolor/256x256/apps/catcursor.png"
  mkdir -p "$ROOT/usr/share/gnome-shell/extensions"
  cp -r "$EXT" "$ROOT/usr/share/gnome-shell/extensions/$UUID"
  install -Dm644 LICENSE "$ROOT/usr/share/doc/catcursor/copyright"
  # Require exactly the glibc the binary was linked against (build on the oldest Ubuntu you want to support).
  GLIBC="$(objdump -T "$BIN" | grep -o 'GLIBC_[0-9.]*' | sed 's/GLIBC_//' | sort -Vu | tail -1)"
  mkdir -p "$ROOT/DEBIAN"
  cat > "$ROOT/DEBIAN/control" <<EOF
Package: catcursor
Version: $APP_VERSION
Section: x11
Priority: optional
Architecture: $ARCH
Installed-Size: $(du -sk "$ROOT/usr" | cut -f1)
Depends: libc6 (>= $GLIBC), libsystemd0, libx11-6, libxcomposite1, libxcursor1, libxfixes3, libxi6, libxrandr2
Recommends: curl | wget, pkexec | policykit-1, gnome-shell-extension-appindicator | plasma-workspace, xwayland
Maintainer: CatCursor contributors <noreply@github.com>
Homepage: https://github.com/dada-yying/CatCursor-Native
Description: ultra-lightweight native desktop cat that chases your cursor
 A software-rendered desktop pet and animated cat cursor. Uses a few MB of
 memory and no GPU context, GTK, Qt or web runtime. Works in X11 sessions and,
 through a small bundled GNOME Shell extension, in Wayland sessions.
EOF
  dpkg-deb --root-owner-group --build "$ROOT" "$DIST_DIR/catcursor_${APP_VERSION}_${ARCH}.deb" >/dev/null
fi

echo "==> Packaging portable tarball..."
PORT="$BUILD_DIR/CatCursor-Linux"
rm -rf "$PORT"
mkdir -p "$PORT"
cp "$BIN" linux/catcursor.desktop linux/install.sh "$BUILD_DIR/catcursor.png" LICENSE "$PORT/"
cp -r "$EXT" "$PORT/"
chmod +x "$PORT/install.sh"
tar -C "$BUILD_DIR" --owner=0 --group=0 -czf "$DIST_DIR/CatCursor-Linux-${ARCH}.tar.gz" CatCursor-Linux

ls -lh "$DIST_DIR"
