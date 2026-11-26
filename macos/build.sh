#!/bin/bash
# 构建 KaKaCat.app（universal: arm64 + x86_64），并做 ad-hoc 签名
set -euo pipefail

cd "$(dirname "$0")"

APP_NAME="KaKaCat"
BUILD_DIR="build"
APP_DIR="$BUILD_DIR/$APP_NAME.app"
SKIN_DIR="../windows/skins/alien_traced"

rm -rf "$BUILD_DIR"
mkdir -p "$APP_DIR/Contents/MacOS" "$APP_DIR/Contents/Resources"

echo "==> 编译 arm64"
swiftc -O -whole-module-optimization -swift-version 5 \
    -target arm64-apple-macos11.0 \
    -framework AppKit -framework CoreGraphics -framework QuartzCore \
    -framework IOKit -framework ApplicationServices \
    -o "$BUILD_DIR/${APP_NAME}-arm64" \
    Sources/*.swift

echo "==> 编译 x86_64"
swiftc -O -whole-module-optimization -swift-version 5 \
    -target x86_64-apple-macos11.0 \
    -framework AppKit -framework CoreGraphics -framework QuartzCore \
    -framework IOKit -framework ApplicationServices \
    -o "$BUILD_DIR/${APP_NAME}-x86_64" \
    Sources/*.swift

echo "==> 合并 universal"
lipo -create "$BUILD_DIR/${APP_NAME}-arm64" "$BUILD_DIR/${APP_NAME}-x86_64" \
     -output "$APP_DIR/Contents/MacOS/$APP_NAME"
chmod +x "$APP_DIR/Contents/MacOS/$APP_NAME"

echo "==> 放入 Info.plist 与皮肤"
cp Info.plist "$APP_DIR/Contents/Info.plist"
if [ -f Resources/AppIcon.icns ]; then
    cp Resources/AppIcon.icns "$APP_DIR/Contents/Resources/"
fi
if [ -f Resources/MenuIcon.png ]; then
    cp Resources/MenuIcon.png "$APP_DIR/Contents/Resources/"
fi
if [ -d "$SKIN_DIR" ]; then
    cp "$SKIN_DIR/traced.json" "$APP_DIR/Contents/Resources/"
    cp "$SKIN_DIR/skin.json"   "$APP_DIR/Contents/Resources/"
    if [ -f "$SKIN_DIR/icon.png" ]; then
        cp "$SKIN_DIR/icon.png" "$APP_DIR/Contents/Resources/"
    fi
else
    echo "!! 找不到皮肤目录 $SKIN_DIR"
    exit 1
fi

# MIT 协议要求分发时保留原项目版权声明与许可全文，一并放进 app 包。
for f in ../LICENSE-KuroCat-MIT.txt ../NOTICE.txt; do
    [ -f "$f" ] && cp "$f" "$APP_DIR/Contents/Resources/"
done

echo "==> 签名"
# macOS 的「输入监控」授权与签名身份绑定。ad-hoc 签名每次重建 cdhash 都会变，
# 需要重新授权；如果本机有稳定证书（例如 "KaKaCat Code Signing"），优先使用。
SIGN_IDENTITY="${KAKACAT_SIGN_IDENTITY:-}"
if [ -z "$SIGN_IDENTITY" ] && security find-identity -p codesigning 2>/dev/null | grep -q '"KaKaCat Code Signing"'; then
    SIGN_IDENTITY="KaKaCat Code Signing"
fi
if [ -z "$SIGN_IDENTITY" ]; then
    SIGN_IDENTITY="$(security find-identity -v -p codesigning 2>/dev/null | awk -F'"' '/Developer ID Application:|Apple Development:/{print $2; exit}')"
fi

if [ -n "$SIGN_IDENTITY" ]; then
    echo "    使用证书: $SIGN_IDENTITY"
    codesign --force --deep --sign "$SIGN_IDENTITY" --identifier "com.kakacat.pet" "$APP_DIR"
else
    echo "    ad-hoc 签名（重建后可能需要在「输入监控」里重新勾选 KaKaCat）"
    echo "    可用 KAKACAT_SIGN_IDENTITY=\"证书名\" 指定稳定签名证书。"
    codesign --force --deep --sign - --identifier "com.kakacat.pet" "$APP_DIR"
fi

echo "==> 打包 zip"
(cd "$BUILD_DIR" && ditto -c -k --sequesterRsrc --keepParent "$APP_NAME.app" "${APP_NAME}-macOS-universal.zip")

echo "完成: $BUILD_DIR/${APP_NAME}-macOS-universal.zip"
lipo -info "$APP_DIR/Contents/MacOS/$APP_NAME"
