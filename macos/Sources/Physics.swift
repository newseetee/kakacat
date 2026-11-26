import Cocoa

/// 一维弹簧（对应 Windows CatPhysics 的 Spring1D）
struct Spring1D {
    var value: CGFloat
    var velocity: CGFloat = 0
    var target: CGFloat

    init(_ v: CGFloat = 0) {
        value = v
        target = v
    }

    mutating func step(_ dt: CGFloat, stiffness: CGFloat = 260, damping: CGFloat = 22) {
        let force = (target - value) * stiffness
        let damp = velocity * damping
        velocity += (force - damp) * dt
        value += velocity * dt
    }
}

struct Spring2D {
    var x: Spring1D
    var y: Spring1D

    init(_ p: CGPoint = .zero) {
        x = Spring1D(p.x)
        y = Spring1D(p.y)
    }

    var point: CGPoint { CGPoint(x: x.value, y: y.value) }

    mutating func setTarget(_ p: CGPoint) {
        x.target = p.x
        y.target = p.y
    }

    mutating func step(_ dt: CGFloat, stiffness: CGFloat = 340, damping: CGFloat = 25) {
        x.step(dt, stiffness: stiffness, damping: damping)
        y.step(dt, stiffness: stiffness, damping: damping)
    }
}

/// 键盘按下时从键位冒出的按键气泡
struct FloatingKeycap {
    var label: String
    var position: CGPoint
    var velocity: CGVector
    var age: CGFloat = 0
    var lifetime: CGFloat = 1.25
    var rotation: CGFloat = 0
}

// MARK: - 物理状态：按 Windows 版 KaKaCat CatPhysics 1:1 移植

final class Physics {

    // 锚点（由 skin.json 注入）
    private(set) var seat = CGPoint(x: 180, y: 237)
    private(set) var head = CGPoint(x: 180, y: 140.2)
    private(set) var headPivot = CGPoint(x: 180, y: 188)
    private(set) var eyeL = CGPoint(x: 154.2, y: 149.8)
    private(set) var eyeR = CGPoint(x: 205.8, y: 150)
    private(set) var shoulderL = CGPoint(x: 159, y: 190)
    private(set) var shoulderR = CGPoint(x: 201, y: 190)
    private(set) var tailRoot = CGPoint(x: 216.5, y: 203.8)
    private(set) var mouseBase = CGPoint(x: 78, y: 258)

    // Windows 版固定爪位（打字/搭鼠标时的弹簧目标）
    let leftPawRest = CGPoint(x: 164, y: 235)
    let rightPawRest = CGPoint(x: 204, y: 235)

    // 运行时
    var time: CGFloat = 0
    var leftPaw = Spring2D(CGPoint(x: 164, y: 235))
    var rightPaw = Spring2D(CGPoint(x: 204, y: 235))

    var bodyShiftX = Spring1D(0)
    var bodyTilt = Spring1D(0)
    var bodySquash = Spring1D(1)
    var headTilt = Spring1D(0)
    var headYaw = Spring1D(0)
    var headPitch = Spring1D(0)
    var headOffsetY = Spring1D(0)
    var earFold = Spring1D(0)
    var earTwitch = Spring1D(0)

    var eyeGaze = Spring2D(.zero)
    var pupilScale = Spring1D(1)
    var huntIntensity = Spring1D(0)
    var mouseOffset = Spring2D(.zero)
    var mousePressLeft = Spring1D(0)
    var mousePressRight = Spring1D(0)

    private(set) var leftPawOnMouse = false
    private(set) var leftPawTyping = false
    private(set) var rightPawTyping = false

    var keyGlow: [PhysicalKey: CGFloat] = [:]
    var floatingKeycaps: [FloatingKeycap] = []

    enum ParticleKind { case star, flower, sleepZ }
    struct Particle {
        var pos: CGPoint
        var vel: CGVector
        var age: CGFloat
        var life: CGFloat
        var kind: ParticleKind
    }
    var particles: [Particle] = []

    var petHeadIntensity: CGFloat = 0
    var petBodyIntensity: CGFloat = 0
    var totalPetSessions: Int = 0
    var sleepiness: CGFloat = 0
    /// 打字过快产生的怒气（0~1），驱动 anger_mark 图层
    var angryLevel: CGFloat = 0
    private var forcedAngerUntil: CGFloat = -1

