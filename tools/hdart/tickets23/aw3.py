# 651: юбка целиком по контуру оригинала на подчищенном фоне; футболка и воротник - по бурым пятнам
from lib23 import *
import cv2
from scipy import ndimage as ndi
UI = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI"
src = Image.open(UI / "MISSION_KILLS_5.png")
h = np.asarray(src.convert("RGB")).astype(np.float32)
o = np.asarray(Image.open(D / "up_out/mk5_esr.png").convert("RGB")).astype(np.float32)
W709 = np.array([.299, .587, .114], np.float32)
lum = lambda a: (a * W709).sum(-1)
sm = lambda a, s: cv2.GaussianBlur(a.astype(np.float32), (0, 0), s)
H, W = h.shape[:2]
Lh, Lo = lum(h), lum(o)
Y, X = np.mgrid[0:H, 0:W].astype(np.float32)
bx = (820, 90, 1250, 520)
K = 650 / 430


def poly(pts):                                   # точки в координатах просмотра aw2.png (левая панель)
    m = np.zeros((H, W), np.uint8)
    cv2.fillPoly(m, [np.round(np.array([(820 + x / K, 90 + y / K) for x, y in pts])).astype(np.int32)], 1)
    return m > 0


skirt = poly([(215, 345), (150, 360), (85, 385), (52, 425), (52, 520), (80, 590), (128, 602), (200, 520), (240, 440), (262, 380), (300, 330), (345, 325), (385, 312),
              (430, 352), (500, 345), (560, 375), (612, 420), (612, 510), (590, 572), (520, 598), (440, 596), (400, 560), (376, 520), (350, 440), (330, 400), (250, 400)])
boot = poly([(236, 374), (318, 418), (322, 440), (276, 478), (232, 556), (172, 636), (118, 632), (126, 586), (192, 500), (222, 440)])
chest = poly([(236, 140), (300, 150), (345, 140), (395, 160), (400, 350), (345, 345), (300, 318), (235, 345), (225, 300), (240, 230)])
hands = poly([(240, 318), (300, 312), (335, 330), (350, 370), (300, 372), (250, 372)])

skin = (h[..., 0] > 82) & (h[..., 0] > h[..., 2] * 1.24) & (X > 860) & (X < 1200) & (Y > 90) & (Y < 505)
skin = ndi.binary_opening(skin, iterations=1)
s_, k = ndi.label(skin)
ss = ndi.sum(skin, s_, range(1, k + 1))
skin = ndi.binary_dilation(ndi.binary_closing(np.isin(s_, 1 + np.flatnonzero(ss > 250)), iterations=3), iterations=1)
sock = ndi.binary_opening((Lh > 105) & (np.abs(h[..., 0] - h[..., 2]) < 45), iterations=2) & (poly([(225, 360), (350, 325), (350, 450), (250, 440)]) | poly([(220, 500), (345, 500), (345, 580), (230, 580)]))
leg = poly([(262, 352), (296, 330), (330, 334), (347, 352), (346, 398), (322, 440), (250, 384)]) | poly([(236, 478), (300, 446), (340, 462), (384, 512), (380, 545), (240, 548), (222, 506)])
keep = skin | boot | leg | ndi.binary_dilation(sock, iterations=3)
gap = poly([(228, 338), (262, 338), (262, 362), (248, 384), (226, 392)])

