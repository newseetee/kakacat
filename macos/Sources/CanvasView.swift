import Cocoa

// MARK: - 画布：按 Windows 版 SkinPack::drawTraced 的顺序重实现
// 鼠标/键盘 → 尾巴 → 身体(逐点收放) → 脖子补丁 → 左臂(搭鼠标时在头后)
// → 头 → 眼睛(球面 warp) → 感叹号 → 右臂/左臂 → 键帽气泡 → 粒子
final class CanvasView: NSView {

    var physics: Physics
    var skin: Skin
    weak var owner: AppDelegate?
    /// 离屏截图/渲染时关掉权限提示
    var suppressPermissionPill = false
    /// 由 AppDelegate / InputEngine 状态回调更新，避免每帧调用 TCC 查询
    var permissionNeedsAttention = false
    /// 键帽字符是否朝向用户（默认与 Windows 版一致：朝向小猫）
    var legendFacingUser = false {
        didSet { if oldValue != legendFacingUser { legendImage = nil } }
    }

    private var keyboardCache: CGImage?
    private var legendImage: NSImage?
    private var bodyBottom: CGFloat = 241.5
    private var tailShapeKey = "tail_02"
    private var tailRootPoint: CGPoint?

    init(frame: NSRect, physics: Physics, skin: Skin) {
        self.physics = physics
        self.skin = skin
        super.init(frame: frame)
        wantsLayer = true
        layer?.backgroundColor = NSColor.clear.cgColor
        bodyBottom = skin.maxY("body_base") ?? 241.5
        tailRootPoint = skin.leftmostPoint(tailShapeKey)
    }

