# KaKaCat

一只住在桌面角落的绿色描边外星小猫。

原生实现，三平台：**Windows**（C++17 / Win32 / GDI+）、**macOS**（Swift / AppKit）与 **Linux**（C++ / GTK3 / Cairo）。

## ⬇️ 下载

<p align="center">
  <a href="https://github.com/newseetee/kakacat/releases/latest/download/KaKaCat-macOS-universal.zip">
    <img src="https://img.shields.io/badge/Download_for_macOS-Universal-000000?style=for-the-badge&logo=apple&logoColor=white" height="44" alt="Download for macOS">
  </a>
  &nbsp;&nbsp;
  <a href="https://github.com/newseetee/kakacat/releases/latest/download/KaKaCat-Windows.zip">
    <img src="https://img.shields.io/badge/Download_for_Windows-No_install-0078D4?style=for-the-badge&logo=windows&logoColor=white" height="44" alt="Download for Windows">
  </a>
  &nbsp;&nbsp;
  <a href="https://github.com/newseetee/kakacat/releases/latest/download/KaKaCat-Linux-amd64.deb">
    <img src="https://img.shields.io/badge/Download_for_Linux-.deb-E95420?style=for-the-badge&logo=linux&logoColor=white" height="44" alt="Download .deb for Linux">
  </a>
</p>

