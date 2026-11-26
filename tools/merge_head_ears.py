# -*- coding: utf-8 -*-
"""把「头 + 双耳」合并成一条轮廓，追加到 traced.json。

原因：耳朵和头分开描时，两者轮廓在耳根处永远对不齐；
合并成一条路径后，耳根就是同一条线的一部分，永远不会散。
"""
import json
import sys
from collections import deque
from pathlib import Path

import numpy as np
from PIL import Image
import importlib.util as _u
_s = _u.spec_from_file_location('tv3mod', r'D:\dsh\KuroCat-skin\tools\trace_v3.py')
_m = _u.module_from_spec(_s)
_s.loader.exec_module(_m)
trace_region = _m.trace_region

sys.path.insert(0, str(Path(__file__).parent))
SKIN = Path(r"D:\dsh\KuroCat-skin\windows\skins\alien_kitten")
DST = Path(r"D:\dsh\KuroCat-skin\windows\skins\alien_traced\traced.json")


def shift_or(m, dy, dx):
    out = np.zeros_like(m)
    out[max(0, dy):m.shape[0] + min(0, dy), max(0, dx):m.shape[1] + min(0, dx)] = \
        m[max(0, -dy):m.shape[0] + min(0, -dy), max(0, -dx):m.shape[1] + min(0, -dx)]
    return out


def erode(m, n):
    for _ in range(n):
        m = m & shift_or(m, 1, 0) & shift_or(m, -1, 0) & shift_or(m, 0, 1) & shift_or(m, 0, -1)
    return m


def components(mask, min_px):
    h, w = mask.shape
    seen = np.zeros((h, w), dtype=bool)
    out = []
    for sy in range(h):
        for sx in range(w):
            if not mask[sy, sx] or seen[sy, sx]:
                continue
            q = deque([(sy, sx)])
            seen[sy, sx] = True
            pts = []
            while q:
                y, x = q.popleft()
                pts.append((x, y))
                for dy, dx in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                    ny, nx = y + dy, x + dx
                    if 0 <= ny < h and 0 <= nx < w and mask[ny, nx] and not seen[ny, nx]:
                        seen[ny, nx] = True
                        q.append((ny, nx))
            if len(pts) >= min_px:
                out.append(np.array(pts))
    return out


def trace_outer(m, start):
    h, w = m.shape
    dirs = [(-1, 0), (-1, 1), (0, 1), (1, 1), (1, 0), (1, -1), (0, -1), (-1, -1)]
    sp = (start[1], start[0])
    c = [sp]
    prev, cur = 7, sp
    for _ in range(h * w * 4):
        found = False
        for k in range(8):
            d = (prev + 1 + k) % 8
            ny, nx = cur[1] + dirs[d][0], cur[0] + dirs[d][1]
            if 0 <= ny < h and 0 <= nx < w and m[ny, nx]:
                cur = (nx, ny)
                prev = (d + 4) % 8
                c.append(cur)
                found = True
                break
        if not found or (cur == sp and len(c) > 3):
            break
    return c


def rdp(points, eps=0.25):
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


def trace_mask_local(mask, min_px=45):
    out = []
    h, w = mask.shape
    for comp in components(mask, min_px):
        sub = np.zeros_like(mask)
        sub[comp[:, 1], comp[:, 0]] = True
        ys, xs = comp[:, 1], comp[:, 0]
        c = trace_outer(sub, (int(ys.min()), int(xs[int(np.argmin(ys))])))
        if len(c) > 2 and c[0] == c[-1]:
            c = c[:-1]
        c = rdp(c)
        if len(c) >= 3:
            out.append([[round(x / 2.0, 1), round(y / 2.0, 1)] for x, y in c])
    return out


def load_mask(name):
    p = SKIN / f"{name}.png"
    if not p.exists():
        return None, None
    arr = np.asarray(Image.open(p).convert("RGBA")).astype(int)
    return arr[:, :, 3] > 140, arr[:, :, :3]


def build(state):
    head_m, head_rgb = load_mask("head_base")
    el, el_rgb = load_mask(f"ear_left_{state}")
    er, er_rgb = load_mask(f"ear_right_{state}")
    if head_m is None:
        return None

    # 合并 alpha 与颜色（耳朵优先，因为耳朵在外侧）
    m = head_m.copy()
    rgb = head_rgb.copy()
    for em, ergb in ((el, el_rgb), (er, er_rgb)):
        if em is not None:
            m = m | em
            rgb = np.where(em[:, :, None], ergb, rgb)

    # 按真实颜色分区：黑芯 / 绿边（原画没有绿的地方不会变绿）
    px = rgb[m]
    uniq, cnt = np.unique(px, axis=0, return_counts=True)
    palette = [tuple(int(v) for v in uniq[i]) for i in np.argsort(-cnt)[:4]
               if cnt[i] / cnt.sum() >= 0.01]
    pal = np.array(palette)
    flat = rgb.reshape(-1, 3)
    nearest = ((flat[:, None, :] - pal[None, :, :]) ** 2).sum(axis=2).argmin(axis=1).reshape(rgb.shape[:2])

    shapes = []
    for ci, col in enumerate(palette):
        mask = m & (nearest == ci)
        if mask.sum() < 60:
            continue
        # 关键：头部的绿色轮廓在脖子以下截断（原画里那里没有闭合线），
        # 让身体的绿顶边自然接上去
        if col == max(palette, key=lambda c: 0) or True:
            pass
        if m is not None:
            isRing = [False]
        # 判断是否为轮廓色：不是面积最大的那个色
        areas = [(int((m & (nearest == k)).sum())) for k in range(len(palette))]
        ringIdx = None
        if len(palette) > 1:
            ringIdx = int(np.argmin(areas))
        if ci == ringIdx:
            cut = mask.copy()
            cut[372:, :] = False          # 720x640 里 y>=372（逻辑 186）的部分不要
            mask = cut
        cs = trace_region(mask)
        if cs:
            shapes.append({"contours": cs, "fill": "#%02X%02X%02X" % col,
                           "stroke": "#%02X%02X%02X" % col, "strokeW": 0.0,
                           "area": int(mask.sum())})
    return shapes


data = json.loads(DST.read_text(encoding="utf-8"))
for state in ("alert", "fold"):
    shapes = build(state)
    if shapes:
        data[f"head_all_{state}"] = shapes
        print(f"head_all_{state}: {len(shapes)} shapes")
DST.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
print("total layers:", len(data), "size:", round(DST.stat().st_size / 1024, 1), "KB")
