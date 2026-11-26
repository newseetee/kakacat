# -*- coding: utf-8 -*-
"""按「颜色区域」描摹：黑色一块、绿色一圈，各画各的，不再猜描边。

这样原画里哪段有绿线、哪段没有（比如脖子处），描出来就是原样。
含孔洞处理：绿环的内边界作为孔，用 even-odd 填充。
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


def trace_region(mask, min_px=45, eps=0.32):
    """返回 [外轮廓..., 孔洞...]，坐标已是 360x320。"""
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
    # 孔洞：不与图像边界相连的背景块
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

    px = rgb[alpha]
    if len(px) == 0:
        continue
    # 取主要颜色（面积 >= 0.4%）
    uniq, counts = np.unique(px, axis=0, return_counts=True)
    order = np.argsort(-counts)
    keep = []
    total = counts.sum()
    for i in order[:8]:
        if counts[i] / total >= 0.004:
            keep.append(tuple(int(v) for v in uniq[i]))
    if not keep:
        continue

    # 每个像素归到最近的主色，得到干净的区域
    palette = np.array(keep)
    flat = rgb.reshape(-1, 3)
    d = ((flat[:, None, :] - palette[None, :, :]) ** 2).sum(axis=2)
    nearest = d.argmin(axis=1).reshape(rgb.shape[:2])

    shapes = []
    for ci, col in enumerate(keep):
        mask = alpha & (nearest == ci)
        # 每个色块都向外膨胀：大的(填充)膨胀 2px，小的(描边)膨胀 1px
        # 描边色（小面积）向内长 2px；填充色（大面积）向内收 1px -> 既不出界也无缝
        if ci > 0:
            for _ in range(2):
                mask = mask | shift_or(mask, 1, 0) | shift_or(mask, -1, 0) | shift_or(mask, 0, 1) | shift_or(mask, 0, -1)
        else:
            for _ in range(1):
                mask = mask & shift_or(mask, 1, 0) & shift_or(mask, -1, 0) & shift_or(mask, 0, 1) & shift_or(mask, 0, -1)
        dilation = 0
        for _ in range(dilation):
            mask = mask | shift_or(mask, 1, 0) | shift_or(mask, -1, 0) | shift_or(mask, 0, 1) | shift_or(mask, 0, -1)
        if mask.sum() < 45:
            continue
        contours = trace_region(mask)
        if not contours:
            continue
        shapes.append({
            "contours": contours,
            "fill": "#%02X%02X%02X" % col,
            "stroke": "#%02X%02X%02X" % col,
            "strokeW": 0.0,
            "area": int(mask.sum()),
        })
    shapes.sort(key=lambda s: s["area"])    # 小块(描边)先画，大块(填充)压在上面
    if shapes:
        result[name] = shapes
        report.append((name, len(shapes), shapes[0]["fill"]))

DST.write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")
(OUT / "traced.json").write_text(json.dumps(result, ensure_ascii=False), encoding="utf-8")

print(f"{'layer':18s} {'色块':>4s} {'主色':>9s}")
for r in report:
    print(f"{r[0]:18s} {r[1]:4d} {r[2]:>9s}")
print("size:", round(DST.stat().st_size / 1024, 1), "KB")
