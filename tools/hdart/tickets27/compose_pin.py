# -*- coding: utf-8 -*-
# Тикет 657: сборка варианта из слоёв fix27.py и подгонка тона новой кожи к коже той же девушки на той же картинке.
#   python tools/hdart/tickets27/compose_pin.py out=pinA arm=arm_s100_2 hand=hand_s100_1
#   python tools/hdart/tickets27/compose_pin.py out=pinB arm=armb_s100_0 hand=handb_s100_0 face1=face1_s85_0 face2=face2_s85_0
# Слой = файл raw_<метка>.png, вклеивается по маске задания (finish). Кожа: в Lab сдвиг a, b и разброса к образцу, светлота - наполовину.
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fix27  # noqa: E402

W = fix27.W
# образец кожи: окно на нынешней картинке (та же девушка, вне масок)
TONE = {"arm": (622, 176, 668, 206), "armb": (622, 176, 668, 206), "hand": (925, 262, 975, 285), "handb": (925, 262, 975, 285), "face1": None, "face2": None, "face3": None}      # None - прежняя кожа под самой маской


def skin(c):
    """Вес кожи: тёплый тон, не тень и не чёрная кожа перчатки."""
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    s = (r - b) / np.maximum(r, 1)
    return np.clip((s - .10) / .08, 0, 1) * np.clip((r - 45) / 30, 0, 1) * (r >= g) * (g >= b * .98)


def lab(c):
    return cv2.cvtColor((np.clip(c, 0, 255) / 255).astype(np.float32), cv2.COLOR_RGB2LAB)


def layer(im, name, tag, tone):
    j = fix27.JOBS[name]
    x0, y0, x1, y1 = box = j["box"]
    m = np.clip(sum(fix27.poly(p, box, 1) for p in j["mask"]), 0, 1)
    m = np.clip(cv2.GaussianBlur(m, (0, 0), 1.4) * 1.15 - .05, 0, 1)[..., None]
    f = np.asarray(Image.open(W / f"raw_{tag}.png").convert("RGB").resize((x1 - x0, y1 - y0), Image.LANCZOS)).astype(np.float32)
    if name in tone:
        if tone[name]:
            a, b, c, d = tone[name]
            ref = im[b:d, a:c]
            rw = skin(ref) > .5
        else:
            ref = im[y0:y1, x0:x1]
            rw = skin(ref) * m[..., 0] > .5
        fw = skin(f) * m[..., 0]
        R, L = lab(ref)[rw], lab(f)
        F = L[fw > .5]
        print(name, "образец Lab", np.median(R, 0).round(1), "точек", len(R), "| новое", np.median(F, 0).round(1), "точек", len(F))
        if not tone[name]:                                                     # лицо: и светлота прежняя
            L[..., 0] = np.clip(L[..., 0] + (np.median(R[:, 0]) - np.median(F[:, 0])) * fw, 0, 100)
        elif name.endswith("b"):                                               # вариант Б: светлота наполовину к образцу
            L[..., 0] = np.clip(L[..., 0] + (np.median(R[:, 0]) - np.median(F[:, 0])) * .5 * fw, 0, 100)
        for ch in (1, 2):
            k = min(1., (R[:, ch].std() + 1.5) / (F[:, ch].std() + 1e-3))
            t = (L[..., ch] - np.median(F[:, ch])) * k + np.median(R[:, ch])
            L[..., ch] = L[..., ch] * (1 - fw) + t * fw
        f = cv2.cvtColor(L.astype(np.float32), cv2.COLOR_LAB2RGB) * 255
    im[y0:y1, x0:x1] = im[y0:y1, x0:x1] * (1 - m) + f * m


if __name__ == "__main__":
    a = dict(s.split("=", 1) for s in sys.argv[1:])
    out = a.pop("out")
    base = fix27.JOBS[next(iter(a))]["base"]
    assert all(fix27.JOBS[n]["base"] == base for n in a), "слои от разных основ"
    im = np.asarray(Image.open(base).convert("RGB")).astype(np.float32).copy()
    for n, tag in a.items():
        layer(im, n, tag, TONE)
    Image.fromarray(np.clip(im + .5, 0, 255).astype(np.uint8)).save(W / f"new_{out}.png")
    print("готово", out)