    var startleTime: CGFloat = -1
    var blinkProgress: CGFloat = 0
    var lastKeyTime: CGFloat = -99
    var lastMouseMoveTime: CGFloat = -99
    var lastMouseClickTime: CGFloat = -99

    /// 测试用覆盖夜色系数
    var nightFactorOverride: CGFloat?
    private var cachedNight: CGFloat = 0
    private var nightCacheExpiry: CGFloat = -1

    // 输入快照
    private var cursorCanvas: CGPoint?
    private var mouseVelocity: CGVector = .zero
    private var leftMouseDown = false
    private var rightMouseDown = false

    private var pressedKeys: [PhysicalKey] = []
    private var recentLeftKey: PhysicalKey?
    private var recentLeftTime: CGFloat = -99
    private var recentRightKey: PhysicalKey?
    private var recentRightTime: CGFloat = -99
    private var lastTypedPoint: CGPoint = .zero
    private var hasTypedPoint = false

    private var lastPetTime: CGFloat = -99
    private var petLastX: CGFloat?
    private var petStrokeDir = 0
    private var petDirAccum: CGFloat = 0
    private var petStrokeCount = 0
    private var petStrokeAccum: CGFloat = 0
    private var isCurrentlyPetting = false
    private var petSparkleCooldown: CGFloat = 0
    private var sleepZCooldown: CGFloat = 0

    private var nextBlinkTime: CGFloat = 3.2
    private var blinkTimer: CGFloat = 0
    private var isBlinking = false
    private var recentKeyTimes: [CGFloat] = []

    // MARK: - 兼容旧渲染/调用的只读属性
    var petIntensity: CGFloat { max(petHeadIntensity, petBodyIntensity) }
    var isPetSquint: Bool { petHeadIntensity > 0.42 }
    var isHappy: Bool { petHeadIntensity > 0.45 && petStrokeCount >= 3 }
    var isSquint: Bool { isPetSquint && !isHappy }
    /// 怒气符号正在显示（与星星/小花互斥）
    var isAngryVisible: Bool { angryLevel > 0.08 && !isHappy }
    var isBlissfulSquint: Bool { petBodyIntensity > 0.35 && !isHappy }
    var isStartled: Bool { startleTime >= 0 && startleTime < 0.86 }
    var isTyping: Bool { !pressedKeys.isEmpty || time - lastKeyTime < 0.22 }
    var kpmValue: CGFloat {
        let now = time
        return CGFloat(recentKeyTimes.filter { now - $0 <= 10 }.count) * 6
    }
    var mouseRecentlyMoved: Bool { time - lastMouseMoveTime < 1.2 }
    var startleProgress: CGFloat { startleTime }

    var breathing: CGFloat { sin(time * 2.1) }

    var effectiveEyeClosure: CGFloat {
        let petClose = max(petHeadIntensity, petBodyIntensity * 0.62)
        let sleepClose = sleepiness * 0.92
        return min(1, max(blinkProgress, max(petClose, sleepClose)))
    }

    var headCenter: CGPoint {
        let breath = sin(time * 2.1) * 1.6
        return CGPoint(x: head.x + bodyShiftX.value + bodyTilt.value * 36 + headYaw.value * 7.5,
                       y: head.y + headOffsetY.value + headPitch.value * 4.8 + breath * 1.1)
    }

    var startleJump: CGFloat {
        guard startleTime >= 0 else { return 0 }
        let p = min(1.0, max(0.0, startleTime / 0.52))
        return -sin(p * CGFloat.pi) * 20.0
    }

    var startleSquash: CGFloat {
        guard startleTime >= 0 else { return 0 }
        let p = startleTime
        let crouch = -sin(min(1.0, p / 0.16) * CGFloat.pi) * 0.10
        let land = (p > 0.50) ? -sin(min(1.0, (p - 0.50) / 0.34) * CGFloat.pi) * 0.085 : 0
        return crouch + land
    }

    // MARK: - 配置 / 输入

    func configure(anchors: SkinAnchors) {
        seat = anchors.seat
        head = anchors.head
        headPivot = anchors.headPivot
        eyeL = anchors.eyeL
        eyeR = anchors.eyeR
        shoulderL = anchors.shoulderL
        shoulderR = anchors.shoulderR
        tailRoot = anchors.tailRoot
        mouseBase = anchors.mouse
    }

