# -*- coding: utf-8 -*-
"""重建 head_all_alert / head_all_fold：
   头部绿线 = 原绿线 − 身体轮廓范围（那样下巴下面就不再有横线，
   绿色由身体的绿轮廓在肩部自然接上）。

只改写 traced.json 里的这两个图层，其它图层原样保留。
"""
import json
import sys
from collections import deque
from pathlib import Path

import numpy as np
from PIL import Image

SKIN = Path(r"D:\dsh\KuroCat-skin\windows\skins\alien_kitten")
DST = Path(r"D:\dsh\KuroCat-skin\windows\skins\alien_traced\traced.json")
TOOLS = Path(r"D:\dsh\KuroCat-skin\tools")

sys.path.insert(0, str(TOOLS))
import importlib.util as _u
_spec = _u.spec_from_file_location("tv3", str(TOOLS / "trace_v3.py"))
_mod = _u.module_from_spec(_spec)
_spec.loader.exec_module(_mod)          # 会顺带重跑一次 trace_v3，产出最新的 traced.json
trace_region = _mod.trace_region


def shift_or(m, dy, dx):
    out = np.zeros_like(m)
    out[max(0, dy):m.shape[0] + min(0, dy), max(0, dx):m.shape[1] + min(0, dx)] = \
        m[max(0, -dy):m.shape[0] + min(0, -dy), max(0, -dx):m.shape[1] + min(0, -dx)]
    return out


def dilate(m, n):
    for _ in range(n):
        m = m | shift_or(m, 1, 0) | shift_or(m, -1, 0) | shift_or(m, 0, 1) | shift_or(m, 0, -1)
    return m


def load(name):
    p = SKIN / f"{name}.png"
    if not p.exists():
        return None, None
    a = np.asarray(Image.open(p).convert("RGBA")).astype(int)
    return a[:, :, 3] > 140, a[:, :, :3]


def build(state, body_mask):
    hm, hrgb = load("head_base")
    el, elrgb = load(f"ear_left_{state}")
    er, errgb = load(f"ear_right_{state}")
    if hm is None:
        return None

    m = hm.copy()
    rgb = hrgb.copy()
    for em, ergb in ((el, elrgb), (er, errgb)):
        if em is not None:
            m = m | em
            rgb = np.where(em[:, :, None], ergb, rgb)

    px = rgb[m]
    uniq, cnt = np.unique(px, axis=0, return_counts=True)
    palette = [tuple(int(v) for v in uniq[i]) for i in np.argsort(-cnt)[:4]
               if cnt[i] / cnt.sum() >= 0.01]
    pal = np.array(palette)
    flat = rgb.reshape(-1, 3)
    nearest = ((flat[:, None, :] - pal[None, :, :]) ** 2).sum(axis=2).argmin(axis=1).reshape(rgb.shape[:2])

    areas = [int((m & (nearest == k)).sum()) for k in range(len(palette))]
    fill_idx = int(np.argmax(areas))               # 黑：面积最大
    ring_idx = int(np.argmin(areas)) if len(areas) > 1 else fill_idx

    body_d = dilate(body_mask, 6)                  # 身体范围外扩，确保交界处彻底不受影响

    shapes = []
    # 黑色实体：完整保留（和身体同色，接缝看不见）
    core = m & (nearest == fill_idx)
    if core.sum() >= 60:
        cs = trace_region(core)
        if cs:
            shapes.append({"contours": cs, "fill": "#%02X%02X%02X" % palette[fill_idx],
                           "stroke": "#%02X%02X%02X" % palette[fill_idx],
                           "strokeW": 0.0, "area": int(core.sum())})

    # 绿色轮廓：去掉落在身体范围内的部分（下巴下那道横线就没了）
    if ring_idx != fill_idx:
        ring = m & (nearest == ring_idx) & (~body_d)
        if ring.sum() >= 60:
            cs = trace_region(ring)
            if cs:
                shapes.append({"contours": cs, "fill": "#%02X%02X%02X" % palette[ring_idx],
                               "stroke": "#%02X%02X%02X" % palette[ring_idx],
                               "strokeW": 0.0, "area": int(ring.sum())})
                print(f"  {state}: ring kept {int(ring.sum())} px, removed {int((m & (nearest == ring_idx)).sum()) - int(ring.sum())} px inside body")
    return shapes


body_mask, _ = load("body_base")
data = json.loads(DST.read_text(encoding="utf-8"))
for state in ("alert", "fold"):
    sh = build(state, body_mask)
    if sh:
        data[f"head_all_{state}"] = sh
        print(f"head_all_{state}: {len(sh)} shapes")

DST.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
print("size:", round(DST.stat().st_size / 1024, 1), "KB")
