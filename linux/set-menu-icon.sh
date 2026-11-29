#!/usr/bin/env bash
# 把 Cinnamon 面板左下角（开始菜单按钮）的 Linux Mint 图标换成 KaKaCat 猫头。
#
#   bash set-menu-icon.sh            换成 KaKaCat
#   bash set-menu-icon.sh --restore  换回 Linux Mint 原图标
#
# 只改当前用户的 Cinnamon 配置，不动系统文件；改动前会自动备份。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
CONF_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/cinnamon/spices/menu@cinnamon.org"
ICON_DST="${XDG_DATA_HOME:-$HOME/.local/share}/cinnamon/kakacat-menu-icon.png"
ORIGINAL_ICON="linuxmint-logo-ring-symbolic"

if [ "${1:-}" = "--restore" ]; then
    MODE=restore
else
    MODE=apply
fi

# 只支持 Cinnamon
if ! command -v cinnamon >/dev/null 2>&1; then
    echo "[ERROR] 没检测到 Cinnamon 桌面。本脚本只适用于 Linux Mint Cinnamon。" >&2
    exit 1
fi
if [ ! -d "$CONF_DIR" ]; then
    echo "[ERROR] 找不到菜单小程序配置目录：$CONF_DIR" >&2
    echo "        请先打开一次开始菜单，或确认正在使用 Cinnamon。" >&2
    exit 1
fi

reload_cinnamon() {
    # 平滑重启 Cinnamon 外壳：窗口不丢，面板重建以应用新图标
    if command -v dbus-send >/dev/null 2>&1; then
        dbus-send --session --type=method_call \
            --dest=org.Cinnamon /org/Cinnamon org.Cinnamon.Eval \
            string:"global.reexec_self()" >/dev/null 2>&1 || true
    fi
}

if [ "$MODE" = "apply" ]; then
    SRC_ICON=""
    for cand in "$ROOT/skins/alien_traced/icon.png" \
                "$ROOT/kakacat.png" \
                "${XDG_DATA_HOME:-$HOME/.local/share}/kakacat/skins/alien_traced/icon.png"; do
        [ -f "$cand" ] && SRC_ICON="$cand" && break
    done
    if [ -z "$SRC_ICON" ]; then
        echo "[ERROR] 找不到 KaKaCat 图标（icon.png）。请在 KaKaCat 目录内运行本脚本。" >&2
        exit 1
    fi
    mkdir -p "$(dirname "$ICON_DST")"
    # 原图四周留白较多，直接放到 30px 的按钮上会显得偏小。
    # 有 Pillow 就裁掉透明边再居中补 10% 边距；没有就原样复制。
    if command -v python3 >/dev/null 2>&1 && python3 -c "import PIL" >/dev/null 2>&1; then
        python3 - "$SRC_ICON" "$ICON_DST" <<'PY2'
import sys
from PIL import Image
src, dst = sys.argv[1], sys.argv[2]
im = Image.open(src).convert('RGBA')
bbox = im.getbbox()
if bbox:
    im = im.crop(bbox)
w, h = im.size
side = max(1, int(max(w, h) * 1.10))
canvas = Image.new('RGBA', (side, side), (0, 0, 0, 0))
canvas.paste(im, ((side - w) // 2, (side - h) // 2), im)
canvas.resize((256, 256), Image.LANCZOS).save(dst)
PY2
        echo "==> 图标已就位（已裁掉留白）: $ICON_DST"
    else
        install -m 644 "$SRC_ICON" "$ICON_DST"
        echo "==> 图标已就位: $ICON_DST"
    fi
fi

changed=0
for f in "$CONF_DIR"/*.json; do
    [ -f "$f" ] || continue
    case "$f" in *.bak*) continue ;; esac
    if [ "$MODE" = "apply" ] && [ ! -f "$f.bak-kakacat" ]; then
        cp "$f" "$f.bak-kakacat"
        echo "==> 已备份: $(basename "$f").bak-kakacat"
    fi
    python3 - "$f" "$MODE" "$ICON_DST" "$ORIGINAL_ICON" <<'PY'
import json, sys
path, mode, icon_dst, original = sys.argv[1:5]
with open(path, encoding='utf-8') as fh:
    d = json.load(fh)
if 'menu-icon' not in d:
    sys.exit(0)
d['menu-custom']['value'] = True
d['menu-icon']['value'] = icon_dst if mode == 'apply' else original
if mode == 'apply':
    d['menu-icon-size']['value'] = 30
with open(path, 'w', encoding='utf-8') as fh:
    json.dump(d, fh, ensure_ascii=False, indent=4)
print("    %s -> %s" % (path.split('/')[-1], d['menu-icon']['value']))
PY
    changed=1
done

if [ "$changed" = "0" ]; then
    echo "[ERROR] 没有找到菜单小程序的配置文件。" >&2
    exit 1
fi

reload_cinnamon
sleep 2
if [ "$MODE" = "apply" ]; then
    echo "==> 完成。左下角菜单按钮现在显示 KaKaCat 猫头。"
    echo "    恢复原样: bash set-menu-icon.sh --restore"
else
    echo "==> 已恢复 Linux Mint 原图标。"
fi