    /// 每帧由 AppDelegate 调用；cursor 是画布坐标（允许在窗口外，负数/超出 360×320 都行）
    func updateInput(cursor: CGPoint?, velocity: CGVector, moved: Bool,
                     leftDown: Bool, rightDown: Bool) {
        cursorCanvas = cursor
        mouseVelocity = velocity
        leftMouseDown = leftDown
        rightMouseDown = rightDown
        if moved {
            lastMouseMoveTime = time
            sleepiness = 0
        }
    }

    func triggerKeyDown(_ key: PhysicalKey) {
        let vk = key.visualKey
        keyGlow[vk] = 1
        pressedKeys.removeAll { $0 == vk }
        pressedKeys.append(vk)

        let pt = KeyboardLayout.canvasPoint(for: vk)
        lastTypedPoint = pt
        hasTypedPoint = true
        lastKeyTime = time
        recentKeyTimes.append(time)
        if recentKeyTimes.count > 240 { recentKeyTimes.removeFirst(recentKeyTimes.count - 240) }

        if vk.prefersLeftPaw {
            recentLeftKey = vk
            recentLeftTime = time
            leftPaw.y.velocity -= 180
        } else {
            recentRightKey = vk
            recentRightTime = time
            rightPaw.y.velocity -= 180
        }

        bodySquash.velocity -= 1.3
        earTwitch.velocity += vk.prefersLeftPaw ? -3.8 : 3.8
        headTilt.velocity += vk.prefersLeftPaw ? -1.4 : 1.4
        pupilScale.target = 1.16
        sleepiness = 0
        spawnFloatingKeycap(vk.badgeLabel, pt)
    }

    func triggerKeyUp(_ key: PhysicalKey) {
        pressedKeys.removeAll { $0 == key.visualKey }
    }

    func triggerMouseClick(button: Int, isDown: Bool) {
        sleepiness = 0
        if isDown {
            if button == 0 {
                mousePressLeft.target = 1
                leftPaw.y.velocity += 130
            } else {
                mousePressRight.target = 1
                leftPaw.y.velocity += 110
            }
            pupilScale.target = 1.12
            earTwitch.velocity -= 2.2
            let label = button == 0 ? "左键" : (button == 1 ? "右键" : "中键")
            spawnFloatingKeycap(label, CGPoint(x: mouseBase.x + mouseOffset.point.x,
                                               y: mouseBase.y + mouseOffset.point.y - 6))
        } else {
            if button == 0 { mousePressLeft.target = 0 } else { mousePressRight.target = 0 }
        }
    }

    /// 指针在猫头/身体上时每帧调用。delta 是本次在画布上的移动距离。
    func petTick(overHead: Bool, overBody: Bool, point: CGPoint, delta: CGFloat, dt: CGFloat) {
        guard overHead || overBody else { return }
        lastPetTime = time
        sleepiness = 0

        if overHead {
            if delta > 1.2 {
                registerPetStroke(point: point, delta: delta, isHead: true)
            } else {
                petHeadIntensity = min(1, petHeadIntensity + dt * 1.1)
                petBodyIntensity = max(petBodyIntensity, petHeadIntensity * 0.5)
            }
        } else if delta > 1.2 {
            registerPetStroke(point: point, delta: delta, isHead: false)
        }
    }

    private func registerPetStroke(point: CGPoint, delta: CGFloat, isHead: Bool) {
        let energy = min(delta / 26.0, 0.35)
        if isHead {
            petHeadIntensity = min(1, petHeadIntensity + energy + 0.08)
            petBodyIntensity = max(petBodyIntensity, petHeadIntensity * 0.6)

            let dxs = point.x - (petLastX ?? point.x)
            petLastX = point.x
            let dir = dxs > 0.35 ? 1 : (dxs < -0.35 ? -1 : 0)
            if dir != 0 {
                if petStrokeDir == 0 {
                    petStrokeDir = dir
                    petDirAccum = abs(dxs)
                } else if dir == petStrokeDir {
                    petDirAccum += abs(dxs)
                } else {
                    if petDirAccum > 18 { petStrokeCount += 1 }
                    petStrokeDir = dir
                    petDirAccum = abs(dxs)
                }
            }
        } else {
            petBodyIntensity = min(1, petBodyIntensity + energy + 0.07)
        }

        petStrokeAccum += delta
        if !isCurrentlyPetting && petStrokeAccum > 45 {
            isCurrentlyPetting = true
            totalPetSessions += 1
        }

        let dx = (point.x - seat.x) / 60.0
        headTilt.target = max(-0.18, min(0.18, dx * 0.16))
        headOffsetY.velocity += 18
    }