    required init?(coder: NSCoder) { fatalError() }

    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }
    override func acceptsFirstMouse(for event: NSEvent?) -> Bool { true }

    // MARK: 鼠标
    override func mouseDown(with event: NSEvent) {
        let viewP = convert(event.locationInWindow, from: nil)
        let sx = max(0.01, bounds.width / 360.0)
        let sy = max(0.01, bounds.height / 320.0)
        let p = CGPoint(x: viewP.x / sx, y: viewP.y / sy)
        if isOverPermissionPill(p) {
            owner?.openInputMonitoring()
            return
        }
        if event.clickCount >= 2 {
            physics.triggerStartle()
            needsDisplay = true
            return
        }
        owner?.beginDrag(with: event)
    }
    override func mouseDragged(with event: NSEvent) { owner?.continueDrag(with: event) }
    override func mouseUp(with event: NSEvent) { owner?.endDrag() }
    override func rightMouseDown(with event: NSEvent) { owner?.showContextMenu(with: event) }

    // MARK: 绘制
    override func draw(_ dirtyRect: NSRect) {
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.setShouldAntialias(true)
        ctx.clear(bounds)

        // 画布逻辑尺寸固定 360×320；窗口尺寸可变（尺寸菜单），这里统一缩放。
        let sx = bounds.width / 360.0
        let sy = bounds.height / 320.0
        ctx.saveGState()
        ctx.scaleBy(x: sx, y: sy)

        // Windows 版道具始终画在角色后面
        drawMouseProp(ctx)
        drawKeyboard(ctx)

        drawCat(ctx)
        drawFloatingKeycaps(ctx)
        drawParticles(ctx)
        if !suppressPermissionPill && permissionNeedsAttention {
            drawPermissionPill(ctx)
        }
        ctx.restoreGState()
    }

    // MARK: 输入监控提示胶囊（点击直接去系统设置）
    private var permissionPillRect: CGRect {
        CGRect(x: 180 - 78, y: 12, width: 156, height: 26)
    }

    func isOverPermissionPill(_ p: CGPoint) -> Bool {
        permissionNeedsAttention && permissionPillRect.contains(p)
    }

    private func drawPermissionPill(_ ctx: CGContext) {
        let rect = permissionPillRect
        ctx.saveGState()
        ctx.setFillColor(NSColor(calibratedWhite: 0, alpha: 0.16).cgColor)
        ctx.addPath(CGPath(roundedRect: rect.offsetBy(dx: 0, dy: 2),
                           cornerWidth: 13, cornerHeight: 13, transform: nil))
        ctx.fillPath()
        ctx.setFillColor(NSColor(srgbRed: 249.0 / 255, green: 248.0 / 255,
                                 blue: 243.0 / 255, alpha: 0.97).cgColor)
        ctx.addPath(CGPath(roundedRect: rect, cornerWidth: 13, cornerHeight: 13, transform: nil))
        ctx.fillPath()
        ctx.setStrokeColor(NSColor(srgbRed: 41.0 / 255, green: 41.0 / 255,
                                   blue: 46.0 / 255, alpha: 1).cgColor)
        ctx.setLineWidth(1.2)
        ctx.addPath(CGPath(roundedRect: rect, cornerWidth: 13, cornerHeight: 13, transform: nil))
        ctx.strokePath()

        let text = NSAttributedString(string: "点击开启键盘联动", attributes: [
            .font: NSFont.systemFont(ofSize: 11, weight: .semibold),
            .foregroundColor: NSColor(srgbRed: 31.0 / 255, green: 31.0 / 255,
                                      blue: 36.0 / 255, alpha: 1)
        ])
        let sz = text.size()
        text.draw(at: CGPoint(x: rect.midX - sz.width * 0.5, y: rect.midY - sz.height * 0.5))
        ctx.restoreGState()
    }

    private func drawCat(_ ctx: CGContext) {
        let ph = physics
        let yaw = ph.headYaw.value
        let pitch = ph.headPitch.value
        let tiltDeg = ph.headTilt.value * 180.0 / CGFloat.pi
        let breathWave = sin(ph.time * 2.1)

        let stP = ph.startleProgress
        var stJump: CGFloat = 0
        var stSquash: CGFloat = 0
        if stP >= 0 {
            let rise = sin(min(1, stP / 0.52) * CGFloat.pi)
            stJump = -rise * 20
            let crouch = -sin(min(1, stP / 0.16) * CGFloat.pi) * 0.10
            let land = (stP > 0.50) ? -sin(min(1, (stP - 0.50) / 0.34) * CGFloat.pi) * 0.085 : 0
            stSquash = crouch + land
        }

        let squash = ph.bodySquash.value
        let sqY = 1 + (squash - 1) * 0.70
        let sqX = 1 - (squash - 1) * 0.75
        let sqYb = sqY * (1 + breathWave * 0.038) * (1 + stSquash * 1.6)
        let sqXb = sqX * (1 - breathWave * 0.024) * (1 - stSquash * 1.2)
        let sqHead = (1 - sqYb) * 24

        let headCenter = ph.headCenter
        let hdx = (headCenter.x - ph.head.x) * 0.35
        let hdy = headCenter.y - ph.head.y + sqHead + stJump

        var pitchFaceShift: CGFloat = 0
        var pitchSplitShift: CGFloat = 0
        var pitchHeadSy: CGFloat = 1
        if pitch >= 0 {
            pitchFaceShift = pitch * 9
            pitchSplitShift = pitch * 13
            pitchHeadSy = 1.02 - pitch * 0.07
        } else {
            let a = -min(1, -pitch / 0.30)
            pitchFaceShift = a * 12
            pitchSplitShift = a * 16
            pitchHeadSy = 1.02 - a * 0.08
        }

        let bodyDx = ph.bodyShiftX.value * 0.35 + yaw * 2.8
        let bodyRot = ph.bodyTilt.value * 180.0 / CGFloat.pi + yaw * 1.6
        let bodyPivot = CGPoint(x: ph.seat.x, y: bodyBottom)

        let headDx = ph.bodyShiftX.value * 0.35 + yaw * 2.6 + ph.bodyTilt.value * 12.6
        let headRot = tiltDeg + yaw * 2.6
        let headSx = (1 - abs(yaw) * 0.05) * (1 - stSquash * 0.9)
        let headSy = pitchHeadSy * (1 + stSquash * 1.2)

        // 脖子补丁的屏幕位置（画眼睛时要用）
        let radB = bodyRot * CGFloat.pi / 180
        let nx0 = (ph.headPivot.x - bodyPivot.x) * sqX
        let ny0 = (ph.headPivot.y - bodyPivot.y) * sqY
        let wnechY = bodyPivot.y + nx0 * sin(radB) + ny0 * cos(radB)

        // 1. 尾巴
        drawTail(ctx, hunt: ph.huntIntensity.value, petHead: ph.petHeadIntensity,
                 angry: ph.angryLevel)

        // 2. 身体：用缓存路径做刚体缩放/旋转（逐点肚皮收放太贵，视觉差异很小）
        ctx.saveGState()
        ctx.translateBy(x: bodyDx, y: stJump)
        ctx.translateBy(x: bodyPivot.x, y: bodyPivot.y)
        ctx.rotate(by: bodyRot * CGFloat.pi / 180)
        ctx.scaleBy(x: sqXb, y: sqYb)
        ctx.translateBy(x: -bodyPivot.x, y: -bodyPivot.y)
        skin.draw("body_base", in: ctx)
        ctx.restoreGState()

        // 3. 脖子补丁（头身之间填身体色）
        if let fill = skin.firstFillColor("body_base") {
            let nx = ph.head.x + hdx * 0.35
            let ny = ph.head.y + hdy + sqHead
            ctx.setFillColor(fill.cgColor)
            ctx.fill(CGRect(x: nx - 34, y: ny - 26, width: 68, height: 52))
        }

        // 4. 左臂搭在鼠标上时画在头后面
        let body = BodyTransform(dx: bodyDx, rotDeg: bodyRot, pivot: bodyPivot,
                                 sx: sqXb, sy: sqYb)
        if ph.leftPawOnMouse {
            drawTracedArm(ctx, left: true, body: body)
        }

        // 5. 头（含耳/触角）
        let headKey = (ph.isHappy && skin.has("head_all_fold")) ? "head_all_fold" : "head_all_alert"
        let useHead = skin.has(headKey) ? headKey : "head_base"
        if skin.has(useHead) {
            // 与 Windows 版一致：头部刚体旋转，2.5D 由眼睛的球面投影 + gaze 承担。
            // （整头逐点 warp 的 AA 填充成本很高，实测会让空闲 CPU 翻几倍。）
            ctx.saveGState()
            ctx.translateBy(x: headDx, y: hdy + sqHead - 2)
            ctx.translateBy(x: ph.headPivot.x, y: ph.headPivot.y)
            ctx.rotate(by: headRot * CGFloat.pi / 180)
            ctx.scaleBy(x: headSx, y: headSy)
            ctx.translateBy(x: -ph.headPivot.x, y: -ph.headPivot.y)
            skin.draw(useHead, in: ctx)
            ctx.restoreGState()
        }

        // 6. 怒气符号（头部固定锚点，随头变换）
        drawAngerMark(ctx, headDx: headDx, headDy: hdy + sqHead - 2,
                      headRot: headRot, headSx: 1 - abs(yaw) * 0.05,
                      headSy: pitchHeadSy, yaw: yaw)

        // 7. 眼睛（球面 warp + gaze）
        let eyeDX = yaw * 1.0 + ph.eyeGaze.point.x * 1.8
        let eyeDY = (wnechY - ph.headPivot.y) + ph.eyeGaze.point.y * 1.4 + pitchFaceShift + stJump
        drawFace(ctx, dx: eyeDX, dy: eyeDY,
                 rot: tiltDeg + yaw * 2.6,
                 sx: 1 + abs(pitch) * 0.07, sy: 1 - abs(pitch) * 0.17,
                 warpYaw: yaw * 0.30, pitchSplit: pitchSplitShift,
                 hunt: ph.huntIntensity.value)

        // 8. 受惊感叹号
        if stP >= 0 {
            drawExclaims(ctx, stP: stP)
        }

        // 9. 手爪
        if !ph.leftPawOnMouse {
            drawTracedArm(ctx, left: true, body: body)
        }
        drawTracedArm(ctx, left: false, body: body)
    }

    private struct BodyTransform {
        let dx: CGFloat
        let rotDeg: CGFloat
        let pivot: CGPoint
        let sx: CGFloat
        let sy: CGFloat
    }

    // MARK: 手臂（对应 SkinPack::drawTracedArm）

    private func drawTracedArm(_ ctx: CGContext, left: Bool, body: BodyTransform) {
        let ph = physics
        let idleName = left ? "arm_left_idle" : "arm_right_idle"
        let pressName = left ? "arm_left_press" : "arm_right_press"
        guard skin.has(idleName) else { return }

        let shLX = left ? skin.anchors.shoulderL.x : skin.anchors.shoulderR.x
        let shLY = left ? skin.anchors.shoulderL.y : skin.anchors.shoulderR.y

        // 肩点跟着身体变换走
        let rad0 = body.rotDeg * CGFloat.pi / 180
        let cs0 = cos(rad0), sn0 = sin(rad0)
        let px0 = (shLX - body.pivot.x) * body.sx
        let py0 = (shLY - body.pivot.y) * body.sy
        var shX = body.pivot.x + px0 * cs0 - py0 * sn0 + body.dx
        var shY = body.pivot.y + px0 * sn0 + py0 * cs0

        let typing = left ? ph.leftPawTyping : ph.rightPawTyping
        let onMouse = left ? ph.leftPawOnMouse : false
        if onMouse {
            shX -= 3
            shY += 3
        }

        if (typing || onMouse), skin.has(pressName),
           let tip = skin.farthestPoint(pressName, from: CGPoint(x: shLX, y: shLY)) {
            let p = left ? ph.leftPaw.point : ph.rightPaw.point
            let tipLX = tip.point.x - shLX
            let tipLY = tip.point.y - shLY
            let restD = max(10, tip.distance)
            let ddx = p.x - shX
            let ddy = p.y - shY
            let dist = hypot(ddx, ddy)
            let stretch = max(0.90, min(5.0, dist / restD))
            let vx = tipLX
            let vy = tipLY * stretch
            var ang = (atan2(ddy, ddx) - atan2(vy, vx)) * 180 / CGFloat.pi
            while ang > 180 { ang -= 360 }
            while ang < -180 { ang += 360 }
            let over = max(0, stretch - 1.15)
            let widthMul = min(1.45, 1 + over * 0.18)

            ctx.saveGState()
            ctx.translateBy(x: shX - shLX, y: shY - shLY)
            ctx.translateBy(x: shLX, y: shLY)
            ctx.rotate(by: ang * CGFloat.pi / 180)
            ctx.scaleBy(x: widthMul, y: stretch)
            ctx.translateBy(x: -shLX, y: -shLY)
            skin.draw(pressName, in: ctx)
            ctx.restoreGState()
        } else {
            // 待机：和身体完全相同的变换（呼吸压缩时手臂跟着沉）
            ctx.saveGState()
            ctx.translateBy(x: shX - shLX, y: shY - shLY)
            ctx.translateBy(x: shLX, y: shLY)
            ctx.rotate(by: rad0)
            ctx.scaleBy(x: body.sx, y: body.sy)
            ctx.translateBy(x: -shLX, y: -shLY)
            skin.draw(idleName, in: ctx)
            ctx.restoreGState()
        }
    }

    // MARK: 头 / 眼睛

    /// 怒气符号（Windows anger_mark）：头顶左侧，白色外描边 + 红色主体
    private func drawAngerMark(_ ctx: CGContext, headDx: CGFloat, headDy: CGFloat,
                               headRot: CGFloat, headSx: CGFloat, headSy: CGFloat,
                               yaw: CGFloat) {
        let ph = physics
        guard ph.isAngryVisible, skin.has("anger_mark") else { return }

        let axL = ph.head.x - 52
        let ayL = ph.head.y - 44
        let rad = headRot * CGFloat.pi / 180
        let cs = cos(rad), sn = sin(rad)
        let qx = (axL - ph.headPivot.x) * headSx
        let qy = (ayL - ph.headPivot.y) * headSy
        let markX = ph.headPivot.x + qx * cs - qy * sn + headDx
        let markY = ph.headPivot.y + qx * sn + qy * cs + headDy

        let markRot = yaw * 5.0
        let sc = 0.098 + ph.angryLevel * 0.060
            + sin(ph.time * 14.0) * 0.006
        let alpha = min(1, ph.angryLevel * 1.8)

        ctx.saveGState()
        ctx.translateBy(x: markX - 128, y: markY - 128)
        ctx.translateBy(x: 128, y: 128)
        ctx.rotate(by: markRot * CGFloat.pi / 180)
        ctx.scaleBy(x: sc, y: sc)
        ctx.translateBy(x: -128, y: -128)
        skin.strokeAll("anger_mark", in: ctx, color: .white, lineWidth: 40, alpha: alpha)
        skin.draw("anger_mark", in: ctx, alpha: alpha)
        ctx.restoreGState()
    }

    private func drawFace(_ ctx: CGContext, dx: CGFloat, dy: CGFloat,
                          rot: CGFloat, sx: CGFloat, sy: CGFloat,
                          warpYaw: CGFloat, pitchSplit: CGFloat, hunt: CGFloat) {
        let ph = physics
        let startle = ph.startleProgress
        let happy = ph.isHappy
        let squint = ph.isPetSquint

        var special: String?
        if startle >= 0 && startle < 0.86 {
            special = "eyes_special"
        } else if happy {
            special = "eyes_happy"
        } else if squint {
            special = "eyes_closed"
        } else if hunt > 0.35 || ph.angryLevel > 0.55 {
            // 与 Windows 原版一致：捕猎/生气时直接切 eyes_special，不叠加大圆瞳孔
            special = "eyes_special"
        }

        let warp = Skin.SphereWarp(center: ph.head,
                                   rx: 92, ry: 70,
                                   yaw: warpYaw, pitch: 0,
                                   depthGain: 0.05)

        func drawEyes(_ name: String, _ alpha: CGFloat) {
            guard alpha > 0.01, skin.has(name) else { return }
            let isHappy = (name == "eyes_happy")
            skin.drawWarped(name, in: ctx, warp: warp,
                            dx: dx, dy: dy, alpha: alpha,
                            rotDeg: rot, pivot: ph.headPivot,
                            scaleX: sx * (isHappy ? 0.90 : 1),
                            scaleY: sy * (isHappy ? 0.90 : 1),
                            shiftUpperY: pitchSplit, splitY: ph.head.y - 8,
                            spreadPx: isHappy ? 4 : 0, spreadCenterX: ph.head.x)
        }

        if let special = special {
            drawEyes(special, 1)
        } else {
            let bp = ph.blinkProgress
            if bp > 0.04 && bp < 0.96 {
                drawEyes("eyes_open", 1 - bp)
                drawEyes("eyes_closed", bp)
            } else {
                drawEyes(ph.effectiveEyeClosure >= 0.5 ? "eyes_closed" : "eyes_open", 1)
            }
        }
    }

    // MARK: 尾巴

    private func drawTail(_ ctx: CGContext, hunt: CGFloat, petHead: CGFloat, angry: CGFloat) {
        guard skin.has(tailShapeKey) else { return }
        let root = tailRootPoint ?? physics.tailRoot
        let excite = max(hunt, max(angry * 1.15, petHead * 0.9))
        let bt = physics.time * 2.1
        var wag: CGFloat
        var wagScale: CGFloat
        if excite > 0.15 {
            let k = (excite - 0.15) / 0.85
            wag = sin(physics.time * 9) * 9 * k
            wagScale = 1 + sin(physics.time * 9 + 1.2) * 0.035 * k
        } else {
            wag = sin(bt) * 1.9
            wagScale = 1 + sin(bt + 0.5) * 0.018
        }

        ctx.saveGState()
        ctx.translateBy(x: root.x, y: root.y)
        ctx.rotate(by: wag * CGFloat.pi / 180)
        ctx.scaleBy(x: 1, y: wagScale)
        ctx.translateBy(x: -root.x, y: -root.y)
        skin.draw(tailShapeKey, in: ctx)
        ctx.restoreGState()
    }

    // MARK: 受惊感叹号

    private func drawExclaims(_ ctx: CGContext, stP: CGFloat) {
        let pop = min(1, stP / 0.10)
        let fade: CGFloat = stP > 0.58 ? max(0, (0.86 - stP) / 0.28) : 1
        let s = 1.25 + pop * 0.45
        let hc = physics.head
        drawExclaim(ctx, at: CGPoint(x: hc.x - 64, y: hc.y - 58), s: s * 1.15, a: fade, rot: -16)
        drawExclaim(ctx, at: CGPoint(x: hc.x - 84, y: hc.y - 28), s: s * 0.80, a: fade, rot: -26)
        drawExclaim(ctx, at: CGPoint(x: hc.x + 70, y: hc.y - 46), s: s * 1.05, a: fade, rot: 14)
    }

    private func drawExclaim(_ ctx: CGContext, at c: CGPoint, s: CGFloat, a: CGFloat, rot: CGFloat) {
        ctx.saveGState()
        ctx.translateBy(x: c.x, y: c.y)
        ctx.rotate(by: rot * CGFloat.pi / 180)

        let bar = CGRect(x: -2.3 * s, y: -10 * s, width: 4.6 * s, height: 12 * s)
        let dot = CGRect(x: -2.5 * s, y: 4 * s, width: 5 * s, height: 5 * s)
        let path = CGMutablePath()
        path.addRoundedRect(in: bar, cornerWidth: 2.2 * s, cornerHeight: 2.2 * s)
        path.addEllipse(in: dot)

        ctx.setAlpha(a)
        ctx.addPath(path)
        ctx.setFillColor(NSColor.white.cgColor)
        ctx.fillPath()

        ctx.addPath(path)
        ctx.setStrokeColor(NSColor.white.cgColor)
        ctx.setLineWidth(3.4 * s)
        ctx.setLineJoin(.round)
        ctx.strokePath()

        ctx.addPath(path)
        ctx.setFillColor(NSColor(srgbRed: 232.0 / 255, green: 46.0 / 255,
                                 blue: 40.0 / 255, alpha: 1).cgColor)
        ctx.fillPath()
        ctx.restoreGState()
    }

    // MARK: - 键盘 / 鼠标道具

    private func drawKeyboard(_ ctx: CGContext) {
        if keyboardCache == nil { keyboardCache = makeKeyboardCache() }
        if let image = keyboardCache {
            ctx.draw(image, in: CGRect(x: 0, y: 0, width: 360, height: 320))
        }
        drawKeyboardLegendImage(ctx)
        drawActiveKeys(ctx)
    }

    private func makeKeyboardCache() -> CGImage? {
        guard let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: 720, pixelsHigh: 640,
                                         bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true,
                                         isPlanar: false, colorSpaceName: .deviceRGB,
                                         bytesPerRow: 0, bitsPerPixel: 0) else { return nil }
        rep.size = NSSize(width: 360, height: 320)
        guard let graphics = NSGraphicsContext(bitmapImageRep: rep) else { return nil }
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = graphics
        drawKeyboardStatic(graphics.cgContext)
        NSGraphicsContext.restoreGraphicsState()
        return rep.cgImage
    }

    private func drawKeyboardStatic(_ ctx: CGContext) {
        let pal = skin.palette
        let tl = KeyboardLayout.screenQuadPoint(su: -0.012, sv: -0.04)
        let tr = KeyboardLayout.screenQuadPoint(su: 1.012, sv: -0.04)
        let bl = KeyboardLayout.screenQuadPoint(su: -0.016, sv: 1.04)
        let br = KeyboardLayout.screenQuadPoint(su: 1.016, sv: 1.04)
        let depth: CGFloat = 4.5

        ctx.saveGState()
        ctx.setFillColor(NSColor(calibratedWhite: 0, alpha: 0.22).cgColor)
        ctx.addPath(roundedQuadPath(
            tl: CGPoint(x: tl.x, y: tl.y + depth + 2),
            tr: CGPoint(x: tr.x, y: tr.y + depth + 2),
            br: CGPoint(x: br.x, y: br.y + depth + 3),
            bl: CGPoint(x: bl.x, y: bl.y + depth + 3),
            radius: 6))
        ctx.fillPath()
        ctx.restoreGState()

        ctx.setFillColor(pal.kbCase.cgColor)
        ctx.addPath(roundedQuadPath(
            tl: CGPoint(x: tl.x, y: tl.y + depth),
            tr: CGPoint(x: tr.x, y: tr.y + depth),
            br: CGPoint(x: br.x, y: br.y + depth),
            bl: CGPoint(x: bl.x, y: bl.y + depth),
            radius: 5.5))
        ctx.fillPath()

        ctx.setFillColor(pal.kbDeck.cgColor)
        ctx.addPath(roundedQuadPath(tl: tl, tr: tr, br: br, bl: bl, radius: 5.0))
        ctx.fillPath()

        for cap in KeyboardLayout.keycaps {
            drawKeycap(ctx, cap: cap, glow: 0)
        }
    }

    private func drawActiveKeys(_ ctx: CGContext) {
        let pal = skin.palette
        for (key, glow) in physics.keyGlow where glow > 0.02 {
            if let cap = KeyboardLayout.lookup[key] {
                drawKeycap(ctx, cap: cap, glow: glow)
            }
        }
        for (key, glow) in physics.keyGlow where glow > 0.05 {
            drawRadialGlow(ctx, center: KeyboardLayout.canvasPoint(for: key),
                           radius: 17.0 + glow * 6.0,
                           color: pal.kbGlow.withAlphaComponent(0.36 * glow))
        }
    }

    private func drawKeycap(_ ctx: CGContext, cap: VisualKeycap, glow: CGFloat) {
        let pal = skin.palette
        let padU: CGFloat = 0.0028
        let padV: CGFloat = 0.014
        let su0 = (1.0 - (cap.xUnits + cap.widthUnits)) + padU
        let su1 = (1.0 - cap.xUnits) - padU
        let sv0 = (1.0 - CGFloat(cap.row + 1) / 5.0) + padV
        let sv1 = (1.0 - CGFloat(cap.row) / 5.0) - padV

        let pressDy = glow * 1.9
        let kTL = KeyboardLayout.screenQuadPoint(su: su0, sv: sv0)
        let kTR = KeyboardLayout.screenQuadPoint(su: su1, sv: sv0)
        let kBR = KeyboardLayout.screenQuadPoint(su: su1, sv: sv1)
        let kBL = KeyboardLayout.screenQuadPoint(su: su0, sv: sv1)
        let keyPath = roundedQuadPath(
            tl: CGPoint(x: kTL.x, y: kTL.y + pressDy),
            tr: CGPoint(x: kTR.x, y: kTR.y + pressDy),
            br: CGPoint(x: kBR.x, y: kBR.y + pressDy),
            bl: CGPoint(x: kBL.x, y: kBL.y + pressDy),
            radius: 1.6)

        var fill = cap.isAmberAccent ? pal.kbAccent : pal.kbKey
        if glow > 0.02 {
            fill = blendColor(fill, pal.kbGlow, t: glow * 0.55)
        }
        ctx.setFillColor(fill.cgColor)
        ctx.addPath(keyPath)
        ctx.fillPath()

        ctx.setStrokeColor(pal.kbKeyBorder.cgColor)
        ctx.setLineWidth(0.65)
        ctx.addPath(keyPath)
        ctx.strokePath()

    }

    private func drawKeyboardLegendImage(_ ctx: CGContext) {
        if legendImage == nil {
            let image = NSImage(size: NSSize(width: 360, height: 320), flipped: true) { [weak self] _ in
                guard let self = self, let c = NSGraphicsContext.current?.cgContext else { return false }
                self.drawAllLegends(c)
                return true
            }
            image.cacheMode = .always
            image.recache()
            legendImage = image
        }
        legendImage?.draw(in: CGRect(x: 0, y: 0, width: 360, height: 320))
    }

    private func drawAllLegends(_ ctx: CGContext) {
        for cap in KeyboardLayout.keycaps {
            let padU: CGFloat = 0.0028
            let padV: CGFloat = 0.014
            let su0 = (1.0 - (cap.xUnits + cap.widthUnits)) + padU
            let su1 = (1.0 - cap.xUnits) - padU
            let sv0 = (1.0 - CGFloat(cap.row + 1) / 5.0) + padV
            let sv1 = (1.0 - CGFloat(cap.row) / 5.0) - padV
            let kTL = KeyboardLayout.screenQuadPoint(su: su0, sv: sv0)
            let kTR = KeyboardLayout.screenQuadPoint(su: su1, sv: sv0)
            let kBR = KeyboardLayout.screenQuadPoint(su: su1, sv: sv1)
            let kBL = KeyboardLayout.screenQuadPoint(su: su0, sv: sv1)
            drawKeycapLegend(ctx, cap: cap, kTL: kTL, kTR: kTR, kBR: kBR, kBL: kBL)
        }
    }

    private func drawKeycapLegend(_ ctx: CGContext, cap: VisualKeycap,
                                  kTL: CGPoint, kTR: CGPoint, kBR: CGPoint, kBL: CGPoint) {
        let legend = keycapLegend(cap.key)
        guard !legend.isEmpty else { return }
        let isSpace = (cap.key == .space)
        var cx = (kTL.x + kTR.x + kBR.x + kBL.x) * 0.25
        var cy = (kTL.y + kTR.y + kBR.y + kBL.y) * 0.25
        if isSpace {
            cx = (kTL.x + kTR.x) * 0.5 + 12
            cy = (kTL.y + kBL.y) * 0.5
        }

        let fontSize: CGFloat = legend.count <= 1 ? 5.2 : 4.0
        let attrs: [NSAttributedString.Key: Any] = [
            .font: NSFont.systemFont(ofSize: fontSize, weight: .semibold),
            .foregroundColor: NSColor(srgbRed: 36.0 / 255, green: 36.0 / 255,
                                      blue: 41.0 / 255, alpha: 0.82)
        ]
        let text = NSAttributedString(string: legend, attributes: attrs)
        let size = text.size()

        ctx.saveGState()
        ctx.translateBy(x: cx, y: cy)
        if !legendFacingUser {
            ctx.rotate(by: CGFloat.pi + 0.052)
        }
        text.draw(at: CGPoint(x: -size.width * 0.5, y: -size.height * 0.5))
        ctx.restoreGState()
    }

    private func keycapLegend(_ key: PhysicalKey) -> String {
        switch key {
        case .escape: return "ESC"
        case .tab: return "⇥"
        case .capsLock: return "⇪"
        case .leftShift, .rightShift: return "⇧"
        case .leftControl, .rightControl: return "Ctrl"
        case .leftOption, .rightOption: return "Alt"
        case .leftCommand, .rightCommand: return "Win"
        case .backspace: return "⌫"
        case .enter: return "↵"
        case .space: return "space"
        default: return key.badgeLabel
        }
    }

    private func drawMouseProp(_ ctx: CGContext) {
        let pal = skin.palette
        let center = CGPoint(x: physics.mouseBase.x + physics.mouseOffset.point.x,
                             y: physics.mouseBase.y + physics.mouseOffset.point.y)
        let press = max(physics.mousePressLeft.value, physics.mousePressRight.value)
        let pressShift = press * 1.6

        ctx.saveGState()
        ctx.translateBy(x: center.x, y: center.y + pressShift)
        ctx.rotate(by: 0.22 * CGFloat.pi / 180)

        // 阴影
        ctx.setFillColor(NSColor(calibratedWhite: 0, alpha: 60.0 / 255).cgColor)
        ctx.fillEllipse(in: CGRect(x: -13.5, y: -9.5, width: 27, height: 31))

        // 主体
        let bodyRect = CGRect(x: -13.5, y: -16.5, width: 27, height: 33)
        ctx.setFillColor(pal.mouseBody.cgColor)
        ctx.fillEllipse(in: bodyRect)

        // 左右键按下的绿色高光
        if press > 0.05 {
            ctx.saveGState()
            ctx.addEllipse(in: bodyRect)
            ctx.clip()
            let alpha = 110.0 / 255.0 * press
            ctx.setFillColor(NSColor(srgbRed: 60.0 / 255, green: 243.0 / 255,
                                     blue: 96.0 / 255, alpha: alpha).cgColor)
            if physics.mousePressLeft.value > 0.05 {
                ctx.fill(CGRect(x: 0, y: 0, width: 14, height: 17))
            }
            if physics.mousePressRight.value > 0.05 {
                ctx.fill(CGRect(x: -14, y: 0, width: 14, height: 17))
            }
            ctx.restoreGState()
        }

        // 按键缝
        ctx.setStrokeColor(pal.mouseBorder.withAlphaComponent(82.0 / 255).cgColor)
        ctx.setLineWidth(1.05)
        ctx.move(to: CGPoint(x: 0, y: 16))
        ctx.addLine(to: CGPoint(x: 0, y: 1.5))
        ctx.strokePath()

        // 滚轮
        let wheel = CGRect(x: -1.9, y: 2.5, width: 3.8, height: 8.5)
        ctx.setFillColor(pal.mouseWheel.cgColor)
        ctx.addPath(CGPath(roundedRect: wheel, cornerWidth: 1.9, cornerHeight: 1.9, transform: nil))
        ctx.fillPath()

        // 边框
        ctx.setStrokeColor(pal.mouseBorder.cgColor)
        ctx.setLineWidth(1.7)
        ctx.addEllipse(in: bodyRect)
        ctx.strokePath()
        ctx.restoreGState()
    }

    // MARK: - 按键气泡

    private func drawFloatingKeycaps(_ ctx: CGContext) {
        for cap in physics.floatingKeycaps {
            let prog = cap.age / cap.lifetime
            var scale: CGFloat = 1
            if cap.age < 0.09 {
                scale = 0.72 + 0.38 * sin((cap.age / 0.09) * CGFloat.pi * 0.65)
            } else if cap.age < 0.18 {
                scale = 1.10 - 0.10 * ((cap.age - 0.09) / 0.09)
            }
            let alphaF: CGFloat = prog < 0.62 ? 1 : max(0, 1 - (prog - 0.62) / 0.38)
            if alphaF < 0.02 { continue }

            let wide = cap.label.unicodeScalars.first.map { $0.value > 0x7F } ?? false
            let w: CGFloat = cap.label.count <= 1 ? 23 : (cap.label.count == 2 ? (wide ? 34 : 30) : 38)
            let h: CGFloat = 22

            ctx.saveGState()
            ctx.translateBy(x: cap.position.x, y: cap.position.y)
            ctx.rotate(by: cap.rotation)
            ctx.scaleBy(x: scale, y: scale)
            ctx.setAlpha(alphaF)

            ctx.setFillColor(NSColor(srgbRed: 38.0 / 255, green: 38.0 / 255,
                                     blue: 43.0 / 255, alpha: 0.95).cgColor)
            ctx.addPath(CGPath(roundedRect: CGRect(x: -w * 0.5, y: -h * 0.5 + 2.5, width: w, height: h),
                               cornerWidth: 5.5, cornerHeight: 5.5, transform: nil))
            ctx.fillPath()

            let face = CGRect(x: -w * 0.5, y: -h * 0.5, width: w, height: h)
            let facePath = CGPath(roundedRect: face, cornerWidth: 5.2, cornerHeight: 5.2, transform: nil)
            ctx.setFillColor(NSColor(srgbRed: 249.0 / 255, green: 248.0 / 255,
                                     blue: 243.0 / 255, alpha: 1).cgColor)
            ctx.addPath(facePath)
            ctx.fillPath()
            ctx.setStrokeColor(NSColor(srgbRed: 41.0 / 255, green: 41.0 / 255,
                                       blue: 46.0 / 255, alpha: 1).cgColor)
            ctx.setLineWidth(1.45)
            ctx.addPath(facePath)
            ctx.strokePath()

            let fontSize: CGFloat = cap.label.count <= 1 ? 11 : 9.2
            let attrs: [NSAttributedString.Key: Any] = [
                .font: NSFont.systemFont(ofSize: fontSize, weight: .bold),
                .foregroundColor: NSColor(srgbRed: 31.0 / 255, green: 31.0 / 255,
                                          blue: 36.0 / 255, alpha: 1)
            ]
            let text = NSAttributedString(string: cap.label, attributes: attrs)
            let ts = text.size()
            text.draw(at: CGPoint(x: -ts.width * 0.5, y: -ts.height * 0.5))
            ctx.restoreGState()
        }
    }

    // MARK: - 粒子

    private func drawParticles(_ ctx: CGContext) {
        for p in physics.particles {
            let t = min(1.0, p.age / p.life)
            let a = sin(t * CGFloat.pi)
            if a < 0.02 { continue }
            // 怒气与星星/小花互斥（防御性双保险）
            if physics.isAngryVisible && p.kind != .sleepZ { continue }

            if p.kind == .sleepZ {
                drawSleepZ(ctx, at: p.pos, scale: 0.9 + t * 0.6, alpha: a)
                continue
            }

            let r = (6.5 + t * 4.0) * 1.7
            ctx.saveGState()
            ctx.translateBy(x: p.pos.x, y: p.pos.y)
            ctx.setAlpha(a)

            if p.kind == .flower {
                let rf = r * 0.82
                ctx.setFillColor(NSColor(srgbRed: 1.0, green: 158.0 / 255.0,
                                         blue: 198.0 / 255.0, alpha: 1).cgColor)
                for _ in 0..<5 {
                    ctx.rotate(by: 72 * CGFloat.pi / 180)
                    ctx.addEllipse(in: CGRect(x: rf * 0.42, y: -rf * 0.30,
                                              width: rf * 0.72, height: rf * 0.60))
                    ctx.fillPath()
                }
                ctx.setFillColor(NSColor(srgbRed: 1.0, green: 226.0 / 255.0,
                                         blue: 120.0 / 255.0, alpha: 1).cgColor)
                ctx.addEllipse(in: CGRect(x: -rf * 0.24, y: -rf * 0.24,
                                          width: rf * 0.48, height: rf * 0.48))
                ctx.fillPath()
            } else {
                ctx.setFillColor(NSColor(srgbRed: 1.0, green: 214.0 / 255.0,
                                         blue: 74.0 / 255.0, alpha: 1).cgColor)
                let inner = r * 0.28
                let path = CGMutablePath()
                path.move(to: CGPoint(x: 0, y: -r))
                path.addQuadCurve(to: CGPoint(x: r, y: 0), control: CGPoint(x: inner, y: -inner))
                path.addQuadCurve(to: CGPoint(x: 0, y: r), control: CGPoint(x: inner, y: inner))
                path.addQuadCurve(to: CGPoint(x: -r, y: 0), control: CGPoint(x: -inner, y: inner))
                path.addQuadCurve(to: CGPoint(x: 0, y: -r), control: CGPoint(x: -inner, y: -inner))
                path.closeSubpath()
                ctx.addPath(path)
                ctx.fillPath()
            }
            ctx.restoreGState()
        }
    }

    private func drawSleepZ(_ ctx: CGContext, at c: CGPoint, scale: CGFloat, alpha: CGFloat) {
        ctx.saveGState()
        ctx.translateBy(x: c.x, y: c.y)
        ctx.setLineCap(.round)
        ctx.setLineJoin(.round)

        let w = 4.6 * scale
        let h = 5.4 * scale
        let path = CGMutablePath()
        path.move(to: CGPoint(x: -w, y: -h))
        path.addLine(to: CGPoint(x: w, y: -h))
        path.addLine(to: CGPoint(x: -w, y: h))
        path.addLine(to: CGPoint(x: w, y: h))

        ctx.addPath(path)
        ctx.setAlpha(alpha * 0.55)
        ctx.setStrokeColor(NSColor.white.cgColor)
        ctx.setLineWidth(3.4 * scale + 3.2)
        ctx.strokePath()

        ctx.addPath(path)
        ctx.setAlpha(alpha)
        ctx.setStrokeColor(NSColor(srgbRed: 28.0 / 255, green: 78.0 / 255,
                                   blue: 168.0 / 255, alpha: 1).cgColor)
        ctx.setLineWidth(3.4 * scale)
        ctx.strokePath()
        ctx.restoreGState()
    }

    // MARK: - 几何 / 颜色辅助

    private func roundedQuadPath(tl: CGPoint, tr: CGPoint, br: CGPoint, bl: CGPoint,
                                 radius: CGFloat) -> CGPath {
        let p = CGMutablePath()
        let midTop = CGPoint(x: (tl.x + tr.x) * 0.5, y: (tl.y + tr.y) * 0.5)
        p.move(to: midTop)
        p.addArc(tangent1End: tr, tangent2End: br, radius: radius)
        p.addArc(tangent1End: br, tangent2End: bl, radius: radius)
        p.addArc(tangent1End: bl, tangent2End: tl, radius: radius)
        p.addArc(tangent1End: tl, tangent2End: tr, radius: radius)
        p.closeSubpath()
        return p
    }

    private func blendColor(_ a: NSColor, _ b: NSColor, t: CGFloat) -> NSColor {
        let ca = a.usingColorSpace(.deviceRGB) ?? a
        let cb = b.usingColorSpace(.deviceRGB) ?? b
        let k = max(0, min(1, t))
        return NSColor(srgbRed: ca.redComponent + (cb.redComponent - ca.redComponent) * k,
                       green: ca.greenComponent + (cb.greenComponent - ca.greenComponent) * k,
                       blue: ca.blueComponent + (cb.blueComponent - ca.blueComponent) * k,
                       alpha: ca.alphaComponent + (cb.alphaComponent - ca.alphaComponent) * k)
    }

    private func drawRadialGlow(_ ctx: CGContext, center: CGPoint, radius: CGFloat, color: NSColor) {
        let cs = CGColorSpaceCreateDeviceRGB()
        let colors = [color.cgColor, color.withAlphaComponent(0).cgColor] as CFArray
        if let gradient = CGGradient(colorsSpace: cs, colors: colors, locations: [0, 1]) {
            ctx.saveGState()
            ctx.drawRadialGradient(gradient, startCenter: center, startRadius: 0,
                                   endCenter: center, endRadius: radius, options: [])
            ctx.restoreGState()
        }
    }
}
