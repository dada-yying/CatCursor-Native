#!/usr/bin/env bash
# Prints the release notes of one version from linux/CHANGELOG.md; fails when there are none.
set -euo pipefail
version="$1"
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "Invalid version: $version" >&2; exit 1; }
notes="$(awk -v h="## $version" '{ sub(/\r$/, "") } /^## /{ on = ($0 == h); next } on' "$(dirname "$0")/CHANGELOG.md")"
[[ "$notes" =~ [^[:space:]] ]] || { echo "linux/CHANGELOG.md has no section \"## $version\"" >&2; exit 1; }
printf '%s\n\n' "$notes" | sed '/./,$!d'
cat <<EOF
安装：\`sudo apt install ./catcursor_${version}_amd64.deb\`（Ubuntu 22.04 及以上）
已安装 1.4.0 或更高版本：在小猫菜单里点「设置 → 检查并安装更新」即可。
首次安装且使用 Wayland 会话时，请注销并重新登录一次；之后更新不用注销。
EOF
