#!/usr/bin/env bash
# 卸载 KaKaCat（默认从 ~/.local），保留用户配置。
# 想连配置一起删：rm -rf ~/.config/kakacat
set -euo pipefail
PREFIX="${PREFIX:-$HOME/.local}"
rm -f "$PREFIX/bin/kakacat"
rm -rf "$PREFIX/share/kakacat"
rm -f "$PREFIX/share/icons/hicolor/256x256/apps/kakacat.png"
rm -f "$PREFIX/share/applications/kakacat.desktop"
rm -f "${XDG_CONFIG_HOME:-$HOME/.config}/autostart/kakacat.desktop"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$PREFIX/share/applications" 2>/dev/null || true
fi
echo "==> 已卸载 KaKaCat（配置 ~/.config/kakacat 保留）"