    func endPetting() {
        petLastX = nil
        petStrokeDir = 0
        petDirAccum = 0
    }

    func forceAnger(seconds: CGFloat = 2.5) {
        forcedAngerUntil = time + seconds
    }

    func triggerStartle() {
        startleTime = 0
        sleepiness = 0
        particles.removeAll { $0.kind != .sleepZ }
    }

    // MARK: - 主循环

    func step(dt rawDt: Double) {
        var remaining = max(0, min(CGFloat(rawDt), 0.25))
        while remaining > 0.0001 {
            let h = min(remaining, 1.0 / 60.0)
            stepOnce(h)
            remaining -= h
        }
    }

    private func stepOnce(_ dt: CGFloat) {
        time += dt

        // 1. 摸头衰减 & 粒子
        if time - lastPetTime > 0.28 {
            petHeadIntensity = max(0, petHeadIntensity - dt * 1.4)
            petBodyIntensity = max(0, petBodyIntensity - dt * 1.2)
            if petHeadIntensity < 0.05 && petBodyIntensity < 0.05 {
                isCurrentlyPetting = false
                petStrokeAccum = 0
                petStrokeCount = 0
                petStrokeDir = 0
                petDirAccum = 0
                petLastX = nil
            }
        } else if (petHeadIntensity > 0.55 || petBodyIntensity > 0.55) && !isStartled && !isAngryVisible {
            petSparkleCooldown -= dt
            if petSparkleCooldown <= 0 {
                petSparkleCooldown = 0.42
                let kind: ParticleKind = Int.random(in: 0...2) == 0 ? .flower : .star
                particles.append(Particle(
                    pos: CGPoint(x: seat.x + CGFloat.random(in: -44...44),
                                 y: 88 + CGFloat.random(in: -14...18)),
                    vel: CGVector(dx: CGFloat.random(in: -10...10), dy: -18),
                    age: 0, life: 1.8, kind: kind))
            }
        }

        // 2. 受惊计时
        if startleTime >= 0 {
            startleTime += dt
            if startleTime > 0.85 { startleTime = -1 }
        }

        // 3. 夜色系数 & 犯困
        let night = currentNightFactor()
        // lastAny 可能是 -99（从未有过输入），用 0 作为起点，保证闲置计时会正常走
        let lastAny = max(0, max(lastKeyTime, max(lastMouseMoveTime, lastPetTime)))
        let idleSec = max(0, time - lastAny)
        let sleepThreshold = 45.0 - night * 37.0
        if pressedKeys.isEmpty && idleSec > sleepThreshold {
            let target = min(1.0, (idleSec - sleepThreshold) / 35.0)
            sleepiness += (target - sleepiness) * min(1, dt * 1.5)
            if sleepiness > 0.8 {
                sleepZCooldown -= dt
                if sleepZCooldown <= 0 {
                    sleepZCooldown = 2.6 - night * 1.4
                    particles.append(Particle(
                        pos: CGPoint(x: seat.x + 42, y: 100),
                        vel: CGVector(dx: 12, dy: -18),
                        age: 0, life: 1.1, kind: .sleepZ))
                }
            }
        } else {
            sleepiness = max(0, sleepiness - dt * 5.0)
        }

        // 4. 捕猎：鼠标速度 > 1500 px/s
        let mouseSpeed = hypot(mouseVelocity.dx, mouseVelocity.dy)
        if mouseSpeed > 1500 && petHeadIntensity < 0.25 && petBodyIntensity < 0.25 {
            let boost = min(1.0, (mouseSpeed - 1500) / 1800.0)
            huntIntensity.target = min(1.0, huntIntensity.target + (0.40 + boost * 1.25) * dt)
            sleepiness = 0
        } else {
            huntIntensity.target = max(0, huntIntensity.target - dt * 1.15)
        }
        huntIntensity.step(dt, stiffness: 85, damping: 16)
        let hunt = max(0, min(1, huntIntensity.value))

        // 5. 左右爪/脚爪分配
        let mouseRecent = (time - lastMouseMoveTime < 2.2) || leftMouseDown || rightMouseDown
        let mouseActivelyUsed = (time - lastMouseMoveTime < 0.75) || leftMouseDown || rightMouseDown

        var leftCands: [PhysicalKey] = []
        var rightCands: [PhysicalKey] = []
        for k in pressedKeys {
            if k.prefersLeftPaw { leftCands.append(k) } else { rightCands.append(k) }
        }
        var leftKey: PhysicalKey? = leftCands.last
        var rightKey: PhysicalKey? = rightCands.last

        if leftKey == nil && rightCands.count >= 2 && !mouseActivelyUsed {
            let sorted = rightCands.sorted {
                KeyboardLayout.canvasPoint(for: $0).x < KeyboardLayout.canvasPoint(for: $1).x
            }
            leftKey = sorted.first
            rightKey = sorted.last
        } else if rightKey == nil && leftCands.count >= 2 {
            let sorted = leftCands.sorted {
                KeyboardLayout.canvasPoint(for: $0).x < KeyboardLayout.canvasPoint(for: $1).x
            }
            leftKey = sorted.first
            rightKey = sorted.last
        }

        if leftKey == nil, let k = recentLeftKey, time - recentLeftTime < 0.14 { leftKey = k }
        if rightKey == nil, let k = recentRightKey, time - recentRightTime < 0.14 { rightKey = k }

        // 6. 小老鼠道具的跟随 & 按压
        mouseOffset.setTarget(CGPoint(
            x: max(-5.5, min(5.5, mouseVelocity.dx * 0.0045)),
            y: max(-4.5, min(4.5, mouseVelocity.dy * 0.0045))))
        mouseOffset.step(dt, stiffness: 120, damping: 16)
        mousePressLeft.step(dt, stiffness: 400, damping: 24)
        mousePressRight.step(dt, stiffness: 400, damping: 24)

        let liveMouse = CGPoint(x: mouseBase.x + mouseOffset.point.x,
                                y: mouseBase.y + mouseOffset.point.y)

        if isStartled {
            leftPaw.setTarget(leftPawRest)
            leftPawTyping = false
            leftPawOnMouse = false
        } else if let k = leftKey {
            leftPaw.setTarget(KeyboardLayout.canvasPoint(for: k))
            leftPawTyping = true
            leftPawOnMouse = false
        } else if mouseRecent && sleepiness < 0.3 {
            leftPaw.setTarget(CGPoint(x: liveMouse.x + 2, y: liveMouse.y - 3))
            leftPawTyping = false
            leftPawOnMouse = true
        } else {
            leftPaw.setTarget(leftPawRest)
            leftPawTyping = false
            leftPawOnMouse = false
        }

        if let k = rightKey {
            rightPaw.setTarget(KeyboardLayout.canvasPoint(for: k))
            rightPawTyping = true
        } else {
            rightPaw.setTarget(rightPawRest)
            rightPawTyping = false
        }

        leftPaw.step(dt, stiffness: 360, damping: 24)
        rightPaw.step(dt, stiffness: 360, damping: 24)

        // 7. 身体/头/耳朵目标
        var shiftX: CGFloat = 0
        var tilt: CGFloat = 0
        if leftPawOnMouse && !rightPawTyping {
            shiftX = -10
            tilt = -0.075
        } else if leftPawOnMouse && rightPawTyping {
            shiftX = -3
            tilt = (rightPaw.point.x - 196) * 0.0008
        } else if leftPawTyping || rightPawTyping {
            let avgX = ((leftPawTyping ? leftPaw.point.x : 184) + (rightPawTyping ? rightPaw.point.x : 184)) * 0.5
            shiftX = (avgX - 184) * 0.14
            tilt = (avgX - 184) * 0.0011
        }
        bodyShiftX.target = max(-16, min(16, shiftX))
        bodyTilt.target = max(-0.12, min(0.12, tilt))
        bodySquash.target = 1 - hunt * 0.11
        headOffsetY.target = (leftPawTyping || rightPawTyping) ? 3.5 : (sleepiness * 5.0 + hunt * 10.5)
        earFold.target = max(petHeadIntensity * 0.7, petBodyIntensity * 0.45) + sleepiness * 0.25 - hunt * 0.18
        earTwitch.target = 0

        bodyShiftX.step(dt, stiffness: 140, damping: 18)
        bodyTilt.step(dt, stiffness: 140, damping: 18)
        bodySquash.step(dt, stiffness: 280, damping: 18)
        headOffsetY.step(dt, stiffness: 180, damping: 19)
        earFold.step(dt, stiffness: 120, damping: 16)
        earTwitch.step(dt, stiffness: 320, damping: 16)

        // 8. 2.5D 转头：全局光标 / 打字视线
        let typingRecently = !pressedKeys.isEmpty || time - lastKeyTime < 0.65
        let mouseMovedRecently = time - lastMouseMoveTime < 1.2
        let eyeOrigin = CGPoint(x: head.x + bodyShiftX.value,
                                y: head.y + headOffsetY.value)

        var cursorNX: CGFloat = 0
        var cursorNY: CGFloat = 0
        if let cur = cursorCanvas {
            let dx = (cur.x - eyeOrigin.x) / 290.0
            let dy = (cur.y - eyeOrigin.y) / 260.0
            let mag = hypot(dx, dy)
            if mag > 0.001 {
                let clamped = min(1, mag)
                cursorNX = dx / mag * clamped
                cursorNY = dy / mag * clamped
            }
        }

        var lookX = cursorNX
        var lookY = cursorNY
        if typingRecently && !mouseMovedRecently && hasTypedPoint {
            lookX = max(-0.85, min(0.85, (lastTypedPoint.x - eyeOrigin.x) / 95.0))
            lookY = max(-0.30, min(0.92, (lastTypedPoint.y - eyeOrigin.y) / 125.0))
        } else if typingRecently && mouseMovedRecently && hasTypedPoint {
            let kdx = max(-0.85, min(0.85, (lastTypedPoint.x - eyeOrigin.x) / 95.0))
            lookX = cursorNX * 0.72 + kdx * 0.28
            lookY = cursorNY * 0.72 + 0.25
        }

        if sleepiness > 0.45 {
            headYaw.target = 0
            headPitch.target = 0.45 * sleepiness
        } else {
            headYaw.target = max(-1, min(1, lookX))
            headPitch.target = max(-1, min(1, lookY))
        }
        let headStiff = 88 + hunt * 75
        let headDamp = 14.5 + hunt * 4.5
        headYaw.step(dt, stiffness: headStiff, damping: headDamp)
        headPitch.step(dt, stiffness: headStiff, damping: headDamp)

        if time - lastPetTime > 0.28 {
            headTilt.target = bodyTilt.target * 0.45
                + headYaw.value * (0.11 + hunt * 0.05)
                - headYaw.value * headPitch.value * 0.04
        }
        headTilt.step(dt, stiffness: 130, damping: 16)

        eyeGaze.setTarget(CGPoint(x: lookX * 0.88, y: lookY * 0.85))
        eyeGaze.step(dt, stiffness: 210 + hunt * 80, damping: 21)

        if time - lastKeyTime > 0.45 && time - lastMouseClickTime > 0.45 {
            pupilScale.target = 1.0
        }
        pupilScale.step(dt, stiffness: 150, damping: 18)

        // 9. 眨眼（捕猎时锁定不眨眼）
        if isBlinking {
            blinkTimer += dt
            let dur: CGFloat = 0.14
            if blinkTimer >= dur {
                isBlinking = false
                blinkProgress = 0
                nextBlinkTime = time + CGFloat.random(in: 2.6...5.6) * (1 + night * 2.6)
            } else {
                blinkProgress = sin((blinkTimer / dur) * CGFloat.pi)
            }
        } else if time >= nextBlinkTime && sleepiness < 0.5 && petHeadIntensity < 0.3 && hunt < 0.35 {
            isBlinking = true
            blinkTimer = 0
        }

        // 10. 怒气：KPM > 60 开始积累（Windows 同款阈值）
        let angerTarget = time < forcedAngerUntil
            ? 1.0
            : min(1, max(0, (kpmValue - 60) / 160))
        angryLevel += (angerTarget - angryLevel) * min(1, dt * 15)
        if isAngryVisible {
            // 怒气符号显示时，星星/小花立刻清掉，两者不同时出现
            particles.removeAll { $0.kind == .star || $0.kind == .flower }
        }

        // 11. 尾巴相位（打字越快/越兴奋摆得越快）
        let kpmBoost = min(2.4, kpmValue / 160)
        let petBoost = max(petHeadIntensity, petBodyIntensity) * 1.4
        let tailSpeed = 1.85 + kpmBoost + petBoost + hunt * 2.8 - sleepiness * 1.1
        tailPhase += dt * tailSpeed

        // 12. 键帽辉光
        var visualActive = Set<PhysicalKey>()
        for k in pressedKeys { visualActive.insert(k.visualKey) }
        for k in Array(keyGlow.keys) {
            if visualActive.contains(k) {
                keyGlow[k] = 1
            } else {
                let v = (keyGlow[k] ?? 0) - dt * 4.5
                if v <= 0.01 { keyGlow.removeValue(forKey: k) } else { keyGlow[k] = v }
            }
        }
        for k in visualActive { keyGlow[k] = 1 }

        // 13. 按键气泡 / 粒子
        for i in floatingKeycaps.indices.reversed() {
            floatingKeycaps[i].age += dt
            floatingKeycaps[i].position.x += floatingKeycaps[i].velocity.dx * dt
            floatingKeycaps[i].position.y += floatingKeycaps[i].velocity.dy * dt
            floatingKeycaps[i].velocity.dx *= (1 - dt * 2.4)
            floatingKeycaps[i].velocity.dy *= (1 - dt * 1.6)
            if floatingKeycaps[i].age >= floatingKeycaps[i].lifetime {
                floatingKeycaps.remove(at: i)
            }
        }
        for i in particles.indices.reversed() {
            particles[i].age += dt
            particles[i].pos.x += particles[i].vel.dx * dt
            particles[i].pos.y += particles[i].vel.dy * dt
            if particles[i].age >= particles[i].life {
                particles.remove(at: i)
            } else if particles[i].kind == .sleepZ {
                // z 字往上飘时稍微加速
                particles[i].vel.dy -= 2.0 * dt
            }
        }
    }

