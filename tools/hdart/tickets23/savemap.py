#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Декодер сейва боя -> тайлы и рендер окрестности: оригинал / HD (k)."""
import base64
import os
import re
import struct
import sys

ROOT = r"E:\OpenXCom"
os.chdir(ROOT)
sys.path.insert(0, os.path.join(ROOT, "tools", "hdart"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from PIL import Image  # noqa: E402
import map_mockup as mm  # noqa: E402
import pck_census as pc  # noqa: E402

HD = os.path.join(mm.INSTALL, "user", "mods", "hd", "hd", "TERRAIN")


def load(path):
    txt = open(path, encoding="utf-8", errors="replace").read()
    m = re.search(r"^  width: (\d+)\n  length: (\d+)\n  height: (\d+)", txt, re.M)
    W, L, H = map(int, m.groups())
    i = txt.index("  mapdatasets:\n")
    sets = []
    for line in txt[i:].split("\n")[1:]:
        if line.startswith("    - "):
            sets.append(line[6:].strip())
        else:
            break
    b = re.search(r"^  binTiles: (\S+)", txt, re.M).group(1)
    data = base64.b64decode(b)
    tiles = {}
    n = len(data) // 23
    for k in range(n):
        rec = data[k * 23:(k + 1) * 23]
        idx = struct.unpack("<I", rec[0:4])[0]
        ids = struct.unpack("<4h", rec[4:12])
        sids = struct.unpack("<4h", rec[12:20])
        z = idx // (W * L)
        y = (idx % (W * L)) // W
        x = idx % W
        tiles[(x, y, z)] = list(zip(sids, ids))
    return W, L, H, sets, tiles, txt


def render(world, sets, tiles, cx, cy, rad, k, source, z0=0, zmax=8, mark=None):
    """Рендер клеток |x-cx|,|y-cy|<=rad. source None -> оригинал nearest xk."""
    span = rad * 2 + 1
    w = span * 32 + 64
    h = span * 16 + 9 * 24 + 80
    ox = span * 16
    oy = 9 * 24 + 8
    im = Image.new("RGBA", (w * k, h * k), (38, 38, 42, 255))
    for z in range(z0, zmax + 1):
        for y in range(cy - rad, cy + rad + 1):
            for x in range(cx - rad, cx + rad + 1):
                t = tiles.get((x, y, z))
                if not t:
                    continue
                for part in range(4):
                    sid, mid = t[part]
                    if sid < 0 or mid < 0 or sid >= len(sets):
                        continue
                    s = sets[sid]
                    recs = world.records(s)
                    if mid >= len(recs):
                        continue
                    r = recs[mid]
                    spr = world.sprite(s, r["frame"], source)
                    if spr is None:
                        spr = world.sprite(s, r["frame"], None)
                        if spr is None:
                            continue
                        spr = spr.resize((spr.width * k, spr.height * k), Image.NEAREST)
                    elif spr.width != 32 * k:
                        spr = spr.resize((32 * k, 40 * k), Image.LANCZOS)
                    lx, ly = x - (cx - rad), y - (cy - rad)
                    px = ox + (lx - ly) * 16
                    py = oy + (lx + ly) * 8 - z * 24 - r["p_level"]
                    im.alpha_composite(spr, (px * k, py * k))
    return im


def listing(world, sets, tiles, box):
    """Сколько клеток каждого (набор, кадр) в прямоугольнике box=(x0,y0,x1,y1)."""
    cnt = {}
    for (x, y, z), t in tiles.items():
        if not (box[0] <= x <= box[2] and box[1] <= y <= box[3]):
            continue
        for part in range(4):
            sid, mid = t[part]
            if sid < 0 or mid < 0 or sid >= len(sets):
                continue
            s = sets[sid]
            recs = world.records(s)
            if mid >= len(recs):
                continue
            key = (s.upper(), recs[mid]["frame"], part, mid)
            cnt.setdefault(key, []).append((x, y, z))
    return cnt
