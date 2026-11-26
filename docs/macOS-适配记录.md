# KaKaCat · macOS 适配记录

> 本轮以**完整解读 Windows 版 KaKaCat**（`CatPhysics.hpp` / `SkinPack.hpp` / `TracedSkin.hpp` /
> `InputEngine.hpp` / `KeyMap.hpp` / `CatRenderer.hpp`）为准，并对照 KuroCat 1.3.5 的 macOS
> 全局键鼠与 2.5D 实现，把 macOS 版从“能跑”补到“行为对齐 Windows”。

## 一、结果

- 全局鼠标：**光标在屏幕任何位置**都会转头看你；快速移动触发捕猎；点击会驱动小老鼠和左爪。
- 全局键盘：IOHIDManager + CGEventTap 真全局监听；按键按 Windows 版规则分配给左右爪，
  键帽发光、冒按键气泡；菜单里能看到**今日击键数 / KPM**（本机实测已累计捕获 270 次击键）。
- 2.5D：头部旋转 + **眼睛逐点球面投影 + gaze**（Windows 版 `drawWarped` 同款）；转头时眼睛有透视/视差。
- 捕猎：鼠标速度 > 1500 px/s 进入捕猎，身体压低、头下沉、尾巴加速、不眨眼；
  眼睛按 Windows 原版切到 `eyes_special`（已按要求删除叠加大圆瞳孔）。
- 键帽字符：65% 键盘每个键都有字符（默认朝小猫，可菜单切换为朝用户）。
- 手臂：按 Windows `drawTracedArm` 的“取 press 图层最远点 → 绕肩旋转 → 沿臂拉伸”实现，
  打字时真正落到键帽上；鼠标最近动过时**左爪搭在小老鼠上**。
- 尺寸：菜单「尺寸大小」支持 0.65 / 0.85 / 1.0 / 1.25 / 1.5x，窗口和绘制等比缩放。
- 怒气：打字过快（KPM > 60）时头顶出现红色 `anger_mark`；菜单「演示怒气符号」可直接看。

![待机](../screenshots/macos-idle.png)

## 二、全局鼠标（Windows `InputEngine::pollMouse` + `CatPhysics` 转头）

- `NSEvent.mouseLocation` 每帧采样（不需要任何权限），换算到窗口画布坐标，**允许在窗口外**。
- 用头部屏幕位置算 `dx/290, dy/260`，限制在单位圆内 → `headYaw/headPitch` 弹簧。
  实测日志：光标在窗口外 `local=nil` 时，`yaw/pitch` 仍随光标位置变化，例如
  `yaw=0.15 pitch=-1.00`（右上） → `yaw=-1.00 pitch=0.08`（左下）。
- 鼠标速度（`InputEngine.mouseVelocity`）> 1500 px/s 时 `huntIntensity` 上升；
  小老鼠道具按速度做 ±5px 跟随，左键/右键按下有绿色高光和弹簧位移。
- 鼠标最近 2.2s 内动过 → 左爪目标变成 `mouseBase + offset + (2,-3)`；
  这时左臂画在头后面（对应 Windows 的 `leftPawOnMouse`）。
- 光标在猫身上时显示张开手；透明区域/键盘区域点击穿透（智能穿透逻辑保留）。

## 三、全局键盘（IOHIDManager + CGEventTap）

- `InputEngine` 双层监听：`IOHIDManager`（硬件级 NKRO，游戏/输入法都收）+ `CGEventTap`
  （触摸板、虚拟按键、鼠标点击）；授权后自动启动，无需重启。
- `Physics.triggerKeyDown` 记录按下的键，按 Windows 规则分配：
  - `prefersLeftPaw` 的键 → 左爪；其余 → 右爪；
  - 最近 0.14s 内按过的键保持“按下”姿态，避免快速点按看不到；
  - 一侧没有键、另一侧 ≥2 个时，按画布 x 坐标拆成左右两爪。
