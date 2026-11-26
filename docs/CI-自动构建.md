# CI 自动构建（GitHub Actions）

推送代码后由 GitHub Actions 在 macOS 上自动构建 universal 包，不需要本地有 Mac 就能拿到产物。

## 触发条件

工作流文件：`.github/workflows/macos.yml`

| 触发方式 | 说明 |
| --- | --- |
| `push` 到 `main`（或 `master`） | 且改动涉及 `macos/**` 或工作流文件本身才触发 |
| 手动触发 | 仓库 → Actions → 选择工作流 → `Run workflow` |

只改文档或 `windows/` 不会触发构建，避免浪费 Actions 额度。

## 构建流程

1. 检出代码（`actions/checkout@v4`）
2. 打印工具链版本（`sw_vers`、`xcodebuild -version`、`swiftc --version`）
3. 在 `macos/` 下执行 `./build.sh` —— 与本地构建完全一致
4. `lipo -info` 检查产物架构
5. 上传 `macos/build/KaKaCat-macOS-universal.zip` 作为 artifact

构建机为 `macos-14`（Apple Silicon），`build.sh` 内部用 `-target` 交叉编译 x86_64，
因此不需要 Intel 机器也能产出 universal 包。

## 下载产物

网页：仓库 → **Actions** → 点进最新的成功运行 → 页面底部 **Artifacts** →
下载 `KaKaCat-macOS-universal`。

命令行（需要 `gh` CLI）：

```bash
gh run list --limit 5
gh run download --name KaKaCat-macOS-universal -D ./out
ls -lh ./out
```

## 验收清单

```bash
cd ./out && unzip -o KaKaCat-macOS-universal.zip
lipo -info KaKaCat.app/Contents/MacOS/KaKaCat    # 应含 arm64 与 x86_64
ls -l KaKaCat.app/Contents/Resources/            # traced.json 必须在
xattr -dr com.apple.quarantine KaKaCat.app
open KaKaCat.app
```

启动后应当：

- 菜单栏出现角色头像（模板图，不是 emoji）
- 屏幕右下角出现绿色描边的外星小猫，面前有键盘和小鼠标
- 鼠标在它头上左右滑三趟 → 大眼笑脸 + 星星/小花
- 双击身上任意位置 → 跳起 + 三个红色感叹号
- 鼠标移到透明区域或键盘上 → 点击穿透到后面的窗口

## 失败排查

```bash
gh run view <run-id> --log-failed 2>&1 | tail -120
```

| 现象 | 原因 | 处理 |
| --- | --- | --- |
| `error: cannot find 'X' in scope` | Swift 代码问题 | 看报错行修代码 |
| `type mismatch` / `CGFloat` / `Double` | Swift 类型问题 | 同上 |
| 运行时弹窗「找不到 traced.json」 | 资源没进包 | 检查 `build.sh` 里复制 Resources 的几行 |
| `lipo: ... are not the same architecture` | 只编出一种架构 | 检查 `-target` 参数是否都加了 |
| `code object is not signed at all` | 签名步骤失败 | 检查 `codesign --force --deep --sign -` 是否执行 |
| Actions 一直 `queued` | 仓库未允许 Actions | Settings → Actions → General → Allow all actions |

## 发布 Release

```bash
git tag v1.0-macos
git push origin v1.0-macos

gh release create v1.0-macos \
   ./out/KaKaCat-macOS-universal.zip \
   --title "KaKaCat v1.0 (macOS)" \
   --notes "首版 macOS 原生构建（arm64 + x86_64）。角色基于 KaKaCat 原创形象，代码基于 KuroCat (MIT)。"
```

> **不要把编译产物提交进仓库**。`macos/build/` 已列入 `.gitignore`，
> 二进制通过 Actions artifact 或 Release 附件分发，这样仓库体积保持很小。

## 工作流依赖的路径

以下路径被工作流和脚本直接引用，**改名会导致构建失败**：

```
.github/workflows/macos.yml
macos/build.sh
macos/Info.plist
macos/Sources/
macos/Resources/
windows/skins/alien_traced/     ← build.sh 从这里取皮肤
LICENSE-KuroCat-MIT.txt
NOTICE.txt
```
