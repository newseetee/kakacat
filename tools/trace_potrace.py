# -*- coding: utf-8 -*-
"""用 potrace 把分层 PNG 描摹成平滑贝塞尔曲线，输出 traced.json。

改进点（相对手写多边形描摹）：
  1. potrace 输出真贝塞尔，曲线平滑、锚点少
  2. 耳朵层先膨胀 2px，盖住头轮廓的接缝
  3. 描边宽度按层估算（描边像素量 / 轮廓周长）
  4. 眼睛等无描边层自动 strokeW=0
"""
import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, r"D:\dsh\toolchain\pylibs")
import potrace  # noqa: E402

SKIN = Path(r"D:\dsh\KuroCat-skin\windows\skins\alien_kitten")
OUT = Path(r"D:\dsh\KuroCat-皮肤改造\out")
OUT.mkdir(parents=True, exist_ok=True)

LAYERS = [
    "tail_01", "tail_02", "tail_03",
    "body_base", "head_base",
    "ear_left_alert", "ear_right_alert", "ear_left_fold", "ear_right_fold",
    "eyes_open", "eyes_closed", "eyes_happy", "eyes_special",
    "arm_left_idle", "arm_left_press", "arm_right_idle", "arm_right_press",
]


def colors_of(img):
    a = np.asarray(img).astype(int)
    mask = a[:, :, 3] > 200
    px = a[mask][:, :3]
    if len(px) == 0:
        return (0, 0, 0), None, 0.0
    uniq, counts = np.unique(px, axis=0, return_counts=True)
    order = np.argsort(-counts)
    fill = tuple(int(v) for v in uniq[order[0]])
    stroke = None
    for i in order[1:6]:
        col = tuple(int(v) for v in uniq[i])
        if sum(abs(col[k] - fill[k]) for k in range(3)) > 60 and counts[i] / counts.sum() > 0.06:
            stroke = col
            break
    return fill, stroke, (counts[order[1]] / counts.sum() if len(order) > 1 else 0.0)


def dilate(mask, r=2):
    m = mask.copy()
    for _ in range(r):
        m = m | np.roll(m, 1, 0) | np.roll(m, -1, 0) | np.roll(m, 1, 1) | np.roll(m, -1, 1)
    return m


def xy(p):
    """potracer 的 _Point 对象 / 元组都兼容。"""
    if hasattr(p, "x"):
        return (float(p.x), float(p.y))
    return (float(p[0]), float(p[1]))


def sample_curve(curve, steps=5):
    """把 potrace 的一条闭合曲线采样成点列（逻辑坐标 360x320）。"""
    pts = []
    segs = curve.segments
    if not segs:
        return pts
    sx, sy = xy(curve.start_point)
    pts.append((sx / 2.0, sy / 2.0))
    cx, cy = sx, sy
    for seg in segs:
        is_corner = seg.is_corner
        if is_corner:
            ax, ay = xy(seg.c)
            bx, by = xy(seg.end_point)
            pts.append((ax / 2.0, ay / 2.0))
            pts.append((bx / 2.0, by / 2.0))
        else:
            c1 = xy(seg.c1)
            c2 = xy(seg.c2)
            ex, ey = xy(seg.end_point)
            for i in range(1, steps + 1):
                t = i / steps
                u = 1 - t
                x = u**3 * cx + 3 * u * u * t * c1[0] + 3 * u * t * t * c2[0] + t**3 * ex
                y = u**3 * cy + 3 * u * u * t * c1[1] + 3 * u * t * t * c2[1] + t**3 * ey
                pts.append((x / 2.0, y / 2.0))
            cx, cy = ex, ey
    # 去掉与起点重合的收尾点
    if len(pts) > 2 and abs(pts[0][0] - pts[-1][0]) < 0.3 and abs(pts[0][1] - pts[-1][1]) < 0.3:
        pts.pop()
    return pts


def perimeter(pts):
    if len(pts) < 2:
        return 0.0
    a = np.array(pts)
    d = np.diff(np.vstack([a, a[:1]]), axis=0)
    return float(np.hypot(d[:, 0], d[:, 1]).sum())


result = {}
stats = []
for name in LAYERS:
    p = SKIN / f"{name}.png"
    if not p.exists():
        continue
    img = Image.open(p).convert("RGBA")
    arr = np.asarray(img)
    mask = arr[:, :, 3] > 128
    if name.startswith("ear_"):
        mask = dilate(mask, 2)

    fill, stroke, ratio = colors_of(img)
    bmp = potrace.Bitmap(np.where(mask, 0.0, 1.0).astype(np.float64))
    path = bmp.trace(turdsize=6, alphamax=1.0, opticurve=1, opttolerance=0.35)

    contours = []
    bbox = [1e9, 1e9, -1e9, -1e9]
    for curve in path:
        pts = sample_curve(curve)
        if len(pts) >= 4:
            for x, y in pts:
                bbox[0] = min(bbox[0], x); bbox[1] = min(bbox[1], y)
                bbox[2] = max(bbox[2], x); bbox[3] = max(bbox[3], y)
            contours.append([[round(x, 1), round(y, 1)] for x, y in pts])

    # 描边宽度：描边像素面积 / 轮廓周长
    stroke_w = 0.0
    if stroke is not None:
        per = sum(perimeter(c) for c in contours)
        stroke_px = int(((np.abs(arr[:, :, :3].astype(int) - np.array(stroke)).sum(axis=2) < 30)
                         & mask).sum())
        if per > 1:
            stroke_w = max(2.5, min(12.0, stroke_px / per))

    result[name] = {
        "fill": "#%02X%02X%02X" % fill,
        "stroke": "#%02X%02X%02X" % (stroke or fill),
        "strokeW": round(stroke_w, 2),
        "contours": contours,
    }
    stats.append((name, len(contours), sum(len(c) for c in contours), round(stroke_w, 1)))
    if bbox[2] > 380 or bbox[3] > 340:
        print("  !! bbox out of range:", name, [round(v, 1) for v in bbox])

(OUT / "traced.json").write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")
dst = Path(r"D:\dsh\KuroCat-skin\windows\skins\alien_traced\traced.json")
dst.write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")

print(f"{'layer':18s} {'轮廓':>4s} {'锚点':>5s} {'线宽':>4s}")
for s in stats:
    print(f"{s[0]:18s} {s[1]:4d} {s[2]:5d} {s[3]:4.1f}")
print("size:", round(dst.stat().st_size / 1024, 1), "KB")
