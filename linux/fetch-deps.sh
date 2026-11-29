#!/usr/bin/env bash
# 把 GTK3/Cairo/X11 的开发文件（头文件 + .pc）下载到 ./.deps/sysroot，
# 全程不需要 root，不修改系统。之后 bash build.sh 会自动使用它们。
#
# 只适用于 Debian/Ubuntu 系（用 apt-get download）。其他发行版用系统包管理器即可。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
DEPS="$ROOT/.deps/sysroot"
CACHE="$ROOT/.deps/debs"

if ! command -v apt-get >/dev/null 2>&1 || ! command -v dpkg-deb >/dev/null 2>&1; then
    echo "[ERROR] 需要 apt-get 和 dpkg-deb（Debian/Ubuntu 系）。" >&2
    echo "        其他发行版请直接用系统包管理器安装开发包，再运行 build.sh。" >&2
    exit 1
fi

PKGS=(
    libgtk-3-dev libcairo2-dev libx11-dev libxi-dev libxtst-dev
    libglib2.0-dev libpango1.0-dev libgdk-pixbuf-2.0-dev libatk1.0-dev
    libatk-bridge2.0-dev libatspi2.0-dev libdbus-1-dev
    libxext-dev libxrender-dev libxfixes-dev libxcomposite-dev libxdamage-dev
    libxinerama-dev libxrandr-dev libxcursor-dev libxft-dev
    libxcb1-dev libxau-dev libxdmcp-dev xtrans-dev x11proto-dev
    libxcb-render0-dev libxcb-shm0-dev
    libfreetype-dev libfontconfig-dev libpixman-1-dev libpng-dev
    libepoxy-dev libglvnd-dev libegl-dev libgl-dev
    libxkbcommon-dev libwayland-dev wayland-protocols
    libfribidi-dev libharfbuzz-dev libgraphite2-dev libdatrie-dev libthai-dev
    libpcre2-dev libffi-dev libzstd-dev liblzma-dev libbz2-dev
    libjpeg-dev libjpeg-turbo8-dev libwebp-dev libtiff-dev
    libdeflate-dev libsharpyuv-dev libbrotli-dev
    libmount-dev libselinux1-dev libsepol-dev libblkid-dev uuid-dev
    libexpat1-dev libicu-dev zlib1g-dev shared-mime-info
)

echo "==> 下载 ${#PKGS[@]} 个开发包（只下载，不安装到系统）"
mkdir -p "$CACHE" "$DEPS"
cd "$CACHE"
# 已经下过的跳过
apt-get download "${PKGS[@]}" 2>&1 | grep -v '^已下载\|^获取:' || true

echo "==> 解包到 $DEPS"
shopt -s nullglob
for d in "$CACHE"/*.deb; do
    dpkg-deb -x "$d" "$DEPS"
done
shopt -u nullglob

echo "==> 修正 .so 开发链接（dev 包里的链接指向 .so.N，运行时库已在系统里）"
LIBDIR="$(ls -d "$DEPS"/usr/lib/*-linux-gnu* 2>/dev/null | head -1)"
if [ -z "$LIBDIR" ]; then
    echo "[ERROR] 解包失败：$DEPS 下没有 usr/lib/*-linux-gnu*" >&2
    exit 1
fi
SYS_LIBDIR="/usr/lib/$(basename "$LIBDIR")"
fixed=0
for f in "$LIBDIR"/*.so; do
    [ -e "$f" ] && continue
    base="$(basename "$f")"
    cand="$(ls "$SYS_LIBDIR/${base}".* 2>/dev/null | head -1 || true)"
    if [ -n "$cand" ]; then
        ln -sf "$cand" "$f"
        fixed=$((fixed + 1))
    fi
done
echo "    修复了 $fixed 个链接"

echo "==> 验证"
export PKG_CONFIG_LIBDIR="$(ls -d "$DEPS"/usr/lib/*-linux-gnu*/pkgconfig | head -1):$DEPS/usr/share/pkgconfig"
if PKG_CONFIG_SYSROOT_DIR="$DEPS" pkg-config --cflags gtk+-3.0 cairo x11 xi >/dev/null 2>&1; then
    echo "==> 就绪。现在运行: bash build.sh"
else
    echo "[ERROR] pkg-config 仍无法解析依赖，请把下面输出发回来：" >&2
    PKG_CONFIG_SYSROOT_DIR="$DEPS" pkg-config --cflags gtk+-3.0 cairo x11 xi >&2 || true
    exit 1
fi
