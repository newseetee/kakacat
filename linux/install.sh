#!/usr/bin/env bash
# 把 KaKaCat 安装到当前用户（默认 ~/.local），不需要 root。
# 可用 PREFIX=/usr/local bash install.sh 指定安装前缀。
set -euo pipefail
ROOT="$(cd "$(dirname "$0")" && pwd)"
PREFIX="${PREFIX:-$HOME/.local}"
BIN="$PREFIX/bin"
DATA="$PREFIX/share/kakacat"
ICON="$PREFIX/share/icons/hicolor/256x256/apps"

if [ ! -x "$ROOT/kakacat" ]; then
    if [ -f "$ROOT/src/main.cpp" ]; then
        echo "==> 还没有编译，先构建"
        bash "$ROOT/build.sh"
    else
        echo "[ERROR] 找不到 kakacat 可执行文件" >&2
        exit 1
    fi
fi

# 先确认这台电脑能跑起来，别装完才发现打不开
if ! VERSION_OUT="$("$ROOT/kakacat" --version 2>&1)"; then
    cat >&2 <<EOF
[ERROR] 这个安装包在本机无法运行：
  $VERSION_OUT

常见原因：
  1. CPU 架构不匹配：当前是 $(uname -m)，本包是 x86_64。
     ARM 机器（飞腾/鲲鹏/麒麟 ARM）请用源码自行编译：bash build.sh
  2. 缺少图形库：安装 libgtk-3-0 与 libxi6
  3. glibc 太旧：本二进制需要 glibc >= 2.34（Ubuntu 22.04+/Debian 12+）。
     老系统请在本机从源码编译。
EOF
    exit 1
fi
echo "==> $VERSION_OUT"

# 关掉正在运行的旧版，避免覆盖后新旧两个进程同时存在
pkill -x kakacat >/dev/null 2>&1 || true
sleep 0.3

install -d "$BIN" "$DATA/skins/alien_traced" "$ICON" "$PREFIX/share/applications"
# 原子替换：先写 .new 再 mv，避免安装中断留下半个可执行文件
install -m 755 "$ROOT/kakacat" "$BIN/kakacat.new"
mv -f "$BIN/kakacat.new" "$BIN/kakacat"

install -m 644 "$ROOT/skins/alien_traced/traced.json" "$DATA/skins/alien_traced/"
install -m 644 "$ROOT/skins/alien_traced/skin.json" "$DATA/skins/alien_traced/"
install -m 644 "$ROOT/skins/alien_traced/icon.png" "$DATA/skins/alien_traced/"
install -m 644 "$ROOT/skins/alien_traced/icon.png" "$ICON/kakacat.png"

# 许可证与第三方声明：MIT 协议要求随分发保留
[ -f "$ROOT/LICENSE-KuroCat-MIT.txt" ] && install -m 644 "$ROOT/LICENSE-KuroCat-MIT.txt" "$DATA/"
[ -f "$ROOT/NOTICE.txt" ] && install -m 644 "$ROOT/NOTICE.txt" "$DATA/"
[ -f "$ROOT/README.md" ] && install -m 644 "$ROOT/README.md" "$DATA/"

sed "s|^Exec=.*|Exec=$BIN/kakacat|" "$ROOT/kakacat.desktop" > "$PREFIX/share/applications/kakacat.desktop"
chmod 644 "$PREFIX/share/applications/kakacat.desktop"

if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$PREFIX/share/applications" 2>/dev/null || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -f -t "$PREFIX/share/icons/hicolor" 2>/dev/null || true
fi

echo "==> 已安装到 $BIN/kakacat"
echo "    皮肤: $DATA/skins/alien_traced"
echo "    启动: kakacat   （或应用菜单里的 KaKaCat外星猫桌宠）"
case ":$PATH:" in
    *":$BIN:"*) ;;
    *) echo "    提示: $BIN 不在 PATH 里，可用 $BIN/kakacat 启动" ;;
esac
