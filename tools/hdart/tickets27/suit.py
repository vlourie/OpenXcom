# -*- coding: utf-8 -*-
# Тикет 658, вариант Б: комбинезон после перерисовки оливковый и светлее оригинала. Ткань получает оттенок и среднюю
# светлоту комбинезона из оригинала 320x200, складки и кожа остаются свои; фон - ровный, как в файле пака.
#   python tools/hdart/tickets27/suit.py body_s100_0 body_s100_2      -> art/tickets27/new_<метка>_t.png
import sys
from pathlib import Path

import cv2
import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
W = ROOT / "art/tickets27"
ORIG = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/Piratez/Resources/Pedia/UPed_Govt_Pilot.gif"
LUM = np.array([.299, .587, .114], np.float32)
BOX = (840, 170, 1150, 620)
SUIT = (900, 275, 1090, 555)          # комбинезон без головы и ботинок

x0, y0, x1, y1 = BOX
o = np.asarray(Image.open(ORIG).convert("RGB").resize((1280, 800), Image.NEAREST)).astype(np.float32)
s = o[SUIT[1]:SUIT[3], SUIT[0]:SUIT[2]].reshape(-1, 3)
s = s[(s.max(1) - s.min(1) < .30 * s.max(1)) & (s.mean(1) > 30)]
tone, base = s.mean(0) / (s.mean(0) @ LUM), np.median(s @ LUM)
print("оригинал: оттенок", (s.mean(0) / s.mean()).round(3), "светлота", round(float(base), 1), "точек", len(s))
for tag in sys.argv[1:]:
    im = np.asarray(Image.open(W / f"new_{tag}.png").convert("RGB")).astype(np.float32)
    c = im[y0:y1, x0:x1]
    mx, mn = c.max(2), c.min(2)
    sat = (mx - mn) / np.maximum(mx, 1)
    w = np.clip((.36 - sat) / .12, 0, 1) * (c[..., 2] <= c[..., 0] * 1.10)
    w = cv2.GaussianBlur(w.astype(np.float32), (0, 0), .7)
    y = c @ LUM
    a, b, d, e = SUIT[0] - x0, SUIT[1] - y0, SUIT[2] - x0, SUIT[3] - y0
    now = np.median(y[b:e, a:d][w[b:e, a:d] > .5])
    # шлем (верх) и ботинки (низ) сохраняют светлоту, переход плавный
    row = np.arange(y0, y1, dtype=np.float32)
    k = 1 + (min(1., (base * 1.12) / now) - 1) * np.clip((row - 262) / 14, 0, 1) * np.clip((560 - row) / 14, 0, 1)
    n = (y * k[:, None])[..., None] * tone
    im[y0:y1, x0:x1] = c * (1 - w[..., None]) + n * w[..., None]
    Image.fromarray(np.clip(im + .5, 0, 255).astype(np.uint8)).save(W / f"new_{tag}_t.png")
    print(tag, "светлота была", round(float(now), 1), "множитель", round(float(k.min()), 3), "точек", int((w > .5).sum()))
