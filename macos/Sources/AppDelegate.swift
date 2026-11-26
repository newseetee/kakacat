import Cocoa

// MARK: - App 主体：透明悬浮窗 + 菜单栏图标 + 渲染循环 + 鼠标跟踪
final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuDelegate {

    private var panel: NSPanel!
    private var canvas: CanvasView!
    private var statusItem: NSStatusItem!
    private var timer: Timer?
    private var currentFPS: Double = 0
    private var lastTick = CACurrentMediaTime()
    private var physics = Physics()
    private var skin: Skin!

    private var dragOrigin: NSPoint = .zero
    private var dragStart: NSPoint = .zero
    private var isDragging = false
    private var lastGlobalCursorCanvas: CGPoint?
    private var lastPetCursor: CGPoint?

    private var visibleItem: NSMenuItem!
    private var topItem: NSMenuItem!
    private var passItem: NSMenuItem!
    private var autoStartItem: NSMenuItem!
    private var statusHeaderItem: NSMenuItem!
    private var permissionItem: NSMenuItem!
    private var statsItem: NSMenuItem!
    private var legendItem: NSMenuItem!

    private var fullClickThrough = UserDefaults.standard.bool(forKey: "KaKaCat.fullClickThrough")
    private var showingHand = false
    private let debugEnabled = ProcessInfo.processInfo.environment["KAKACAT_DEBUG"] == "1"
    private var debugTick = 0

    private let canvasSize = NSSize(width: 360, height: 320)
    private let positionKey = "KaKaCat.panelOrigin"
    private var scale: CGFloat = {
        let v = UserDefaults.standard.double(forKey: "KaKaCat.scale")
        if v <= 0 { return 1.0 }
        return min(1.5, max(0.65, CGFloat(v)))
    }()
    private var windowSize: NSSize {
        NSSize(width: canvasSize.width * scale, height: canvasSize.height * scale)
    }
    private var scaleMenu: NSMenu!

    func applicationDidFinishLaunching(_ notification: Notification) {
        guard let loadedSkin = Skin() else {
            let alert = NSAlert()
            alert.messageText = "找不到 traced.json"
            alert.informativeText = "请把 skins/alien_traced 放进 KaKaCat.app/Contents/Resources 里。"
            alert.runModal()
            NSApp.terminate(nil)
            return
        }
        skin = loadedSkin
        physics.configure(anchors: loadedSkin.anchors)
        if let raw = ProcessInfo.processInfo.environment["KAKACAT_SCALE"],
           let value = Double(raw) {
            scale = min(1.5, max(0.65, CGFloat(value)))
        }

        createStatusItem()
        createPanel()
        restorePosition()
        setupInputEngine()
        startLoop()

        // 用户之前开过自启时，顺便把 LaunchAgent 里的路径更新为当前 app 位置
        if isAutoStartEnabled() { _ = setAutoStartEnabled(true) }

        if ProcessInfo.processInfo.environment["KAKACAT_DEMO_TYPING"] == "1" {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.0) { [weak self] in
                self?.demoTyping()
            }
        }
        if ProcessInfo.processInfo.environment["KAKACAT_DEMO_ANGER"] == "1" {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.2) { [weak self] in
                self?.physics.forceAnger(seconds: 30)
            }
        }
        if let raw = ProcessInfo.processInfo.environment["KAKACAT_SCALE_APPLY"],
           let value = Double(raw) {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) { [weak self] in
                self?.applyScale(CGFloat(value))
            }
        }
        if ProcessInfo.processInfo.environment["KAKACAT_DEBUG_MENU"] == "1" {
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.0) { [weak self] in
                self?.statusItem.button?.performClick(nil)
            }
        }

        NotificationCenter.default.addObserver(self,
                                               selector: #selector(screenParametersChanged),
                                               name: NSApplication.didChangeScreenParametersNotification,
                                               object: nil)
    }

    func applicationWillTerminate(_ notification: Notification) {
        persistPosition()
        InputEngine.shared.flushStats()
        InputEngine.shared.stop()
    }

    // MARK: 键盘输入（IOHIDManager + CGEventTap，参考 KuroCat）
    private func setupInputEngine() {
        let engine = InputEngine.shared
        engine.onStatusChanged = { [weak self] status in
            NSLog("[KaKaCat] input engine: %@", status.rawValue)
            DispatchQueue.main.async {
                self?.canvas.permissionNeedsAttention = status.needsAttention
            }
        }
        engine.onKeyDown = { [weak self] key in
            DispatchQueue.main.async { self?.physics.triggerKeyDown(key) }
        }
        engine.onKeyUp = { [weak self] key in
            DispatchQueue.main.async { self?.physics.triggerKeyUp(key) }
        }
        engine.onMouseClick = { [weak self] button, isDown in
            DispatchQueue.main.async { self?.physics.triggerMouseClick(button: button, isDown: isDown) }
        }
        engine.start()
        NSLog("[KaKaCat] input status: %@", engine.status.rawValue)
        canvas.permissionNeedsAttention = engine.status.needsAttention
        if engine.status.needsAttention {
            statusItem.button?.toolTip = "KaKaCat：键盘联动未授权，打开菜单开启「输入监控」"
        }
    }

    // MARK: 窗口
    private func createPanel() {
        let size = windowSize
        let rect = NSRect(x: 0, y: 0, width: size.width, height: size.height)
        panel = NSPanel(contentRect: rect,
                        styleMask: [.borderless, .nonactivatingPanel],
                        backing: .buffered, defer: false)
        panel.isOpaque = false
        panel.backgroundColor = .clear
        panel.hasShadow = false
        panel.level = .floating
        panel.collectionBehavior = [.canJoinAllSpaces, .stationary, .ignoresCycle, .fullScreenAuxiliary]
        panel.ignoresMouseEvents = false
        panel.hidesOnDeactivate = false
        panel.isMovableByWindowBackground = false

        canvas = CanvasView(frame: rect, physics: physics, skin: skin)
        canvas.owner = self
        canvas.autoresizingMask = [.width, .height]
        canvas.legendFacingUser = UserDefaults.standard.bool(forKey: "KaKaCat.legendFacingUser")
        panel.contentView = canvas

        panel.setFrameOrigin(defaultOrigin())
        panel.orderFrontRegardless()
    }

    private func defaultOrigin() -> NSPoint {
        guard let screen = NSScreen.main else { return .zero }
        let vf = screen.visibleFrame
        let size = windowSize
        return NSPoint(x: vf.maxX - size.width - 24, y: vf.minY + 12)
    }

    private func restorePosition() {
        if let saved = UserDefaults.standard.string(forKey: positionKey) {
            let origin = NSPointFromString(saved)
            if isPositionUsable(origin) {
                panel.setFrameOrigin(origin)
                return
            }
        }
        resetPosition()
    }

    private func persistPosition() {
        guard let panel = panel else { return }
        UserDefaults.standard.set(NSStringFromPoint(panel.frame.origin), forKey: positionKey)
    }

    private func isPositionUsable(_ origin: NSPoint) -> Bool {
        let rect = NSRect(origin: origin, size: windowSize)
        for screen in NSScreen.screens {
            let visible = screen.visibleFrame.intersection(rect)
            if visible.width >= 120 && visible.height >= 80 { return true }
        }
        return false
    }

    private func resetPosition() {
        panel.setFrameOrigin(defaultOrigin())
        persistPosition()
    }

    @objc private func screenParametersChanged() {
        guard panel != nil else { return }
        if !isPositionUsable(panel.frame.origin) { resetPosition() }
    }

    private func startLoop() {
        lastTick = CACurrentMediaTime()
        setFrameRate(24)
    }

    /// 按状态切换定时器频率：互动 60fps、打字 30fps、靠近 24fps、远处 10fps、犯困 8fps、隐藏 4fps。
    /// 桌宠常驻后台，固定 60fps 会让 CPU 长期占用 ~20%，切帧率后能降一个数量级。
    private func setFrameRate(_ fps: Double) {
        guard fps != currentFPS || timer == nil else { return }
        currentFPS = fps
        timer?.invalidate()
        let newTimer = Timer(timeInterval: 1.0 / fps, repeats: true) { [weak self] _ in
            self?.tick()
        }
        newTimer.tolerance = 0.002
        RunLoop.main.add(newTimer, forMode: .common)
        timer = newTimer
    }

    private func tick() {
        let now = CACurrentMediaTime()
        // 低帧率时 dt 会变大，上限放宽到 0.25s；否则 10fps 下物理时间只走一半，
        // 呼吸、眨眼、犯困计时都会变慢。
        let dt = min(0.25, max(0.0, now - lastTick))
        lastTick = now
        guard dt > 0 else { return }

        // 全局键鼠：鼠标位置/速度没有权限限制；键盘走 InputEngine
        InputEngine.shared.pollMouse(dt: CGFloat(dt))
        let cursor = globalCursorCanvasPoint()
        var moved = false
        if let cursor = cursor, let last = lastGlobalCursorCanvas {
            moved = hypot(cursor.x - last.x, cursor.y - last.y) > 0.4
        }
        lastGlobalCursorCanvas = cursor

        // NSEvent 的 y 轴向上；画布 y 向下，给道具/捕猎用的速度翻转 y
        let rawVel = InputEngine.shared.mouseVelocity
        physics.updateInput(cursor: cursor,
                            velocity: CGVector(dx: rawVel.dx, dy: -rawVel.dy),
                            moved: moved,
                            leftDown: InputEngine.shared.leftMouseDown,
                            rightDown: InputEngine.shared.rightMouseDown)

        let local = localCanvasPoint()
        updatePetting(local, dt: CGFloat(dt))
        updateClickThrough(local)
        physics.step(dt: dt)
        canvas.needsDisplay = true

        if debugEnabled {
            debugTick += 1
            if debugTick % 30 == 0 {
                let localText = local.map { String(format: "(%.0f,%.0f)", $0.x, $0.y) } ?? "nil"
                NSLog("[KaKaCat debug] fps=%.0f local=%@ pet=%.2f sleep=%.2f yaw=%.2f pitch=%.2f hunt=%.2f keys=%d ignore=%d",
                      currentFPS, localText, physics.petIntensity, physics.sleepiness,
                      physics.headYaw.value, physics.headPitch.value,
                      physics.huntIntensity.value,
                      InputEngine.shared.activeKeys.count,
                      panel.ignoresMouseEvents ? 1 : 0)
            }
        }

        let hasSparkles = physics.particles.contains(where: { $0.kind != .sleepZ })
        let animating = physics.isStartled || physics.petIntensity > 0.02
            || hasSparkles || isDragging || physics.isTyping
            || physics.huntIntensity.value > 0.05 || physics.mouseRecentlyMoved
        let fps: Double
        if !panel.isVisible {
            fps = 4
        } else if animating {
            fps = 60
        } else if physics.sleepiness > 0.5 {
            fps = 8
        } else if local != nil {
            fps = 30          // 指针在窗口内时保持流畅的穿透判定
        } else if !mouseIsNearPanel() {
            fps = 10          // 鼠标不在附近时只保留呼吸/眨眼，省电
        } else {
            fps = 24
        }
        setFrameRate(fps)
    }

    /// 鼠标是否靠近小猫窗口（用于决定要不要跑高帧率）
    private func mouseIsNearPanel() -> Bool {
        guard let panel = panel, panel.isVisible else { return false }
        let f = panel.frame
        let m = NSEvent.mouseLocation
        let dx = max(max(f.minX - m.x, 0), m.x - f.maxX)
        let dy = max(max(f.minY - m.y, 0), m.y - f.maxY)
        return dx * dx + dy * dy <= 220 * 220
    }

    // MARK: 鼠标
    /// 全局指针 → 画布坐标（允许在窗口外，负数/超出 360×320 都行）
    private func globalCursorCanvasPoint() -> CGPoint? {
        guard let panel = panel else { return nil }
        let frame = panel.frame
        let sx = frame.width / canvasSize.width
        let sy = frame.height / canvasSize.height
        guard sx > 0.01, sy > 0.01 else { return nil }
        let mouse = NSEvent.mouseLocation
        return CGPoint(x: (mouse.x - frame.minX) / sx,
                       y: (frame.maxY - mouse.y) / sy)
    }

    /// 全局鼠标位置 → 画布坐标（左上原点，y 向下）；不在窗口内返回 nil
    private func localCanvasPoint() -> CGPoint? {
        guard panel.isVisible, let frame = panel?.frame else { return nil }
        let sx = frame.width / canvasSize.width
        let sy = frame.height / canvasSize.height
        let mouse = NSEvent.mouseLocation
        let local = CGPoint(x: (mouse.x - frame.minX) / sx,
                            y: (frame.maxY - mouse.y) / sy)
        guard local.x >= 0, local.y >= 0,
              local.x <= canvasSize.width, local.y <= canvasSize.height else { return nil }
        return local
    }

    /// 摸头/摸背：头部悬停会慢慢眯眼；滑动按 Windows 版的 energy 累计
    private func updatePetting(_ local: CGPoint?, dt: CGFloat) {
        guard let local = local else {
            lastPetCursor = nil
            physics.endPetting()
            return
        }
        let overHead = skin.headZone.contains(local)
        let overBody = skin.bodyZone.contains(local)
        let delta = lastPetCursor.map { hypot(local.x - $0.x, local.y - $0.y) } ?? 0
        if overHead || overBody {
            physics.petTick(overHead: overHead, overBody: overBody,
                            point: local, delta: delta, dt: dt)
            lastPetCursor = local
        } else {
            lastPetCursor = nil
            physics.endPetting()
        }
    }

    /// 智能鼠标穿透：只有指针在猫头/身体命中区上才接收鼠标事件，
    /// 透明区域和键盘区域直接穿到后面的窗口（参考 KuroCat OverlayWindow）。
    private func updateClickThrough(_ local: CGPoint?) {
        guard panel.isVisible, !isDragging else {
            if isDragging && panel.ignoresMouseEvents {
                panel.ignoresMouseEvents = false
            }
            return
        }

        let optionHeld = NSEvent.modifierFlags.contains(.option)
        let overPill = local.map { canvas.isOverPermissionPill($0) } ?? false
        let overCat = overPill || (local.map { $0.y < 236 && skin.isOverCat($0) } ?? false)

        let shouldIgnore: Bool
        if fullClickThrough && !optionHeld {
            shouldIgnore = true
        } else {
            shouldIgnore = !overCat
        }
        if panel.ignoresMouseEvents != shouldIgnore {
            panel.ignoresMouseEvents = shouldIgnore
        }

        if overCat && !fullClickThrough {
            if !showingHand {
                NSCursor.openHand.set()
                showingHand = true
            }
        } else if showingHand {
            NSCursor.arrow.set()
            showingHand = false
        }
    }

    // MARK: 拖动
    func beginDrag(with event: NSEvent) {
        guard panel != nil, !panel.ignoresMouseEvents else { return }
        isDragging = true
        dragOrigin = panel.frame.origin
        dragStart = NSEvent.mouseLocation
    }

    func continueDrag(with event: NSEvent) {
        guard isDragging, let panel = panel else { return }
        let now = NSEvent.mouseLocation
        panel.setFrameOrigin(NSPoint(x: dragOrigin.x + (now.x - dragStart.x),
                                     y: dragOrigin.y + (now.y - dragStart.y)))
    }

    func endDrag() {
        guard isDragging else { return }
        isDragging = false
        persistPosition()
    }

    // MARK: 菜单栏
    private func createStatusItem() {
        statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.squareLength)
        if let button = statusItem.button {
            if let path = Bundle.main.path(forResource: "MenuIcon", ofType: "png"),
               let image = NSImage(contentsOfFile: path) {
                image.size = NSSize(width: 18, height: 18)
                image.isTemplate = true          // 跟随浅色/深色菜单栏自动反色
                button.image = image
                button.imageScaling = .scaleProportionallyDown
            } else {
                button.title = "🐱"
            }
            button.toolTip = "KaKaCat 外星猫桌面宠物"
        }

        let menu = NSMenu()
        menu.autoenablesItems = false
        menu.delegate = self

        statusHeaderItem = NSMenuItem(title: "⌨️ 键盘联动状态", action: nil, keyEquivalent: "")
        statusHeaderItem.isEnabled = false

        permissionItem = NSMenuItem(title: "🔑 开启键盘联动（输入监控）…",
                                    action: #selector(openInputMonitoring), keyEquivalent: "")
        permissionItem.target = self
        statsItem = NSMenuItem(title: "⌨️ 今日击键 0 · KPM 0", action: nil, keyEquivalent: "")
        statsItem.isEnabled = false

        visibleItem = NSMenuItem(title: "隐藏小猫", action: #selector(toggleVisible), keyEquivalent: "")
        topItem = NSMenuItem(title: "窗口置顶", action: #selector(toggleTop), keyEquivalent: "")
        passItem = NSMenuItem(title: "完全鼠标穿透（按住 ⌥ 可临时操作）",
                              action: #selector(toggleClickThrough), keyEquivalent: "")
        autoStartItem = NSMenuItem(title: "开机自动启动", action: #selector(toggleAutoStart), keyEquivalent: "")
        let demoItem = NSMenuItem(title: "演示打字动画", action: #selector(demoTyping), keyEquivalent: "")
        let angerItem = NSMenuItem(title: "演示怒气符号", action: #selector(demoAnger), keyEquivalent: "")
        legendItem = NSMenuItem(title: "键帽字符面向用户", action: #selector(toggleLegends), keyEquivalent: "")
        scaleMenu = NSMenu()
        let scales: [(String, CGFloat)] = [
            ("迷你 (0.65x)", 0.65),
            ("偏小 (0.85x)", 0.85),
            ("标准 (1.0x)", 1.0),
            ("偏大 (1.25x)", 1.25),
            ("超大 (1.5x)", 1.5)
        ]
        for (title, value) in scales {
            let item = NSMenuItem(title: title, action: #selector(selectScale(_:)), keyEquivalent: "")
            item.target = self
            item.representedObject = NSNumber(value: Double(value))
            scaleMenu.addItem(item)
        }
        let scaleParent = NSMenuItem(title: "尺寸大小", action: nil, keyEquivalent: "")
        scaleParent.submenu = scaleMenu
        let resetItem = NSMenuItem(title: "重置到屏幕右下角", action: #selector(resetToCorner), keyEquivalent: "")
        let quitItem = NSMenuItem(title: "退出 KaKaCat", action: #selector(quit), keyEquivalent: "q")

        menu.addItem(statusHeaderItem)
        menu.addItem(statsItem)
        menu.addItem(permissionItem)
        menu.addItem(.separator())
        for item in [visibleItem!, passItem!, topItem!, autoStartItem!, demoItem, angerItem, legendItem!, scaleParent, resetItem] {
            item.target = self
            menu.addItem(item)
        }
        menu.addItem(.separator())
        quitItem.target = self
        menu.addItem(quitItem)

        topItem.state = .on
        passItem.state = fullClickThrough ? .on : .off
        statusItem.menu = menu
    }

    func menuNeedsUpdate(_ menu: NSMenu) {
        let status = InputEngine.shared.status
        statusHeaderItem.title = (status.needsAttention ? "⚠️ " : "🟢 ") + status.rawValue
        permissionItem.isHidden = !status.needsAttention
        statsItem.title = String(format: "⌨️ 今日击键 %d · KPM %d · 摸猫 %d 次",
                                 InputEngine.shared.totalKeystrokesToday,
                                 InputEngine.shared.currentKPM,
                                 physics.totalPetSessions)
        statusItem.button?.toolTip = status.needsAttention
            ? "KaKaCat：键盘联动未授权，打开菜单开启「输入监控」"
            : "KaKaCat 外星猫桌面宠物"
        visibleItem.title = (panel?.isVisible ?? true) ? "隐藏小猫" : "显示小猫"
        topItem.state = (panel?.level == .floating) ? .on : .off
        passItem.state = fullClickThrough ? .on : .off
        autoStartItem.state = isAutoStartEnabled() ? .on : .off
        legendItem.state = (canvas?.legendFacingUser ?? false) ? .on : .off
        for item in scaleMenu.items {
            let value = (item.representedObject as? NSNumber)?.doubleValue ?? 1
            item.state = abs(scale - CGFloat(value)) < 0.01 ? .on : .off
        }
    }

    @objc func openInputMonitoring() {
        NSApp.activate(ignoringOtherApps: true)
        InputEngine.shared.requestPermissionsAndOpenSettings()
    }

    @objc private func toggleVisible() {
        if panel.isVisible {
            panel.orderOut(nil)
        } else {
            panel.orderFrontRegardless()
        }
    }

    @objc private func toggleTop() {
        panel.level = (panel.level == .floating) ? .normal : .floating
        if panel.level == .floating { panel.orderFrontRegardless() }
    }

    @objc private func toggleClickThrough() {
        fullClickThrough.toggle()
        UserDefaults.standard.set(fullClickThrough, forKey: "KaKaCat.fullClickThrough")
        if fullClickThrough {
            isDragging = false
            panel.ignoresMouseEvents = true
        }
    }

    @objc private func demoAnger() {
        physics.forceAnger(seconds: 3.0)
    }

    @objc private func toggleLegends() {
        canvas.legendFacingUser.toggle()
        UserDefaults.standard.set(canvas.legendFacingUser, forKey: "KaKaCat.legendFacingUser")
    }

    // MARK: 尺寸
    @objc private func selectScale(_ sender: NSMenuItem) {
        guard let number = sender.representedObject as? NSNumber else { return }
        applyScale(CGFloat(number.doubleValue))
    }

    private func applyScale(_ newScale: CGFloat) {
        let clamped = min(1.5, max(0.65, newScale))
        guard abs(clamped - scale) > 0.001 else { return }
        let oldFrame = panel.frame
        scale = clamped
        UserDefaults.standard.set(Double(clamped), forKey: "KaKaCat.scale")

        let size = windowSize
        var origin = NSPoint(x: oldFrame.midX - size.width / 2, y: oldFrame.minY)
        if !isPositionUsable(origin), let screen = NSScreen.main {
            let vf = screen.visibleFrame
            origin.x = min(max(origin.x, vf.minX), vf.maxX - size.width)
            origin.y = min(max(origin.y, vf.minY), vf.maxY - size.height)
        }
        panel.setFrame(NSRect(origin: origin, size: size), display: true)
        canvas.frame = NSRect(origin: .zero, size: size)
        canvas.needsDisplay = true
        lastGlobalCursorCanvas = nil
        persistPosition()
    }

    @objc private func resetToCorner() {
        resetPosition()
    }

    /// 无需输入监控权限的本地演示：让小猫依次按出 "kakacat"
    @objc private func demoTyping() {
        let keys: [PhysicalKey] = [.k, .a, .k, .a, .c, .a, .t]
        for (i, key) in keys.enumerated() {
            DispatchQueue.main.asyncAfter(deadline: .now() + Double(i) * 0.14) { [weak self] in
                guard let self = self else { return }
                self.physics.triggerKeyDown(key)
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.07) { [weak self] in
                    self?.physics.triggerKeyUp(key)
                }
            }
        }
    }

    @objc private func quit() {
        NSApp.terminate(nil)
    }

    // MARK: 右键菜单
    func showContextMenu(with event: NSEvent) {
        guard let menu = statusItem.menu else { return }
        NSMenu.popUpContextMenu(menu, with: event, for: canvas)
    }

    // MARK: 开机自启（LaunchAgent；ad-hoc 签名下也能稳定工作）
    private var launchAgentURL: URL {
        FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/LaunchAgents", isDirectory: true)
            .appendingPathComponent("com.kakacat.pet.plist")
    }

    private func isAutoStartEnabled() -> Bool {
        FileManager.default.fileExists(atPath: launchAgentURL.path)
    }

    @discardableResult
    private func setAutoStartEnabled(_ enable: Bool) -> Bool {
        let fm = FileManager.default
        let url = launchAgentURL
        if enable {
            do {
                try fm.createDirectory(at: url.deletingLastPathComponent(),
                                       withIntermediateDirectories: true)
                let plist: [String: Any] = [
                    "Label": "com.kakacat.pet",
                    "ProgramArguments": ["/usr/bin/open", "-a", Bundle.main.bundlePath],
                    "RunAtLoad": true,
                    "KeepAlive": false
                ]
                let data = try PropertyListSerialization.data(fromPropertyList: plist,
                                                              format: .xml, options: 0)
                try data.write(to: url, options: .atomic)
                return true
            } catch {
                return false
            }
        } else {
            do {
                if fm.fileExists(atPath: url.path) { try fm.removeItem(at: url) }
                return true
            } catch {
                return false
            }
        }
    }

    @objc private func toggleAutoStart() {
        _ = setAutoStartEnabled(!isAutoStartEnabled())
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { false }
}
