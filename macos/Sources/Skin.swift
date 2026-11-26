import Cocoa

// MARK: - 皮肤：加载 traced.json 并用 CGPath 绘制（与 Windows 版同一份数据）
struct TracedShape {
    let path: CGPath
    let fill: NSColor
    let stroke: NSColor?
    let strokeWidth: CGFloat
}

/// skin.json 里的道具配色（键盘 / 鼠标）
struct SkinPalette {
    var kbCase = NSColor(srgbRed: 27.0 / 255, green: 26.0 / 255, blue: 26.0 / 255, alpha: 1)
    var kbDeck = NSColor(srgbRed: 42.0 / 255, green: 40.0 / 255, blue: 40.0 / 255, alpha: 1)
    var kbKey = NSColor(srgbRed: 234.0 / 255, green: 243.0 / 255, blue: 236.0 / 255, alpha: 1)
    var kbKeyBorder = NSColor(srgbRed: 107.0 / 255, green: 122.0 / 255, blue: 110.0 / 255, alpha: 0.8)
    var kbAccent = NSColor(srgbRed: 79.0 / 255, green: 239.0 / 255, blue: 85.0 / 255, alpha: 1)
    var kbGlow = NSColor(srgbRed: 79.0 / 255, green: 239.0 / 255, blue: 85.0 / 255, alpha: 1)

    var mouseBody = NSColor(srgbRed: 50.0 / 255, green: 48.0 / 255, blue: 48.0 / 255, alpha: 1)
    var mouseBorder = NSColor(srgbRed: 20.0 / 255, green: 20.0 / 255, blue: 20.0 / 255, alpha: 1)
    var mouseWheel = NSColor(srgbRed: 79.0 / 255, green: 239.0 / 255, blue: 85.0 / 255, alpha: 1)
}

/// skin.json 里的命中椭圆（用于智能鼠标穿透：只有猫头和身体吃鼠标事件）
struct SkinHitZone {
    var center: CGPoint
    var rx: CGFloat
    var ry: CGFloat

    func contains(_ p: CGPoint) -> Bool {
        guard rx > 0, ry > 0 else { return false }
        let dx = (p.x - center.x) / rx
        let dy = (p.y - center.y) / ry
        return dx * dx + dy * dy <= 1
    }
}

/// skin.json 的锚点（转头、手臂、尾巴、眼睛都用这一组，和 Windows 版一致）
struct SkinAnchors {
    var seat = CGPoint(x: 180.0, y: 237.0)
    var head = CGPoint(x: 180.0, y: 140.2)
    var headPivot = CGPoint(x: 180.0, y: 188.0)
    var eyeL = CGPoint(x: 154.2, y: 149.8)
    var eyeR = CGPoint(x: 205.8, y: 150.0)
    var shoulderL = CGPoint(x: 159.0, y: 190.0)
    var shoulderR = CGPoint(x: 201.0, y: 190.0)
    var tailRoot = CGPoint(x: 216.5, y: 203.8)
    var mouse = CGPoint(x: 78.0, y: 258.0)
}

/// 原始折线轮廓（球面变形 / 形体收放需要逐点处理，CGPath 不够）
struct TracedRawShape {
    let contours: [[CGPoint]]
    let fill: NSColor
    let stroke: NSColor?
    let strokeWidth: CGFloat
}

final class Skin {

    private var layers: [String: [TracedShape]] = [:]
    private var rawLayers: [String: [TracedRawShape]] = [:]
    var layerNames: [String] { Array(layers.keys) }

    private(set) var palette = SkinPalette()
    private(set) var anchors = SkinAnchors()
    private(set) var headZone = SkinHitZone(center: CGPoint(x: 180, y: 140), rx: 66, ry: 46)
    private(set) var bodyZone = SkinHitZone(center: CGPoint(x: 180, y: 196), rx: 58, ry: 46)

    func has(_ name: String) -> Bool { layers[name] != nil }

    func isOverCat(_ p: CGPoint) -> Bool {
        headZone.contains(p) || bodyZone.contains(p)
    }