- 键帽辉光 4.5/s 衰减；`FloatingKeycap` 气泡（如 `[W]`、`[P]`、`[左键]`）从键位弹出。
- 菜单新增 `⌨️ 今日击键 N · KPM N · 摸猫 N 次`，直接验证全局捕获是否工作。
- 没授权时，画布顶部会出现一个可点击的胶囊：
  `⌨️ 点击开启键盘联动` → 直接打开「系统设置 → 隐私与安全性 → 输入监控」。

![打字](../screenshots/macos-typing.png)

## 四、2.5D 球面转头（Windows `drawWarped`）

- 头部：刚体旋转 + 横向压缩（与 Windows 版一致；整头逐点 warp 会被 CoreGraphics 的
  抗锯齿路径填充拖慢数倍，本轮没有默认开启）。
- 眼睛：`SphereWarp(center=head, rx=92, ry=70, yaw*0.30, depthGain=0.05)` 逐点投影；
  再加上 `eyeGaze` 视差、`pitchFaceShift / pitchSplitShift` 上下半区位移、
  开心眼 0.90 缩放 + 左右各外移 4px。转头时近侧眼睛变大、远侧变小，确实有 2.5D 感。
- 头部位置由 `bodyShiftX + bodyTilt*36 + headYaw*7.5` 驱动，身体/肩点/手臂跟随同一套变换。

![转头](../screenshots/macos-look.png)

## 五、捕猎状态（Windows 原版 eyes_special）

- 触发：鼠标速度 > 1500 px/s 且不在摸头状态；`huntIntensity` 弹簧上升。
- 表现：`bodySquash` 压低、`headOffsetY + 10.5`、尾巴加速、不眨眼、头部弹簧更硬。
- 眼睛：按 Windows 原版优先级直接切 `eyes_special`；**不再叠加自定义的大圆瞳孔/高光**。
- 左爪通常同时搭在小老鼠上，形成“左爪鼠标、右爪键盘”的姿态。

![捕猎](../screenshots/macos-hunt.png)

## 六、尺寸大小

- 菜单「尺寸大小」：迷你 0.65x / 偏小 0.85x / 标准 1.0x / 偏大 1.25x / 超大 1.5x。
- 窗口尺寸 = 360×320 × scale；绘制 context 统一缩放，矢量/键盘缓存保持清晰。
- 缩放以底边中心为锚点，自动夹回屏幕内；比例和位置都写入 UserDefaults。
- 光标 → 画布坐标、命中椭圆、智能穿透、授权胶囊点击都按比例换算。
- 实测：1.5x 窗口 540×480；0.65x 窗口 234×208，文字/键盘仍可辨认。

## 七、怒气符号

- `kpmValue > 60` 开始积累 `angryLevel`（220 KPM 到 1），快速打字时出现；
  菜单「演示怒气符号」可立即触发 3 秒，方便验收。
- 绘制 `anger_mark`：头顶左侧固定锚点，跟随头部旋转/位移；白色外描边 + 红色主体，
  alpha 随怒气渐入，同时有轻微 14Hz 脉动。
- 怒气 > 0.55 时眼睛切 `eyes_special`，尾巴摆速也随怒气提高；摸头开心时不显示怒气。
- **怒气与星星/小花互斥**：怒气符号显示时不再生成星星/小花，已经存在的也会立即清除，
  两者不会同时出现。

![怒气](../screenshots/macos-anger.png)

## 八、键帽字符 / 键盘 / 鼠标

- 65% 键盘布局来自 `KeyMap`；底盘 + 键帽静态部分缓存成 2x 位图，字符单独用 flipped
  `NSImage` 缓存，每帧只画一张图 + 按下的键 + 光晕。
- 字符默认**朝向小猫**（Windows 版行为）；菜单 `键帽字符面向用户` 可切换为正向阅读。
- 小老鼠按 Windows 的椭圆几何重画：阴影、主体、左右键绿色高光、滚轮、边框、0.22° 倾斜。
- 按键气泡在猫/键盘上层，带弹出缩放和淡出。

![摸头开心](../screenshots/macos-happy.png)

## 九、性能