# --- юбка
reg = skirt & ~keep
known = ~ndi.binary_dilation(skirt, iterations=4) & ~keep & (Y < 505)
w = sm(known, 16) + 1e-4
bg = np.dstack([sm(h[..., q] * known, 16) / w for q in range(3)])
rng = np.random.default_rng(651)
grain = ndi.gaussian_filter(rng.standard_normal((H, W)), 1.1)
bg = bg + (grain / grain.std() * 2.2)[..., None]
ang, rad = np.arctan2(Y - 296, X - 1012), np.hypot(Y - 296, X - 1012)
b1 = ndi.gaussian_filter1d(rng.standard_normal(4096), 7, mode="wrap")
b2 = ndi.gaussian_filter1d(rng.standard_normal(4096), 22, mode="wrap")
u = ((ang / (2 * np.pi)) % 1) * 4096 + 9 * np.sin(rad / 23) + 5 * np.sin(rad / 9 + ang * 5)
f = np.interp(u % 4096, np.arange(4096), b1 / b1.std() * .45 + b2 / b2.std() * .55)
f = f + .35 * ndi.gaussian_filter(rng.standard_normal((H, W)), 2.2) * 6
tulle_L = 9 + 6.5 * np.clip(f, -1.1, 2.0) * np.clip((rad - 20) / 60, .2, 1)
rimlight = np.clip((sm(Lo, 3) - 14) / 40, 0, 1) * 12                                  # у края ткань просвечивает
tulle = np.dstack([(tulle_L + rimlight) * .82, (tulle_L + rimlight) * .97, (tulle_L + rimlight) * 1.22])
inn = ndi.distance_transform_edt(skirt)
ruff = ndi.gaussian_filter(rng.standard_normal((H, W)), 4)
a = np.clip((56 - sm(Lo, .8)) / 32, 0, 1) * np.clip((inn - 5 + 4 * ruff / ruff.std()) / 12, 0, 1)                                              # ткань там, где в оригинале чёрное
snow = np.clip((Lo - 118) / 60, 0, 1) * (ndi.maximum_filter(Lo, 9) > 130)
S1 = bg * (1 - a[..., None]) + tulle * a[..., None]
S1 = S1 * (1 - snow[..., None]) + np.array([206, 216, 226], np.float32) * snow[..., None]
m = np.clip(sm(reg, 1.6) * 1.5 - .3, 0, 1) * np.clip(1.2 - sm(keep, .9) * 1.7, 0, 1)
new_ = h * (1 - m[..., None]) + S1 * m[..., None]

# --- футболка и воротник: бурые плоские пятна
rb = h[..., 0] / (h[..., 2] + 1)
v = np.sqrt(np.maximum(sm(Lh ** 2, 1.6) - sm(Lh, 1.6) ** 2, 0))
bad = chest & (rb > .86) & (rb < 1.36) & (Lh > 24) & (Lh < 92) & (v < 12) & ~skin
bad = ndi.binary_opening(bad, iterations=1)
neck = poly([(284, 150), (344, 150), (346, 200), (338, 226), (300, 232), (284, 222), (278, 190)])
skin |= neck & (h[..., 0] > h[..., 2] * 1.15) & (h[..., 0] > 70)
inner = poly([(256, 166), (276, 158), (284, 226), (338, 230), (344, 156), (372, 166), (384, 210), (372, 246), (352, 262), (352, 340), (322, 322), (296, 316), (258, 322), (236, 338), (234, 300), (252, 262), (254, 214)])
c2 = ndi.binary_closing(np.pad(bad, 20), structure=np.ones((3, 3)), iterations=5)[20:-20, 20:-20]
c2 = (ndi.binary_dilation(c2, structure=np.ones((3, 3)), iterations=3) | inner) & (chest | inner) & ~skin & ~skirt & ~leg
c2 |= gap & ~skin & ~leg & ~boot & (rb > .8)
m2 = np.clip(sm(c2, 1.4) * 1.5 - .25, 0, 1) * np.clip(1.2 - sm(skin, .9) * 1.7, 0, 1)
fold = ndi.gaussian_filter(rng.standard_normal((H, W)), (9, 3))
Lt = np.minimum(Lo, 70) * .55 + 9 + 2.6 * fold / fold.std() * np.clip((45 - Lo) / 30, .2, 1)
tee = np.dstack([Lt * .84, Lt * .98, Lt * 1.2])
new_ = new_ * (1 - m2[..., None]) + tee * m2[..., None]
rgb = Image.fromarray(np.clip(np.round(new_), 0, 255).astype(np.uint8), "RGB")
rgb.save(D / "mk5_rgb.png")
S = Image.new("RGB", (3 * 660, 660))
q = Image.fromarray(np.dstack([m * 255, m2 * 255, keep * 120]).astype(np.uint8), "RGB")
for i, p in enumerate((src.convert("RGB"), rgb, q)):
    S.paste(p.crop(bx).resize((650, 650), Image.LANCZOS), (i * 660, 0))
S.save(D / "aw3.png")
print("юбка", int(reg.sum()), "верх", int(c2.sum()))
