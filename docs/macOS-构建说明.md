# macOS 构建说明（详细版）

## 环境要求

| 项 | 要求 |
| --- | --- |
| macOS | 11.0 或更高（已在 macOS 26/27 + Swift 6.4 验证） |
| Xcode 命令行工具 | 需要（`xcode-select --install`） |
| 磁盘 | 约 2 GB（Xcode CLT） |
| 芯片 | 无所谓，Intel / Apple Silicon 都行；产物是 universal |

不需要 Xcode.app（几个 G 的那个），有命令行工具（CLT）就够。
本轮新增的 `IOKit` / `ApplicationServices` 框架由系统自带，不需要额外安装。

---

## 构建

```bash
cd <本包解压目录>
bash macos/build.sh
```

### 脚本做了什么

```bash
swiftc -O -swift-version 5 -target arm64-apple-macos11.0 \
    -framework AppKit -framework CoreGraphics -framework QuartzCore \
    -framework IOKit -framework ApplicationServices Sources/*.swift   → build/KaKaCat-arm64
swiftc ... x86_64 ...                                                  → build/KaKaCat-x86_64
lipo -create ...                            → KaKaCat.app/Contents/MacOS/KaKaCat
cp Info.plist / traced.json / skin.json / icon / LICENSE / NOTICE        → Resources
codesign --force --deep --sign ...          → 稳定证书或 ad-hoc 签名
ditto -c -k                                → KaKaCat-macOS-universal.zip
```

### 固定签名（推荐经常改代码时使用）

macOS 按代码签名记住「输入监控」授权；ad-hoc 签名每次重建指纹都会变，需要重新勾选。
执行一次：

```bash
bash macos/scripts/create-signing-cert.sh
```

会创建并导入一张自签名证书「KaKaCat Code Signing」，之后 `build.sh` 会自动使用。
也可以手动指定：

```bash
KAKACAT_SIGN_IDENTITY="你的证书名" bash macos/build.sh
```

分发给别人时，对方第一次仍需要在「输入监控」里手动勾选。

### 手动构建（如果脚本报错想排查）

```bash
# 单架构先试，报错更清楚
swiftc -O -swift-version 5 macos/Sources/*.swift -o /tmp/kakacat \
    -framework AppKit -framework IOKit -framework ApplicationServices
```

> 注意：`main.swift` 必须存在，且只有一个文件可以有顶层代码。

---

## 运行

```bash
open macos/build/KaKaCat.app
```

### 开启键盘联动

1. 猫头顶部点 `点击开启键盘联动` 胶囊（或菜单栏猫头 → `🔑 开启键盘联动（输入监控）…`）
2. 系统设置 → 隐私与安全性 → 输入监控 → 勾选 **KaKaCat**
3. 等 1–2 秒，胶囊消失、菜单顶部变成 `🟢 硬件级全状态监听中 (HID + EventTap)` 即成功。

没有授权也能正常待机/摸头/受惊/拖动；只是不跟键盘。菜单里的「演示打字动画」
不授权也能看键盘和爪子的效果。

### 被 Gatekeeper 拦

```bash
xattr -dr com.apple.quarantine macos/build/KaKaCat.app
```

### 查看日志

```bash
# 直接运行可执行文件，能看到 NSLog 输出
macos/build/KaKaCat.app/Contents/MacOS/KaKaCat

# 或者实时看统一日志
log stream --predicate 'process == "KaKaCat"' --level debug
```

启动时会打印：

```
[KaKaCat] skin layers loaded: 20
[KaKaCat] input status: 硬件级全状态监听中 (HID + EventTap)
```

如果 `skin layers loaded: 0` / 弹窗提示找不到 traced.json，说明资源没进包。

---

## 常见问题

| 现象 | 原因 | 解决 |
| --- | --- | --- |
| `xcrun: error: invalid active developer path` | 没装 CLT | `xcode-select --install` |
| `error: cannot find 'X' in scope` | Swift 代码问题 | 把报错整段发回来 |
| 启动弹窗「找不到 traced.json」 | 资源没进包 | 检查 `build.sh` 里复制 Resources 的几行 |
| 键盘没反应 | 没有「输入监控」权限 | 菜单 → 开启键盘联动；授权后等 1–2 秒 |
| 重建后键盘又没反应 | ad-hoc 签名变了 | 重新勾选「输入监控」，或改用固定证书 |
| 菜单栏没有图标 | `LSUIElement` 或 `NSStatusItem` 问题 | 确认 Info.plist，重启 app |
| 点不到小猫后面的窗口 | 智能穿透没生效 | 菜单开启「完全鼠标穿透」；按住 ⌥ 可操作小猫 |
| 猫在屏幕外 | 换过显示器/分辨率 | 菜单「重置到屏幕右下角」 |
| 键盘灯亮了但爪子没动 | 打字太快/修饰键被系统过滤 | 试菜单「演示打字动画」；确认不是安全输入框 |
| CPU 高 | 指针停在猫身上（30fps）或正在互动（60fps） | 移开指针会降到 10fps；属正常自适应 |

---

## 卸载

```bash
rm -rf /Applications/KaKaCat.app

# 开机自启
rm -f ~/Library/LaunchAgents/com.kakacat.pet.plist

# 位置记忆 / 权限提示标记
defaults delete com.kakacat.pet 2>/dev/null

# 「输入监控」里的条目可在系统设置里点减号移除
```

---

## 版本说明

当前 macOS 版功能：

- 呼吸、全局光标转头、眨眼、摸头三级、双击受惊跳跃、星星/小花粒子
- 2.5D 球面眼睛（逐点 warp + gaze）、捕猎状态（eyes_special）
- 键盘联动（IOHIDManager + CGEventTap）、左右爪按键分配、键帽字符/气泡、演示打字
- 尺寸 0.65–1.5x、怒气符号（菜单可演示）
- 智能鼠标穿透 + 完全穿透（⌥ 临时解锁）、右键菜单
- 夜间犯困、蓝色 z、位置记忆、开机自启
- 自适应帧率（4/10/24/30/60fps）、键盘/字符静态缓存
- 菜单「今日击键 / KPM」可验证全局键盘捕获；未授权时画布顶部有可点击的授权胶囊

后续可做：整头逐点 2.5D warp（默认关闭，CPU 成本高）、3 键「用脚按」彩蛋、
怒气符号。详见 `macOS-适配记录.md`。
