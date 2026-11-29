#!/usr/bin/env bash
# KaKaCat Linux 构建脚本
#
# 三种工作模式，自动选择：
#   1) 系统已装 GTK3/Cairo/X11 开发包  -> 直接用系统 pkg-config
#   2) 没装开发包，但存在 .deps/sysroot -> 用随包的本地依赖编译（无需 root）
#   3) 都没有                          -> 提示如何装依赖 / 如何生成 .deps
#
# 用法:
#   bash build.sh            正常编译
#   bash build.sh --clean    先清理再编译
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
OUT="$ROOT/kakacat"
SRC="$ROOT/src/main.cpp"
DEPS="$ROOT/.deps/sysroot"

PKG_LIST=(gtk+-3.0 cairo x11 xi)

if [ "${1:-}" = "--clean" ]; then
    rm -f "$OUT"
    echo "==> 已清理旧产物"
fi

if [ ! -f "$SRC" ]; then
    echo "[ERROR] 找不到 $SRC" >&2
    exit 1
fi
if [ ! -f "$ROOT/skins/alien_traced/traced.json" ]; then
    echo "[ERROR] 缺少 skins/alien_traced/traced.json" >&2
    exit 1
fi
if ! command -v g++ >/dev/null 2>&1; then
    echo "[ERROR] 需要 g++。Debian/Ubuntu: sudo apt install build-essential" >&2
    exit 1
fi

have_system_deps() {
    command -v pkg-config >/dev/null 2>&1 || return 1
    local p
    for p in "${PKG_LIST[@]}"; do
        pkg-config --exists "$p" 2>/dev/null || return 1
    done
}

if have_system_deps; then
    echo "==> 使用系统 GTK3/Cairo/X11 开发包"
    MODE=system
    CFLAGS_BUILD="$(pkg-config --cflags "${PKG_LIST[@]}")"
    LIBS_BUILD="$(pkg-config --libs "${PKG_LIST[@]}")"
elif [ -d "$DEPS" ] && command -v pkg-config >/dev/null 2>&1; then
    # 本地依赖目录：头文件来自 .deps/sysroot，运行时库用系统已装的（版本与发行版一致）
    LIBDIR="$(ls -d "$DEPS"/usr/lib/*-linux-gnu* 2>/dev/null | head -1)"
    PCDIR="$(ls -d "$DEPS"/usr/lib/*-linux-gnu*/pkgconfig 2>/dev/null | head -1)"
    if [ -z "$LIBDIR" ] || [ -z "$PCDIR" ]; then
        echo "[ERROR] $DEPS 结构不完整，请重新运行 bash fetch-deps.sh" >&2
        exit 1
    fi
    echo "==> 系统缺少开发包，使用本地依赖: $DEPS"
    MODE=sysroot
    export PKG_CONFIG_LIBDIR="$PCDIR:$DEPS/usr/share/pkgconfig"
    CFLAGS_BUILD="$(PKG_CONFIG_SYSROOT_DIR="$DEPS" pkg-config --cflags "${PKG_LIST[@]}")"
    LIBS_BUILD="$(pkg-config --libs "${PKG_LIST[@]}") -L$LIBDIR"
else
    cat >&2 <<'EOF'
[ERROR] 找不到 GTK3 / Cairo / X11 开发包。

二选一：

A. 用系统包管理器安装（需要 root，推荐）：
   Debian/Ubuntu/统信/麒麟:
     sudo apt update
     sudo apt install build-essential pkg-config \
         libgtk-3-dev libcairo2-dev libx11-dev libxi-dev libxtst-dev
   Arch:   sudo pacman -S base-devel pkgconf gtk3 cairo libx11 libxi
   Fedora: sudo dnf install gcc-c++ pkgconf gtk3-devel cairo-devel libX11-devel libXi-devel

B. 不想动系统（不需要 root，只往本目录下载头文件）：
     bash fetch-deps.sh
     bash build.sh
EOF
    exit 1
fi

echo "==> 编译 KaKaCat (C++17 / GTK3 + Cairo + XInput2 + evdev) [$MODE]"
# shellcheck disable=SC2086
g++ -std=c++17 -O2 -Wall -Wextra \
    "$SRC" -o "$OUT" \
    $CFLAGS_BUILD $LIBS_BUILD \
    -pthread -lm

if command -v strip >/dev/null 2>&1; then
    strip "$OUT" || true
fi

if command -v objdump >/dev/null 2>&1; then
    NEED="$(objdump -T "$OUT" 2>/dev/null | grep -o 'GLIBC_[0-9][0-9.]*' | sort -uV | tail -1 || true)"
    echo "==> 需要 ${NEED:-unknown}"
fi
echo "==> 完成: $OUT"
"$OUT" --version 2>/dev/null || true