- 键盘/鼠标/字符全部缓存；实测离屏 720×640 渲染：
  - 待机：约 **2.6 ms/帧**（10fps ≈ 2.6% 单核；60fps ≈ 16%）
  - 打字 / 捕猎：约 **2.7–3.1 ms/帧**
- 帧率策略：隐藏 4fps、空闲 10fps、指针在窗口内 30fps、互动（摸头/受惊/打字/捕猎/鼠标移动）60fps。
- 本机（Apple Silicon VM）空闲 `top` 约 3–4%，与上一版持平；互动时短暂升高。

## 十、权限（关键）

1. 首次运行若没有输入监控权限，猫头顶部会出现 `点击开启键盘联动` 胶囊；
2. 点它 → 系统设置 → 隐私与安全性 → **输入监控** → 勾选 KaKaCat；
3. 等 1–2 秒，菜单顶部变成 `🟢 硬件级全状态监听中 (HID + EventTap)`，胶囊消失。
4. 菜单的 `今日击键` 开始增长，就说明全局键盘捕获成功。

> **本次交付的 app 是最后重新签名过的版本**。macOS 会因 ad-hoc 签名的 cdhash 变化
> 把之前的「输入监控」授权作废，所以第一次打开会看到授权胶囊；点它勾选一次即可。
> 之后**不要再重建**，或者先执行 `bash macos/scripts/create-signing-cert.sh` 固定证书，
> 再用 `bash macos/build.sh`，后续重建就不会丢授权。

## 十一、验证记录

- `swiftc` 0 warning / 0 error；universal `x86_64 + arm64`；`codesign --verify --deep --strict` 通过。
- 全局光标：日志 `local=nil` 时 `yaw/pitch` 随屏幕光标变化（右上 `0.15/-1.00`，左下 `-1.00/0.08`）。
- 全局键盘：上一轮授权状态下 `KaKaCat.TodayKeys` 实测 270，`InputEngine` 状态
  `硬件级全状态监听中`；最后重建后授权被 macOS 重置，点授权胶囊重新勾选即可。
- 演示打字：菜单「演示打字动画」两只爪子按 `kakacat`，键帽发光、冒出 `[K] [A] [C] [T]` 气泡。
- 捕猎：速度 3200 px/s 下 `hunt=0.99`，`eyes_special` + 左爪鼠标。
- 尺寸：1.5x 窗口 540×480、0.65x 窗口 234×208，光标坐标换算正常。
- 怒气：`forceAnger` + 70 帧后 `angryLevel≈1`，`anger_mark` 与 `eyes_special` 正常。
- 睡眠：夜间系数 1、闲置 90s 后 `sleepiness=1.0`，冒蓝色 `z`。
- 截图：`screenshots/` 下 6 张全部来自当前渲染器。

## 十二、备份

本轮改动前已备份全部代码：

- `backup/KaKaCat-源码备份-20261126-204412.zip`（zip）
- `backup/KaKaCat-源码备份-20261126-204418.tar.gz`（tar.gz，中文文件名更可靠）
- 同一份 tar.gz 也复制到了 `~/Downloads/KaKaCat-源码备份-20261126-204418.tar.gz`

备份包含 `macos/`、`windows/`、`assets/`、`tools/`、文档、截图和 `.github`；
不含 `macos/build/` 与 `交付-Windows-v1.0/` 这类构建产物。

## 十三、已知限制 / 后续

- **头部**只做刚体旋转 + 眼睛球面投影（Windows 版同款）；整头逐点球面 warp 已实验过，
  但 CoreGraphics AA 填充成本约翻 3 倍，默认没开。要 KuroCat 那种整头变形可以再加开关。
- 键盘默认 180° 朝向小猫，字符也朝小猫；需要正向阅读可在菜单切换。
- 3 键「用脚按」彩蛋按你的要求不做。
- 头部仍是刚体旋转 + 眼睛球面投影；整头逐点 warp 可作为高保真开关后续加。
- 开机自启是 LaunchAgent，app 移动位置后下次启动会自动更新路径。
- 输入监控依赖系统授权，卸载/重建后可能需要重新勾选。