| 平台 | 文件 | 大小 | 说明 |
| --- | --- | --- | --- |
| **macOS 11+** | [KaKaCat-macOS-universal.zip](https://github.com/newseetee/kakacat/releases/latest/download/KaKaCat-macOS-universal.zip) | 709 KB | universal，Apple Silicon + Intel 通用 |
| **Windows 7+** | [KaKaCat-Windows.zip](https://github.com/newseetee/kakacat/releases/latest/download/KaKaCat-Windows.zip) | 537 KB | 免安装，解压即用 |
| **Linux x86_64** | [KaKaCat-Linux-amd64.deb](https://github.com/newseetee/kakacat/releases/latest/download/KaKaCat-Linux-amd64.deb) | 134 KB | Debian / Ubuntu / Mint，`sudo dpkg -i` 或双击安装 |
| | [KaKaCat-Linux-x86_64.tar.gz](https://github.com/newseetee/kakacat/releases/latest/download/KaKaCat-Linux-x86_64.tar.gz) | 169 KB | 免安装版，解压即运行 |

> 按钮始终指向**最新版本**。历史版本、更新说明与 SHA256 校验和见 [Releases](https://github.com/newseetee/kakacat/releases)。
>
> macOS 包为 ad-hoc 签名，首次打开需放行：`xattr -dr com.apple.quarantine /Applications/KaKaCat.app`

![待机](screenshots/macos-idle.png)

## 功能

- 呼吸、眨眼、**全局光标转头**、摸头三级反馈（眯眼 → 大眼笑）
- **2.5D 球面眼睛**（逐点 warp + gaze）、**捕猎状态**（`eyes_special`）
- 双击受惊跳跃 + 红色感叹号，星星 / 小花粒子
- 键盘联动：全局硬件级按键监听，左右爪按 Windows 规则落键，键帽发光 + 按键气泡
- 键盘 / 鼠标道具，演示打字动画
- 智能鼠标穿透（只有猫身吃鼠标事件）+ 完全穿透（⌥ 临时解锁）
- 尺寸 0.65–1.5x、怒气符号（快速打字 / 菜单演示）
- 夜间犯困、蓝色 `z`、开机自启、位置记忆、菜单栏角色图标
- 自适应帧率（隐藏 4fps / 空闲 10fps / 互动最高 60fps）

| 待机 | 打字 | 捕猎 |
| --- | --- | --- |
| ![待机](screenshots/macos-idle.png) | ![打字](screenshots/macos-typing.png) | ![捕猎](screenshots/macos-hunt.png) |

## 平台支持

| 平台 | 状态 | 技术栈 | 最低系统 |
| --- | --- | --- | --- |
| Windows | 完整功能，已发布 | C++17 / Win32 / GDI+ | Windows 7+ |
| macOS | 完整功能，已发布 | Swift / AppKit | macOS 11.0+ |
| Linux | 完整功能，已实测 | C++ / GTK3 / Cairo | glibc ≥ 2.34，X11 会话 |

macOS 产物为 **universal 二进制**（arm64 + x86_64），Apple Silicon 与 Intel Mac 通用。
Linux 版已在 **Linux Mint 22.3 / Ubuntu 24.04（Cinnamon，X11）** 上编译并实测运行：
全局转头、键盘联动、键帽高亮、双击受惊、托盘菜单、智能穿透、位置记忆均正常。

| Linux：托盘菜单 | Linux：转头 | Linux：打字 |
| --- | --- | --- |
| ![托盘菜单](screenshots/linux-menu.png) | ![转头](screenshots/linux-gaze-4dirs.png) | ![打字](screenshots/linux-typing.png) |

## 快速开始

### macOS

需要 macOS 11+ 与 Xcode 命令行工具（`xcode-select --install`）。

```bash
cd macos
chmod +x build.sh
./build.sh
open build/KaKaCat.app
```

脚本会交叉编译 arm64 与 x86_64、用 `lipo` 合成 universal、拼装 `.app`、
复制皮肤与许可证、签名并打包成 `build/KaKaCat-macOS-universal.zip`。

首次使用键盘联动：点猫头顶部的 `点击开启键盘联动` 胶囊，在
**系统设置 → 隐私与安全性 → 输入监控** 里勾选 KaKaCat，等 1–2 秒即可。

> 如果你经常改代码：先执行一次 `bash macos/scripts/create-signing-cert.sh` 生成固定
> 签名证书，否则 ad-hoc 签名每次重建都会让「输入监控」授权失效，需要重新勾选。

若被 Gatekeeper 拦截：

```bash
xattr -dr com.apple.quarantine build/KaKaCat.app
```

详细步骤见 [macOS 构建说明](docs/macOS-构建说明.md)。

### Windows

需要 Zig 或 MSVC：

```bat
zig c++ -std=c++17 -O2 -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 ^
    src\main.cpp -o KaKaCat.exe ^
    -luser32 -lgdi32 -lgdiplus -lshell32 -ladvapi32 -lwinhttp -lwtsapi32 ^
    -Wl,--subsystem,windows -municode
```

运行需要同目录下的 `skins/alien_traced/` 皮肤数据。详见
[Windows 说明](windows/README.txt)。

### Linux

Debian / Ubuntu / Mint 可直接安装 deb：

```bash
sudo dpkg -i KaKaCat-Linux-amd64.deb
kakacat
```

免安装版解压即运行；或从源码构建：

```bash
cd linux
bash build.sh
./kakacat
```

需要 GTK3 / Cairo / X11 开发包。**没有 root 也能编译**：

```bash
bash linux/fetch-deps.sh   # 只下载开发头文件到 linux/.deps/，不装系统包
bash linux/build.sh
```

> Linux 版需要 **X11 会话**（或 Wayland 会话里的 XWayland）。纯 Wayland 下应用无法
> 全局监听键鼠，这是 Wayland 的安全设计。需要硬件级全键监听时，把用户加入 `input` 组：
> `sudo usermod -aG input "$USER"`，重新登录后生效。

详细说明、验收清单与已知限制见 [Linux 版说明](linux/README.md)。

## 目录结构

```
.github/workflows/macos.yml   CI：macOS 上构建 universal 包并上传产物
macos/
  Sources/                    Swift 源码（7 个文件）
  Resources/                  AppIcon.icns / MenuIcon.png
  scripts/                    可选：固定签名证书脚本
  Info.plist                  LSUIElement = 菜单栏程序
  build.sh                    构建脚本（arm64 + x86_64 → lipo → 签名 → zip）
windows/
  src/                        C++ 源码（8 个文件）
  skins/alien_traced/         皮肤数据（三平台共用）
linux/
  src/                        C++ 源码（6 个文件）
  skins/alien_traced/         同一份皮肤（构建自包含所需副本）
  build.sh                    构建（自动适配系统依赖 / 本地依赖）
  fetch-deps.sh               无 root 时把开发头文件下载到 .deps/
  install.sh / uninstall.sh   安装到 ~/.local
  set-menu-icon.sh            Cinnamon 开始菜单图标替换（可还原）
assets/source_art/            原始角色图层（18 张 PNG，720×640）
screenshots/                  效果图
tools/                        描摹脚本（改角色时才用）
docs/                         详细文档
LICENSE-KuroCat-MIT.txt       上游 MIT 许可（必须保留）
NOTICE.txt                    署名与修改说明
```

## 文档

| 文档 | 内容 |
| --- | --- |
| [macOS 构建说明](docs/macOS-构建说明.md) | 环境要求、构建、签名、运行、排错、卸载 |
| [源码说明](docs/源码说明.md) | 皮肤数据格式、双平台源码职责对照、关键实现、已知差异 |
| [macOS 适配记录](docs/macOS-适配记录.md) | 本轮 Mac 适配的改动、验证结果与已知限制 |
| [CI 自动构建](docs/CI-自动构建.md) | GitHub Actions 构建、下载产物、失败排查、发布 Release |
| [Linux 版说明](linux/README.md) | 安装、源码构建、验收清单、系统要求、相对交付版的改动 |

## 皮肤数据

三个平台共用同一份矢量皮肤，改皮肤不用改代码：

```
windows/skins/alien_traced/
  traced.json   全部矢量轮廓（20 个图层，约 173 KB）
  skin.json     锚点 + 键盘/鼠标配色 + 命中区
  icon.png      角色图标
```

`windows/skins/` 是唯一数据源；`linux/skins/` 是内容完全相同的副本（Linux 版需要
自包含构建与打包）。**改皮肤时两处都要更新**：

```bash
cp windows/skins/alien_traced/* linux/skins/alien_traced/
```

重做角色的流程见 [源码说明](docs/源码说明.md)。

## 许可

**代码采用 MIT 许可证** —— 见 [`LICENSE`](LICENSE)。可自由使用、修改、分发与商用，需保留版权声明。

**美术素材版权保留** —— 角色形象、矢量皮肤、图标、效果图**不在 MIT 范围内**。

### 不在 MIT 范围内的内容

| 路径 | 内容 |
| --- | --- |
| `assets/source_art/` | 原始角色图层（18 张 PNG） |
| `windows/skins/alien_traced/`<br>`linux/skins/alien_traced/` | 皮肤矢量数据与配色 |
| `macos/Resources/` | 应用图标与菜单栏图标 |
| `screenshots/` | 效果图 |

以上内容版权归 KaKaCat 作者所有，未经书面许可不得用于其他项目、商品或商业用途。
角色名称「KaKaCat」同样保留。

### 上游许可

本项目基于 [KuroCat](https://github.com/chanke17)（作者 chanke17，MIT 协议）修改而来，
键盘布局与输入监听引擎移植自 KuroCat 1.3.5。

依 MIT 协议要求，分发时**必须**保留以下两个文件：

- [`LICENSE-KuroCat-MIT.txt`](LICENSE-KuroCat-MIT.txt) — 上游版权声明与许可全文
- [`NOTICE.txt`](NOTICE.txt) — 本项目基于 KuroCat 的修改说明
