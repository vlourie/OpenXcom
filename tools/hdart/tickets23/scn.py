# Сцены из сейвов тикетов с подменой кадров черновиком: классика / сейчас / новое
import os, sys
from lib23 import *
import savemap as sm
HDS = str(HD)


class W2(mm.World):
    """Те же кадры, но если в черновике есть новый - берётся он."""
    def sprite(self, s, f, source):
        if source == "NEW":
            p = NEW / f"{s}.PCK/{f}.png"
            if p.exists():
                return Image.open(p).convert("RGBA")
            source = HDS
        return super().sprite(s, f, source)


def scene(sav, cx, cy, rad, k, zmax=8, z0=0, only=None):
    W, L, H, sets, tiles, txt = sm.load(sav)
    if only:
        x0, y0, x1, y1 = only
        tiles = {q: v for q, v in tiles.items() if x0 <= q[0] <= x1 and y0 <= q[1] <= y1}
    w = W2()
    return [sm.render(w, sets, tiles, cx, cy, rad, k, src, z0=z0, zmax=zmax) for src in (None, HDS, "NEW")]


def crop_same(ims, pad=8):
    m = None
    for im_ in ims:
        a = np.asarray(im_.convert("RGB")).astype(int)
        q = np.abs(a - np.array([38, 38, 42])).sum(2) > 6
        m = q if m is None else (m | q)
    ys, xs = np.nonzero(m)
    bb = (max(0, xs.min() - pad), max(0, ys.min() - pad), xs.max() + pad, ys.max() + pad)
    return [i.crop(bb).convert("RGB") for i in ims]


T = ROOT / "census/tickets"
S649 = str(T / "XP-000649/files/03__autobattle_.asav")
S652 = str(T / "XP-000652/files/03__autobattle_.asav")
S653 = str(T / "XP-000653/files/02__autobattle_.asav")