    init?() {
        guard let url = Skin.resourceURL() else {
            NSLog("[KaKaCat] traced.json not found in bundle")
            return nil
        }
        guard let data = try? Data(contentsOf: url) else { return nil }
        guard let root = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else {
            NSLog("[KaKaCat] traced.json is not a JSON object")
            return nil
        }

        for (name, value) in root {
            guard let shapes = value as? [[String: Any]] else { continue }
            var out: [TracedShape] = []
            var rawOut: [TracedRawShape] = []
            for s in shapes {
                guard let raw = s["contours"] as? [[[Double]]] else { continue }
                let path = CGMutablePath()
                var contours: [[CGPoint]] = []
                for c in raw {
                    var pts: [CGPoint] = []
                    for p in c where p.count >= 2 {
                        pts.append(CGPoint(x: p[0], y: p[1]))
                    }
                    if pts.count >= 3 {
                        path.addPath(Skin.smoothPath(pts))
                        contours.append(pts)
                    }
                }
                if path.isEmpty { continue }
                let fill = Skin.color(s["fill"] as? String) ?? .black
                let stroke = Skin.color(s["stroke"] as? String)
                let sw = CGFloat((s["strokeW"] as? Double) ?? 0)
                out.append(TracedShape(path: path, fill: fill, stroke: stroke, strokeWidth: sw))
                rawOut.append(TracedRawShape(contours: contours, fill: fill,
                                             stroke: stroke, strokeWidth: sw))
            }
            if !out.isEmpty {
                layers[name] = out
                rawLayers[name] = rawOut
            }
        }
        loadMeta()
        NSLog("[KaKaCat] skin layers loaded: %d", layers.count)
        if layers.isEmpty { return nil }
    }

    /// 读取 skin.json 的道具配色与命中区（找不到时用内置默认值，不影响运行）
    private func loadMeta() {
        guard let url = Skin.jsonURL(named: "skin"),
              let data = try? Data(contentsOf: url),
              let root = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return }

        if let props = root["props"] as? [String: Any] {
            if let kb = props["keyboard"] as? [String: Any] {
                palette.kbCase = Skin.color(kb["case"] as? String) ?? palette.kbCase
                palette.kbDeck = Skin.color(kb["deck"] as? String) ?? palette.kbDeck
                palette.kbKey = Skin.color(kb["key"] as? String) ?? palette.kbKey
                palette.kbKeyBorder = Skin.color(kb["keyBorder"] as? String) ?? palette.kbKeyBorder
                palette.kbAccent = Skin.color(kb["accent"] as? String) ?? palette.kbAccent
                palette.kbGlow = Skin.color(kb["glow"] as? String) ?? palette.kbGlow
            }
            if let mouse = props["mouse"] as? [String: Any] {
                palette.mouseBody = Skin.color(mouse["body"] as? String) ?? palette.mouseBody
                palette.mouseBorder = Skin.color(mouse["border"] as? String) ?? palette.mouseBorder
                palette.mouseWheel = Skin.color(mouse["wheel"] as? String) ?? palette.mouseWheel
            }
        }

        if let zones = root["hitZones"] as? [String: Any] {
            if let head = zones["head"] as? [String: Any] {
                headZone = Skin.zone(head, fallback: headZone)
            }
            if let body = zones["body"] as? [String: Any] {
                bodyZone = Skin.zone(body, fallback: bodyZone)
            }
        }

