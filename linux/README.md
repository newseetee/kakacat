# KaKaCat Linux 版

外星小猫桌面宠物 KaKaCat 的 **Linux 原生移植**：GTK3 透明置顶窗 + Cairo 矢量渲染
+ XInput2 / evdev 全局键鼠监听。皮肤用 KaKaCat 的 `skins/alien_traced/traced.json`
矢量数据（20 个图层），不是 KuroCat 的程序化黑猫。

本版本已在 **Linux Mint 22.3 / Ubuntu 24.04（Cinnamon，X11）** 上
编译通过并实测运行：全局转头、键盘联动、键帽高亮、按键气泡、双击受惊、
右键菜单、托盘图标、智能鼠标穿透、位置记忆均正常。

---

## 一、直接运行（免安装）

```bash
cd KaKaCat-Linux-x86_64
./kakacat            # 右下角出现小猫，托盘出现图标
```

`kakacat` 是已编译好的 x86_64 二进制，无需安装任何东西。

## 二、安装到当前用户

```bash
bash install.sh      # 默认装到 ~/.local，不需要 root
kakacat              # 之后随时从终端启动
```

也可以在应用菜单里找到「KaKaCat 外星猫桌宠」。

卸载：

```bash
bash uninstall.sh
```

## 可选：把开始菜单按钮换成 KaKaCat

Linux Mint 的 Cinnamon 桌面支持自定义菜单按钮图标：

```bash
bash set-menu-icon.sh            # 左下角按钮换成 KaKaCat 猫头
bash set-menu-icon.sh --restore  # 换回 Linux Mint 原图标
```

改动只作用于当前用户（`~/.config/cinnamon/spices/menu@cinnamon.org/`），
改之前自动备份为 `*.bak-kakacat`，不碰任何系统文件。
执行后会平滑重启 Cinnamon 外壳（已打开的窗口不会丢）。

图标副本放在 `~/.local/share/cinnamon/kakacat-menu-icon.png`，是独立于程序的
位置，所以之后卸载 KaKaCat 也不会让菜单按钮变成空白。

## 三、从源码构建

### 1. 装编译依赖（三选一）

Debian / Ubuntu / 统信 UOS / 麒麟：

```bash
sudo apt update
sudo apt install build-essential pkg-config \
    libgtk-3-dev libcairo2-dev libx11-dev libxi-dev libxtst-dev
```

Arch：`sudo pacman -S base-devel pkgconf gtk3 cairo libx11 libxi`
Fedora：`sudo dnf install gcc-c++ pkgconf gtk3-devel cairo-devel libX11-devel libXi-devel`

**不想动系统 / 没有 root**：仓库里带了 `fetch-deps.sh`，只把开发头文件下载到
本目录 `.deps/`，不装任何系统包：

```bash
bash fetch-deps.sh   # 只需联网一次
bash build.sh
```

### 2. 编译

```bash
bash build.sh
# 产物: ./kakacat
# 加 --clean 可先清理旧产物
```

`build.sh` 会自动判断：系统有开发包就用系统的；没有但存在 `.deps/sysroot`
就用本地依赖；都没有则打印安装指引。

---

## 四、跑起来后应该看到什么

| # | 操作 | 应该看到 |
| --- | --- | --- |
| 1 | 启动 | 屏幕右下角出现绿描边外星猫 + 键盘 + 鼠标道具，托盘出现猫头像 |
| 2 | 在屏幕上任意位置移动鼠标 | 猫头、眼睛跟着光标转（不需要光标在窗口内） |
| 3 | 鼠标停在头顶不动 | 约 0.4 秒后眯眼笑 |
| 4 | 在头顶左右滑 3 趟 | 白+绿大眼笑，冒黄色星星 / 粉色花 |
| 5 | 双击猫身 | 跳一下 + 三个红感叹号 + 落地弹一下 |
| 6 | 左键拖动 | 换位置，重启后位置还在 |
| 7 | 正常打字 | 爪子按对应键、键帽发光、冒 `[K] [A] [C]` 气泡 |
| 8 | 右键猫身 / 点托盘图标 | 弹出中文设置菜单 |
| 9 | 菜单「尺寸大小」 | 0.5 / 0.65 / 0.85 / 1.0 / 1.25 / 1.5 倍整体缩放，重启保留 |
| 10 | 菜单「演示打字动画」 | 依次按 `kakacat` 几个键，演示联动效果 |
| 11 | 菜单「演示怒气符号」 | 头顶冒红/白怒气符号（与星星/小花互斥） |
| 12 | 鼠标移到窗口透明区域 | 点击穿透到后面的窗口（智能穿透） |
| 13 | 闲置约 1 分钟 | 眯眼犯困，冒蓝色 `z`（23 点后更容易困） |
| 14 | 菜单「退出 KaKaCat」 | 干净退出，不留残余进程 |

---

## 五、系统要求与已知限制