    // MARK: - 尾巴/夜色/气泡

    var tailPhase: CGFloat = 0

    private func currentNightFactor() -> CGFloat {
        if let override = nightFactorOverride { return override }
        if time < nightCacheExpiry { return cachedNight }
        cachedNight = Physics.nightFactor()
        nightCacheExpiry = time + 30
        return cachedNight
    }

    static func nightFactor(for date: Date = Date()) -> CGFloat {
        let comps = Calendar.current.dateComponents([.hour, .minute], from: date)
        let hour = CGFloat(comps.hour ?? 12) + CGFloat(comps.minute ?? 0) / 60
        if hour >= 23 || hour < 6 { return 1 }
        if hour >= 21 { return (hour - 21) / 2 }
        if hour < 7.5 { return 1 - (hour - 6) / 1.5 }
        return 0
    }

    private var badgeCascade = 0
    private var lastBadgeTime: CGFloat = 0

    private func spawnFloatingKeycap(_ label: String, _ pt: CGPoint) {
        guard !label.isEmpty else { return }
        if time - lastBadgeTime < 0.38 {
            badgeCascade = (badgeCascade + 1) % 6
        } else {
            badgeCascade = 0
        }
        lastBadgeTime = time
        let spread: [CGFloat] = [-10, 14, -22, 26, 2, 36]
        let dx = spread[badgeCascade] + CGFloat.random(in: -3...3)
        let startX = max(55, min(315, pt.x + dx * 0.45))
        let startY = pt.y - 26 - CGFloat(badgeCascade % 2) * 8
        floatingKeycaps.append(FloatingKeycap(
            label: label,
            position: CGPoint(x: startX, y: startY),
            velocity: CGVector(dx: dx * 0.65, dy: -36 - CGFloat.random(in: 0...14)),
            age: 0, lifetime: 1.25, rotation: CGFloat.random(in: -0.07...0.07)))
        if floatingKeycaps.count > 16 {
            floatingKeycaps.removeFirst(floatingKeycaps.count - 16)
        }
    }
}