        if let a = root["anchors"] as? [String: Any] {
            if let p = Skin.point(a["seat"]) { anchors.seat = p }
            if let p = Skin.point(a["head"]) { anchors.head = p }
            if let p = Skin.point(a["headPivot"]) { anchors.headPivot = p }
            if let p = Skin.point(a["eyeL"]) { anchors.eyeL = p }
            if let p = Skin.point(a["eyeR"]) { anchors.eyeR = p }
            if let p = Skin.point(a["shoulderL"]) { anchors.shoulderL = p }
            if let p = Skin.point(a["shoulderR"]) { anchors.shoulderR = p }
            if let p = Skin.point(a["tailRoot"]) { anchors.tailRoot = p }
            if let p = Skin.point(a["mouse"]) { anchors.mouse = p }
        }
    }

    private static func point(_ value: Any?) -> CGPoint? {
        guard let n = numbers(value), n.count >= 2 else { return nil }
        return CGPoint(x: n[0], y: n[1])
    }

    private static func zone(_ dict: [String: Any], fallback: SkinHitZone) -> SkinHitZone {
        guard let c = numbers(dict["c"]), c.count >= 2,
              let r = numbers(dict["r"]), r.count >= 2 else { return fallback }
        return SkinHitZone(center: CGPoint(x: c[0], y: c[1]), rx: r[0], ry: r[1])
    }

    private static func numbers(_ value: Any?) -> [CGFloat]? {
        if let arr = value as? [NSNumber] { return arr.map { CGFloat($0.doubleValue) } }
        if let arr = value as? [Double] { return arr.map { CGFloat($0) } }
        return nil
    }

    static func jsonURL(named name: String) -> URL? {
        if let u = Bundle.main.url(forResource: name, withExtension: "json") { return u }
        // 开发期兜底：可执行文件同级
        let exe = URL(fileURLWithPath: CommandLine.arguments[0]).deletingLastPathComponent()
        let p = exe.appendingPathComponent("\(name).json")
        return FileManager.default.fileExists(atPath: p.path) ? p : nil
    }

    static func resourceURL() -> URL? { jsonURL(named: "traced") }

    static func color(_ hex: String?) -> NSColor? {
        guard var h = hex else { return nil }
        if h.hasPrefix("#") { h.removeFirst() }
        guard h.count >= 6, let v = UInt32(h.prefix(6), radix: 16) else { return nil }
        return NSColor(srgbRed: CGFloat((v >> 16) & 0xFF) / 255.0,
                       green: CGFloat((v >> 8) & 0xFF) / 255.0,
                       blue: CGFloat(v & 0xFF) / 255.0,
                       alpha: 1)
    }

    /// 折线转平滑曲线（Catmull-Rom → 三次贝塞尔，张力 0.4，与 Windows 版观感一致）
    static func smoothPath(_ pts: [CGPoint]) -> CGPath {
        let p = CGMutablePath()
        let n = pts.count
        guard n >= 3 else { return p }
        p.move(to: pts[0])
        let t: CGFloat = 0.4 / 3.0
        for i in 0..<n {
            let p0 = pts[(i - 1 + n) % n]
            let p1 = pts[i]
            let p2 = pts[(i + 1) % n]
            let p3 = pts[(i + 2) % n]
            let c1 = CGPoint(x: p1.x + (p2.x - p0.x) * t, y: p1.y + (p2.y - p0.y) * t)
            let c2 = CGPoint(x: p2.x - (p3.x - p1.x) * t, y: p2.y - (p3.y - p1.y) * t)
            p.addCurve(to: p2, control1: c1, control2: c2)
        }
        p.closeSubpath()
        return p
    }

    /// 绘制一层（调用方负责 saveGState / restoreGState）
    func draw(_ name: String, in ctx: CGContext, alpha: CGFloat = 1) {
        guard let shapes = layers[name] else { return }
        ctx.saveGState()
        ctx.setAlpha(alpha)
        for s in shapes {
            ctx.saveGState()
            ctx.addPath(s.path)
            ctx.setFillColor(s.fill.cgColor)
            // 与 Windows 版 GDI+ 的 FillModeAlternate 保持一致：奇偶填充才能让
            // 手臂/眼睛等「外轮廓 + 内轮廓」的镂空正确出现（traced.json 里所有
            // 轮廓的绕向相同，用 winding 会把洞填实）。
            ctx.fillPath(using: .evenOdd)

            if let st = s.stroke, s.strokeWidth > 0.1 {
                // 内描边：裁剪到自身路径后向内描边
                ctx.addPath(s.path)
                ctx.clip()
                ctx.addPath(s.path)
                ctx.setStrokeColor(st.cgColor)
                ctx.setLineWidth(s.strokeWidth * 2.0)
                ctx.strokePath()
            }
            ctx.restoreGState()
        }
        ctx.restoreGState()
    }

    // MARK: - 逐点变形（对应 Windows TracedSkin::drawShaped / drawWarped）

    /// 身体逐点变形：肚皮变宽、脖子变窄；之后再整体缩放/旋转/平移。
    func drawShaped(_ name: String, in ctx: CGContext,
                    dx: CGFloat, dy: CGFloat, rotDeg: CGFloat, pivot: CGPoint,
                    sx: CGFloat, sy: CGFloat,
                    bellyGain: CGFloat, neckGain: CGFloat,
                    neckY: CGFloat, bellyY: CGFloat, centerX: CGFloat) {
        guard let shapes = rawLayers[name] else { return }
        let rad = rotDeg * CGFloat.pi / 180.0
        let cs = cos(rad), sn = sin(rad)
        let span = max(1.0, bellyY - neckY)

        ctx.saveGState()
        for s in shapes {
            let path = CGMutablePath()
            for contour in s.contours {
                var pts: [CGPoint] = []
                pts.reserveCapacity(contour.count)
                for p in contour {
                    let t01 = max(0.0, min(1.0, (p.y - neckY) / span))
                    let sc = 1.0 + bellyGain * t01 - neckGain * (1.0 - t01)
                    let x = centerX + (p.x - centerX) * sc
                    let px = (x - pivot.x) * sx
                    let py = (p.y - pivot.y) * sy
                    let rx = px * cs - py * sn
                    let ry = px * sn + py * cs
                    pts.append(CGPoint(x: rx + pivot.x + dx, y: ry + pivot.y + dy))
                }
                if pts.count >= 3 { path.addPath(Skin.smoothPath(pts)) }
            }
            ctx.addPath(path)
            ctx.setFillColor(s.fill.cgColor)
            ctx.fillPath(using: .evenOdd)
            if let st = s.stroke, s.strokeWidth > 0.1 {
                ctx.saveGState()
                ctx.addPath(path)
                ctx.clip()
                ctx.addPath(path)
                ctx.setStrokeColor(st.cgColor)
                ctx.setLineWidth(s.strokeWidth * 2.0)
                ctx.strokePath()
                ctx.restoreGState()
            }
        }
        ctx.restoreGState()
    }

    struct SphereWarp {
        var center: CGPoint
        var rx: CGFloat = 92
        var ry: CGFloat = 70
        var yaw: CGFloat = 0
        var pitch: CGFloat = 0
        var depthGain: CGFloat = 0.05
    }

    static func warpPoint(_ w: SphereWarp, _ p: CGPoint) -> CGPoint {
        let lx = p.x - w.center.x
        let ly = p.y - w.center.y
        let nx = lx / max(1.0, w.rx)
        let ny = ly / max(1.0, w.ry)
        let r = sqrt(nx * nx + ny * ny)
        let rc = min(1.0, r)
        let nz = cos(rc * CGFloat.pi / 2.0)

        let cy = cos(w.yaw), sy = sin(w.yaw)
        let cp = cos(w.pitch), sp = sin(w.pitch)

        let x1 = nx * cy + nz * sy
        let z1 = -nx * sy + nz * cy
        let y1 = ny * cp - z1 * sp
        let z2 = ny * sp + z1 * cp
        let persp = 1.0 + z2 * w.depthGain

        return CGPoint(x: w.center.x + x1 * w.rx * persp,
                       y: w.center.y + y1 * w.ry * persp)
    }

    /// 眼睛专用：逐点球面投影 + 上/下半区纵向位移 + 开心时左右外移。
    func drawWarped(_ name: String, in ctx: CGContext, warp: SphereWarp,
                    dx: CGFloat, dy: CGFloat, alpha: CGFloat = 1,
                    rotDeg: CGFloat, pivot: CGPoint,
                    scaleX: CGFloat, scaleY: CGFloat,
                    shiftUpperY: CGFloat, splitY: CGFloat,
                    spreadPx: CGFloat, spreadCenterX: CGFloat) {
        guard let shapes = rawLayers[name] else { return }

        var sumY: CGFloat = 0
        var count: CGFloat = 0
        for s in shapes {
            for c in s.contours {
                for p in c { sumY += p.y; count += 1 }
            }
        }
        let avgY = count > 0 ? sumY / count : 0
        var shapeShift: CGFloat = 0
        if shiftUpperY != 0 {
            shapeShift = (avgY < splitY) ? shiftUpperY : shiftUpperY * 0.35
        }

        let rad = rotDeg * CGFloat.pi / 180.0
        ctx.saveGState()
        ctx.translateBy(x: dx, y: dy)
        ctx.translateBy(x: pivot.x, y: pivot.y)
        ctx.rotate(by: rad)
        ctx.scaleBy(x: scaleX, y: scaleY)
        ctx.translateBy(x: -pivot.x, y: -pivot.y)
        ctx.setAlpha(alpha)

        for s in shapes {
            let path = CGMutablePath()
            for contour in s.contours {
                var spread: CGFloat = 0
                if spreadPx != 0 {
                    let cx = contour.reduce(0) { $0 + $1.x } / CGFloat(contour.count)
                    let dxc = cx - spreadCenterX
                    if abs(dxc) > 12 { spread = dxc > 0 ? spreadPx : -spreadPx }
                }
                var pts: [CGPoint] = []
                pts.reserveCapacity(contour.count)
                for p in contour {
                    var q = Skin.warpPoint(warp, p)
                    q.y += shapeShift
                    q.x += spread
                    pts.append(q)
                }
                if pts.count >= 3 { path.addPath(Skin.smoothPath(pts)) }
            }
            ctx.addPath(path)
            ctx.setFillColor(s.fill.cgColor)
            ctx.fillPath(using: .evenOdd)
            if let st = s.stroke, s.strokeWidth > 0.1 {
                ctx.saveGState()
                ctx.addPath(path)
                ctx.clip()
                ctx.addPath(path)
                ctx.setStrokeColor(st.cgColor)
                ctx.setLineWidth(s.strokeWidth * 2.0)
                ctx.strokePath()
                ctx.restoreGState()
            }
        }
        ctx.restoreGState()
    }

    /// 图层主色（脖子补丁等用）
    func firstFillColor(_ name: String) -> NSColor? {
        rawLayers[name]?.first?.fill
    }

    /// 最靠左的点（尾巴根部）
    func leftmostPoint(_ name: String) -> CGPoint? {
        guard let shapes = rawLayers[name] else { return nil }
        var bestX = CGFloat.greatestFiniteMagnitude
        var best: CGPoint?
        for s in shapes { for c in s.contours { for p in c {
            if p.x < bestX { bestX = p.x; best = p }
        } } }
        return best
    }

    /// 只描边（不填充），用于给怒气符号加白色外描边
    func strokeAll(_ name: String, in ctx: CGContext, color: NSColor, lineWidth: CGFloat,
                   alpha: CGFloat = 1) {
        guard let shapes = layers[name] else { return }
        ctx.saveGState()
        ctx.setAlpha(alpha)
        ctx.setStrokeColor(color.cgColor)
        ctx.setLineWidth(lineWidth)
        ctx.setLineJoin(.round)
        ctx.setLineCap(.round)
        for s in shapes {
            ctx.addPath(s.path)
            ctx.strokePath()
        }
        ctx.restoreGState()
    }

    /// 离某点最远的轮廓点（手臂 press 图层的「爪尖」）
    func farthestPoint(_ name: String, from p: CGPoint) -> (point: CGPoint, distance: CGFloat)? {
        guard let shapes = rawLayers[name] else { return nil }
        var best: CGFloat = 0
        var bestPoint: CGPoint?
        for s in shapes {
            for c in s.contours {
                for q in c {
                    let d = hypot(q.x - p.x, q.y - p.y)
                    if d > best { best = d; bestPoint = q }
                }
            }
        }
        guard let bp = bestPoint else { return nil }
        return (bp, best)
    }

    /// 图层所有点的最大 y（身体脚底线）
    func maxY(_ name: String) -> CGFloat? {
        guard let shapes = rawLayers[name] else { return nil }
        var best = -CGFloat.greatestFiniteMagnitude
        for s in shapes { for c in s.contours { for p in c { best = max(best, p.y) } } }
        return best > -1e8 ? best : nil
    }
}