- **需要 X11 会话**（或 Wayland 登录会话里的 XWayland）。纯 Wayland 下应用无法
  全局监听键鼠，这是 Wayland 的安全设计，不是本程序的缺陷。登录时选 “Xorg” 即可。
- 二进制要求 **glibc ≥ 2.34**（Ubuntu 22.04+ / Debian 12+ / Mint 21+）。
  更老的系统请在本机从源码编译（`bash build.sh`）。
- **全局键盘**：优先用 XInput2（不需要任何权限）。要拿到硬件级全状态
  （含游戏、Wayland 场景），需要能读 `/dev/input/event*`：
  ```bash
  sudo usermod -aG input "$USER"   # 重新登录后生效
  ```
  不加入也能正常待机、转头、摸头、拖动，只是键盘联动走 XInput2 通道。
- `GtkStatusIcon` 托盘在 GNOME 原生会话可能不显示（GNOME 移除了传统托盘），
  Cinnamon / KDE / XFCE / MATE / 统信 / 麒麟均正常。GNOME 下可用右键菜单操作。
- 没有自动更新、没有多皮肤切换、没有 KuroCat 的「用脚按」彩蛋。
  这些是刻意删除的：自动更新会去下载 KuroCat 的安装包覆盖掉 KaKaCat 自己。

---

## 六、目录说明

```
kakacat                编译好的可执行文件
skins/alien_traced/    角色皮肤（traced.json 矢量轮廓 / skin.json 配色与命中区 / icon.png）
src/
  main.cpp             入口：GTK 窗口、托盘、菜单、帧调度、穿透、自启动、拖动
  KaKaCatRenderer.hpp  绘制：键盘/鼠标/身体/五官/手臂 IK/粒子/感叹号
  TracedSkin.hpp       traced.json → Cairo 路径（Catmull-Rom 平滑）+ 2.5D 球面眼睛
  CatPhysics.hpp       呼吸、跟随、眨眼、摸头分级、受惊、犯困、键帽发光
  InputEngine.hpp      全局输入：XInput2 (XI2) + evdev 双通道
  KeyMap.hpp           65% 键盘布局与物理键映射（来自 KuroCat，MIT）
build.sh               构建脚本（自动适配系统依赖 / 本地依赖）
fetch-deps.sh          无 root 下载开发头文件到 .deps/
install.sh             安装到 ~/.local
uninstall.sh           卸载
```

可用环境变量 `KAKACAT_SKIN_DIR=/path/to/skin` 指定皮肤目录。

---

## 七、相对交付包源码本的改动

1. **删除 KuroCat 自动更新子系统**（原 `main.cpp` 会在启动后向
   `kurocat-download.app.workbuddy.host` 查询版本并下载 KuroCat 覆盖自身，
   等于把 KaKaCat 换成 KuroCat）。同时删除版本扫描、`redirectToNewestInstalledCopy`
   等联动逻辑。
2. `build.sh` 重写为三模式自适应，新增 `fetch-deps.sh`（无 root 编译）。
3. 去掉对 glibc 2.38 专属符号的依赖（`__isoc23_strtol` / `__isoc23_sscanf` /
   `__isoc23_strtoul` / C23 `hypot`），把运行门槛从 2.38 降到 **2.34**。
4. 皮肤 JSON 数字解析改为自带实现，不再走 `std::strtod` / `std::strtoul`。
5. 清理 `-Wall -Wextra` 全部告警，二进制现在零告警编译。
6. 补全 `LICENSE-KuroCat-MIT.txt` / `NOTICE.txt` 随包分发。
7. **修复 HiDPI 下鼠标转头圆心错位**：`XQueryPointer` 返回屏幕物理像素，而 GTK 的窗口
   位置/尺寸是逻辑像素。在 `Xft.dpi=192` 这类 2 倍缩放的桌面上，猫会拿到「两倍距离」
   的鼠标坐标，表现为转头迟钝、像在以屏幕中心为圆心而不是以自己为圆心。
   现在光标坐标按显示器缩放换算，并随窗口所在显示器动态更新。
8. 尺寸档位增加「极小 0.5x」。在 2 倍缩放的桌面上（`Xft.dpi=192`），
   `kakacat` 逻辑画布是 360×320，0.5x 时窗口正好等于 360×320 物理像素，
   也就是 1:1 映射，反而比更大档位更锐利。
9. 转头圆点校准到 `skin.json` 的 `eyeL`/`eyeR` 中点（原来用的是 KuroCat 的 seat 锚点
   `{184,226}` 与硬编码的 y=124，比真实眼睛位置偏上约 26 画布单位）。

---

## 八、许可

角色形象、美术素材版权归 KaKaCat 作者所有。
代码基于开源项目 **KuroCat**（作者 chanke17，MIT 协议）修改，
许可全文见 `LICENSE-KuroCat-MIT.txt`，修改说明见 `NOTICE.txt`。
分发时必须保留这两个文件。
