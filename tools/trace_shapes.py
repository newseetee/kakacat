# -*- coding: utf-8 -*-
"""按「连通块」逐个采样填充色/描边色，再描摹成轮廓。

关键改进：
  * 填充色取「腐蚀后的内部」主色，描边色取「边缘环带」主色 —— 不会再反色
  * 多色图层（眼睛带高光）会被拆成多个块，每块用自己的颜色
  * 环带色 ≈ 填充色时判定为「无描边」，线宽记 0
"""
import json
import sys
from collections import deque
from pathlib import Path

import numpy as np
from PIL import Image

SKIN = Path(r"D:\dsh\KuroCat-skin\windows\skins\alien_kitten")
OUT = Path(r"D:\dsh\KuroCat-皮肤改造\out")
DST = Path(r"D:\dsh\KuroCat-skin\windows\skins\alien_traced\traced.json")
OUT.mkdir(parents=True, exist_ok=True)

LAYERS = [
    "tail_01", "tail_02", "tail_03",
    "body_base", "head_base",
    "ear_left_alert", "ear_right_alert", "ear_left_fold", "ear_right_fold",
    "eyes_open", "eyes_closed", "eyes_happy", "eyes_special",
    "arm_left_idle", "arm_left_press", "arm_right_idle", "arm_right_press",
]


def shift_or(m, dy, dx):
    out = np.zeros_like(m)
    ys = slice(max(0, dy), m.shape[0] + min(0, dy))
    xs = slice(max(0, dx), m.shape[1] + min(0, dx))
    ys2 = slice(max(0, -dy), m.shape[0] + min(0, -dy))
    xs2 = slice(max(0, -dx), m.shape[1] + min(0, -dx))
    out[ys, xs] = m[ys2, xs2]
    return out


def erode(m, r):
    for _ in range(r):
        m = m & shift_or(m, 1, 0) & shift_or(m, -1, 0) & shift_or(m, 0, 1) & shift_or(m, 0, -1)
    return m


def dominant_color(rgb, mask):
    if not mask.any():
        return None, 0
    px = rgb[mask]
    uniq, counts = np.unique(px, axis=0, return_counts=True)
    i = int(np.argmax(counts))
    return tuple(int(v) for v in uniq[i]), int(counts[i])


def components(mask, min_px):
    h, w = mask.shape
    labels = np.zeros((h, w), dtype=np.int32)
    out = []
    cur = 0
    for sy in range(h):
        row = mask[sy]
        for sx in range(w):
            if not row[sx] or labels[sy, sx]:
                continue
            cur += 1
            q = deque([(sy, sx)])
            labels[sy, sx] = cur
            pts = []
            while q:
                y, x = q.popleft()
                pts.append((x, y))
                for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < h and 0 <= nx < w and mask[ny, nx] and not labels[ny, nx]:
                        labels[ny, nx] = cur
                        q.append((ny, nx))
            if len(pts) >= min_px:
                out.append(np.array(pts))
    return out


def trace_outer(comp_mask, start):
    h, w = comp_mask.shape
    dirs = [(-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1), (0, -1), (-1, -1)]
    start_px = (start[1], start[0])
    contour = [start_px]
    prev_dir = 7
    cur = start_px
    for _ in range(h * w * 4):
        found = False
        for k in range(8):
            d = (prev_dir + 1 + k) % 8
            ny, nx = cur[1] + dirs[d][0], cur[0] + dirs[d][1]
            if 0 <= ny < h and 0 <= nx < w and comp_mask[ny, nx]:
                cur = (nx, ny)
                prev_dir = (d + 4) % 8
                contour.append(cur)
                found = True
                break
        if not found:
            break
        if cur == start_px and len(contour) > 3:
            break
    return contour


def rdp(points, eps):
    if len(points) < 3:
        return points
    pts = np.array(points, dtype=float)
    keep = np.zeros(len(pts), dtype=bool)
    keep[0] = keep[-1] = True

    def rec(i, j):
        if j <= i + 1:
            return
        a, b = pts[i], pts[j]
        ab = b - a
        norm = float(np.hypot(ab[0], ab[1])) or 1.0
        rel = pts[i + 1:j] - a
        d = np.abs(ab[0] * rel[:, 1] - ab[1] * rel[:, 0]) / norm
        k = int(np.argmax(d))
        if d[k] > eps:
            keep[i + 1 + k] = True
            rec(i, i + 1 + k)
            rec(i + 1 + k, j)

    rec(0, len(pts) - 1)
    return [tuple(p) for p in pts[keep]]


def perimeter(pts):
    if len(pts) < 3:
        return 0.0
    a = np.array(pts, dtype=float)
    d = np.diff(np.vstack([a, a[:1]]), axis=0)
    return float(np.hypot(d[:, 0], d[:, 1]).sum())


result = {}
report = []

for name in LAYERS:
    p = SKIN / f"{name}.png"
    if not p.exists():
        continue
    img = Image.open(p).convert("RGBA")
    arr = np.asarray(img).astype(int)
    rgb = arr[:, :, :3]
    alpha = arr[:, :, 3] > 128
    if name.startswith("ear_"):
        for _ in range(2):
            alpha = alpha | shift_or(alpha, 1, 0) | shift_or(alpha, -1, 0) | shift_or(alpha, 0, 1) | shift_or(alpha, 0, -1)

    comps = components(alpha, 60)
    # 大块先画，小块（高光/嘴）后画
    comps.sort(key=len, reverse=True)

    shapes = []
    for comp in comps:
        mask = np.zeros_like(alpha)
        mask[comp[:, 1], comp[:, 0]] = True

        inner = erode(mask, 5)
        if inner.sum() < 20:
            inner = erode(mask, 2)
        fill, fill_n = dominant_color(rgb, inner if inner.sum() >= 20 else mask)

        ring = mask & ~inner
        stroke, _ = dominant_color(rgb, ring)
        dist = 0 if stroke is None else sum(abs(stroke[k] - fill[k]) for k in range(3))

        ys, xs = comp[:, 1], comp[:, 0]
        start = (int(ys.min()), int(xs[int(np.argmin(ys))]))
        contour = trace_outer(mask, start)
        if len(contour) > 2 and contour[0] == contour[-1]:
            contour = contour[:-1]
        contour = rdp(contour, 0.7)
        if len(contour) < 3:
            continue
        pts = [[round(x / 2.0, 1), round(y / 2.0, 1)] for x, y in contour]
        per = perimeter(pts)
        stroke_w = 0.0
        if dist > 60 and per > 1:
            ring_px = int(ring.sum())
            stroke_w = max(2.0, min(7.0, ring_px / per / 2.0))
        shapes.append({
            "contours": [pts],
            "fill": "#%02X%02X%02X" % fill,
            "stroke": "#%02X%02X%02X" % (stroke if dist > 60 else fill),
            "strokeW": round(stroke_w, 2),
            "area": int(len(comp)),
        })

    if not shapes:
        continue
    result[name] = shapes
    report.append((name, len(shapes), shapes[0]["fill"], shapes[0]["stroke"], shapes[0]["strokeW"]))

DST.write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")
(OUT / "traced.json").write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")

print(f"{'layer':18s} {'块':>3s} {'fill':>8s} {'stroke':>8s} {'w':>4s}")
for r in report:
    print(f"{r[0]:18s} {r[1]:3d} {r[2]:>8s} {r[3]:>8s} {r[4]:4.1f}")
print("size:", round(DST.stat().st_size / 1024, 1), "KB")
