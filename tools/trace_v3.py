# -*- coding: utf-8 -*-
"""描摹 v3：先铺「轮廓色底片」，再把内部色块压上去。

结构：
  shape[0] = 整层轮廓（用边缘主色填充）-> 保证边缘色永远在外圈
  shape[1..] = 内部各色块（向内收 2px）-> 永远在内圈，不可能溢出
只有一个颜色的图层（眼睛/嘴/尾巴）不加底片，避免重影。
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

LAYERS = [
    "tail_01", "tail_02", "tail_03",
    "body_base", "head_base",
    "ear_left_alert", "ear_right_alert", "ear_left_fold", "ear_right_fold",
    "eyes_open", "eyes_closed", "eyes_happy", "eyes_special",
    "arm_left_idle", "arm_left_press", "arm_right_idle", "arm_right_press",
]


def shift_or(m, dy, dx):
    out = np.zeros_like(m)
    out[max(0, dy):m.shape[0] + min(0, dy), max(0, dx):m.shape[1] + min(0, dx)] = \
        m[max(0, -dy):m.shape[0] + min(0, -dy), max(0, -dx):m.shape[1] + min(0, -dx)]
    return out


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


def trace_outer(m, start):
    h, w = m.shape
    dirs = [(-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1), (0, -1), (-1, -1)]
    sp = (start[1], start[0])
    contour = [sp]
    prev = 7
    cur = sp
    for _ in range(h * w * 4):
        found = False
        for k in range(8):
            d = (prev + 1 + k) % 8
            ny, nx = cur[1] + dirs[d][0], cur[0] + dirs[d][1]
            if 0 <= ny < h and 0 <= nx < w and m[ny, nx]:
                cur = (nx, ny)
                prev = (d + 4) % 8
                contour.append(cur)
                found = True
                break
        if not found:
            break
        if cur == sp and len(contour) > 3:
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


def trace_region(mask, min_px=45, eps=0.22):
    h, w = mask.shape
    out = []
    for comp in components(mask, min_px):
        sub = np.zeros_like(mask)
        sub[comp[:, 1], comp[:, 0]] = True
        ys, xs = comp[:, 1], comp[:, 0]
        c = trace_outer(sub, (int(ys.min()), int(xs[int(np.argmin(ys))])))
        if len(c) > 2 and c[0] == c[-1]:
            c = c[:-1]
        c = rdp(c, eps)
        if len(c) >= 3:
            out.append([[round(x / 2.0, 1), round(y / 2.0, 1)] for x, y in c])
    bg = ~mask
    for comp in components(bg, min_px):
        if comp[:, 0].min() <= 0 or comp[:, 1].min() <= 0:
            continue
        if comp[:, 0].max() >= w - 1 or comp[:, 1].max() >= h - 1:
            continue
        sub = np.zeros_like(mask)
        sub[comp[:, 1], comp[:, 0]] = True
        ys, xs = comp[:, 1], comp[:, 0]
        c = trace_outer(sub, (int(ys.min()), int(xs[int(np.argmin(ys))])))
        if len(c) > 2 and c[0] == c[-1]:
            c = c[:-1]
        c = rdp(c, eps)
        if len(c) >= 3:
            out.append([[round(x / 2.0, 1), round(y / 2.0, 1)] for x, y in c])
    return out


result = {}
report = []

for name in LAYERS:
    p = SKIN / f"{name}.png"
    if not p.exists():
        continue
    img = Image.open(p).convert("RGBA")
    arr = np.asarray(img).astype(int)
    rgb = arr[:, :, :3]
    alpha = arr[:, :, 3] > 140
    if name.startswith("ear_"):
        for _ in range(2):
            alpha = alpha | shift_or(alpha, 1, 0) | shift_or(alpha, -1, 0) | shift_or(alpha, 0, 1) | shift_or(alpha, 0, -1)
    if alpha.sum() < 60:
        continue

    px = rgb[alpha]
    uniq, counts = np.unique(px, axis=0, return_counts=True)
    order = np.argsort(-counts)
    palette = [tuple(int(v) for v in uniq[i]) for i in order[:6] if counts[i] / counts.sum() >= 0.004]
    if not palette:
        continue
    pal_arr = np.array(palette)
    flat = rgb.reshape(-1, 3)
    nearest = ((flat[:, None, :] - pal_arr[None, :, :]) ** 2).sum(axis=2).argmin(axis=1).reshape(rgb.shape[:2])

    # 边缘主色 = 轮廓色
    inner = alpha.copy()
    for _ in range(2):
        inner = inner & shift_or(inner, 1, 0) & shift_or(inner, -1, 0) & shift_or(inner, 0, 1) & shift_or(inner, 0, -1)
    ring = alpha & ~inner
    rim_idx = 0
    if ring.sum() > 0:
        vals = nearest[ring]
        rim_idx = int(np.bincount(vals).argmax())

    shapes = []

    def erode_mask(m, n):
        for _ in range(n):
            m = m & shift_or(m, 1, 0) & shift_or(m, -1, 0) & shift_or(m, 0, 1) & shift_or(m, 0, -1)
        return m

    # 内部主色 = 非轮廓色里面积最大的
    best_i, best_n = -1, 0
    for ci, col in enumerate(palette):
        n = int((alpha & (nearest == ci)).sum())
        if ci != rim_idx and n > best_n:
            best_n, best_i = n, ci

    has_rim = (len(palette) > 1 and best_n > 40)
    if has_rim:
        # 黑色内芯：整层轮廓向内收 5px（= 绿边宽度），保证黑色绝不出绿边
        core = erode_mask(alpha, 5)
        if core.sum() > 60:
            cs = trace_region(core)
            if cs:
                shapes.append({"contours": cs, "fill": "#%02X%02X%02X" % palette[best_i],
                               "stroke": "#%02X%02X%02X" % palette[best_i], "strokeW": 0.0,
                               "area": int(core.sum())})
        # 绿边：只画原画里真的是绿色的那些像素（不是整条轮廓）
        ring_mask = alpha & (nearest == rim_idx)
        if ring_mask.sum() > 40:
            cs = trace_region(ring_mask)
            if cs:
                shapes.append({"contours": cs, "fill": "#%02X%02X%02X" % palette[rim_idx],
                               "stroke": "#%02X%02X%02X" % palette[rim_idx], "strokeW": 0.0,
                               "area": int(ring_mask.sum())})
    else:
        cs = trace_region(alpha)
        if cs:
            shapes.append({"contours": cs, "fill": "#%02X%02X%02X" % palette[rim_idx],
                           "stroke": "#%02X%02X%02X" % palette[rim_idx], "strokeW": 0.0,
                           "area": int(alpha.sum())})

    # 其它细节色（高光等）
    for ci, col in enumerate(palette):
        if ci == rim_idx or ci == best_i:
            continue
        mask = alpha & (nearest == ci)
        if mask.sum() < 40:
            continue
        cs = trace_region(mask)
        if cs:
            shapes.append({"contours": cs, "fill": "#%02X%02X%02X" % col,
                           "stroke": "#%02X%02X%02X" % col, "strokeW": 0.0,
                           "area": int(mask.sum())})

    if shapes:
        result[name] = shapes
        report.append((name, len(shapes)))

DST.write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")
(OUT / "traced.json").write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")
print("layers:", len(report), " size:", round(DST.stat().st_size / 1024, 1), "KB")
for r in report:
    print(f"  {r[0]:18s} shapes={r[1]}")
