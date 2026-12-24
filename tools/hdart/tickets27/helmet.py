# -*- coding: utf-8 -*-
# Тикет 658: шлем и гарнитура после перерисовки оливковые, в оригинале серо-синие, как комбинезон.
# Там же подчищаются кисти: по внешнему краю в файле пака остались квадраты x4 (R-121) - они срезаются ровной кривой.
# Малонасыщенные точки головы получают оттенок комбинезона из файла пака, светлота остаётся своя; кожа не меняется.
#   python tools/hdart/tickets27/helmet.py head_s100_0 head_s92_0      -> art/tickets27/new_<метка>_t.png
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

W = Path(__file__).resolve().parents[3] / "art/tickets27"
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fix27 import PIL as BASE  # noqa: E402

BG = np.array([26, 11, 34], np.float32)
# внешний край кистей: всё, что дальше от фигуры, чем эта линия, - фон
CUTS = ([(870, 366), (889, 366), (886.5, 378), (884.4, 390), (883.6, 400), (884.6, 411), (888, 421), (893, 430), (870, 440)],
        [(1110, 366), (1088, 366), (1090.5, 377), (1092, 388), (1092.4, 400), (1091.6, 411), (1088.4, 421), (1084, 430), (1110, 440)])


def cut(im):
    """Маска среза считается в 8 раз крупнее, поэтому край ровный и сглаженный."""
    for pts in CUTS:
        x0, y0 = 860 if pts[0][0] < 990 else 1080, 360
        m = Image.new("L", (40 * 8, 90 * 8))
        ImageDraw.Draw(m).polygon([((x - x0) * 8, (y - y0) * 8) for x, y in pts], fill=255)
        m = np.asarray(m.resize((40, 90), Image.BOX)).astype(np.float32)[..., None] / 255
        c = im[y0:y0 + 90, x0:x0 + 40]
        im[y0:y0 + 90, x0:x0 + 40] = c * (1 - m) + BG * m


BOX = (910, 180, 1070, 310)
SUIT = (930, 300, 975, 350)      # серая ткань груди в файле пака

h = np.asarray(Image.open(BASE).convert("RGB")).astype(np.float32)
s = h[SUIT[1]:SUIT[3], SUIT[0]:SUIT[2]].reshape(-1, 3)
s = s[s.mean(1) > 45]
tone = s.mean(0) / s.mean()
print("оттенок ткани", tone.round(3), "точек", len(s))
for tag in sys.argv[1:]:
    im = np.asarray(Image.open(W / f"new_{tag}.png").convert("RGB")).astype(np.float32)
    c = im[BOX[1]:BOX[3], BOX[0]:BOX[2]]
    old = h[BOX[1]:BOX[3], BOX[0]:BOX[2]]
    mx, mn = c.max(2), c.min(2)
    sat = (mx - mn) / np.maximum(mx, 1)
    # тёплая кожа и синие стёкла не трогаются: вес 1 до насыщенности .22, 0 после .36
    w = np.clip((.36 - sat) / .14, 0, 1) * (np.abs(c - old).max(2) > 3) * (c[..., 2] <= c[..., 0] * 1.05)
    y = c @ np.array([.299, .587, .114], np.float32)
    t = tone / (tone @ np.array([.299, .587, .114], np.float32))
    n = y[..., None] * t
    im[BOX[1]:BOX[3], BOX[0]:BOX[2]] = c * (1 - w[..., None]) + n * w[..., None]
    cut(im)
    Image.fromarray(np.clip(im + .5, 0, 255).astype(np.uint8)).save(W / f"new_{tag}_t.png")
    print(tag, f"перекрашено {(w > .5).sum()} точек")
