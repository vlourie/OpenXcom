# 648: пять слоёв Ламии. A - без чёрной подложки у шлемов, B - подложка остаётся, но с ровным краем. Плащ сзади - ткань по форме классики
from lib23 import *
import cv2
from scipy import ndimage as ndi
UI = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI"
LAM = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/Piratez/Resources/Armors/Lamias"
OA, OB = D / "b/hd/UI", D / "alt/hd/UI"
OA.mkdir(parents=True, exist_ok=True)
OB.mkdir(parents=True, exist_ok=True)
W, H = 1280, 800
load = lambda n: np.asarray(Image.open(UI / f"{n}.png").convert("RGBA")).astype(np.float32)


def poly(pts, r=.8, n=8, x0=180, y0=160, w=360, h=400):
    m = np.zeros((h * n, w * n), np.uint8)
    q = np.round((np.array(pts, float) - [x0, y0]) * n).astype(np.int32)
    cv2.fillPoly(m, [q], 255)
    m = np.where(cv2.GaussianBlur(m, (0, 0), r * n) > 127, 255, 0).astype(np.uint8)
    o = np.zeros((H, W), np.float32)
    o[y0:y0 + h, x0:x0 + w] = cv2.resize(m, (w, h), interpolation=cv2.INTER_AREA) / 255.
    return o


HELM = {
    "lamia__7__royal_armor": [(180, 560), (180, 160 + 121), (264, 276.2), (272.5, 275.4), (277.2, 270.6), (282.8, 267), (293.5, 264.4), (297.4, 263), (297.7, 247.4), (296.7, 237), (298, 231.2),
                              (301.7, 223.7), (309, 216.4), (317.3, 210.8), (322.8, 208.8), (327, 208.3), (331.7, 209), (335.2, 209.9), (343.4, 215), (350.4, 222), (355.1, 229.3), (357.1, 234), (357.2, 243),
                              (356.9, 254), (358, 263.2), (364, 264.4), (371.6, 267.7), (379.4, 272), (388, 276.2), (540, 281), (540, 560)],
    "lamia__14__helm_hopl": [(303.6, 184.9), (296.2, 190.8), (292.2, 199.9), (289.4, 206.9), (288.5, 217.4), (288.8, 230.3), (289.4, 241.7), (288, 253.1), (285.6, 262.6), (289.9, 261.6), (294.5, 261.2),
                             (294.9, 270.3), (295.7, 273.6), (299.1, 278.5), (302, 284.9), (306, 288.8), (310.6, 291.4), (334.7, 291.4), (339.4, 289), (343.4, 282.7), (347.2, 276.8), (354.1, 274.9),
                             (354.7, 263.1), (354, 247.4), (353, 238.9), (351.8, 232), (349.1, 224.3), (343.5, 217), (338, 212.4), (331.6, 209.1), (331.4, 202.2), (334.7, 197.2), (338.8, 185.5), (337.9, 184.9)],
    "lamia__14__hsuit_helm": [(288.2, 241.3), (288.8, 236.5), (291, 233.3), (294.4, 231.6), (298.2, 229), (300.4, 226), (306, 219.8), (313, 214.9), (319.9, 213.5), (328.3, 213.2), (336.7, 214.2),
                              (343.5, 217.7), (349.1, 221.9), (355, 229.8), (359.3, 230.3), (362.8, 232), (365.2, 235.9), (365.4, 239.8), (363.3, 244.3), (359.2, 247.3), (357.3, 253.2), (355.4, 259),
                              (355.4, 274.6), (349.2, 281.4), (340.9, 287.4), (331, 291.8), (315.6, 291.8), (307.4, 286.4), (302.3, 281.3), (294.7, 279.2), (292.7, 276), (293, 267.8), (295, 262), (295.2, 247.2), (291.3, 246.3), (288.7, 243.8)],
    "lamia__7__chainm": [(180, 560), (180, 160), (262, 160), (262, 273), (282.9, 273), (285.4, 269.2), (290.1, 266.8), (295.2, 266.9), (295.7, 253.4), (296.4, 242.2), (299.1, 233.2), (301.6, 230.4),
                         (303.6, 228), (305.2, 221.2), (310.7, 212.8), (317, 205), (322.4, 200.1), (327.6, 199.4), (332, 202), (333.2, 205.7), (331.5, 209.8), (330.8, 214), (338, 217.1), (343.6, 221.3),
                         (348.4, 227.5), (351.5, 235.1), (353, 243.5), (353.6, 256.3), (354.1, 267), (358.3, 267.1), (363, 269.8), (365.4, 273), (388, 273), (388, 160), (540, 160), (540, 560)],
}
SKIN = {"lamia__7__royal_armor": [[(226, 330), (276, 318), (276, 380), (226, 372)], [(366, 318), (418, 322), (418, 372), (366, 372)]]}


def back(n, a):
    """Чёрная подложка классики с ровным контуром: прямые отрезки по внешней границе нынешнего ореола."""
    m = (a > 100).astype(np.uint8)
    m = cv2.morphologyEx(m, cv2.MORPH_CLOSE, np.ones((9, 9), np.uint8))
    m[276:] = 0
    c = max(cv2.findContours(m, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)[0], key=cv2.contourArea)
    c = cv2.approxPolyDP(c, 2.6, True)[:, 0].astype(float) + .5
    return poly(c, 2.2)


def fringe(rgb, a, it=3):
    """Цвет каймы берём изнутри шлема: светлая и чёрная нитка вырезки уходит."""
    core = ndi.binary_erosion(a > .98, iterations=it)
    ind = ndi.distance_transform_edt(~core, return_distances=False, return_indices=True)
    near = (a > 0) & ~core
    o = rgb.copy()
    q = rgb[ind[0], ind[1]]
    o[near] = q[near] * .82 + rgb[near] * .0
    return o


for n, pts in HELM.items():
    s = load(n)
    p = poly(pts)
    top = np.zeros((H, W), bool)
    top[160:282, 264:388] = True
    al = s[..., 3] / 255
    aA = np.where(top, np.minimum(np.where(p > 0, np.maximum(al, (p > .5) * (al > .35)), 0), p), al * np.where(p > 0, 1, 0) if n == "lamia__7__chainm" else al)
    rgb = s[..., :3].copy()
    f = fringe(rgb, np.where(top, aA, 0), 2)
    lum = rgb.max(-1)
    grey = (np.abs(rgb[..., 0] - rgb[..., 2]) < 12) & (lum > 118) & (lum < 176) & (n != "lamia__7__chainm")
    edge = (aA > 0) & (ndi.distance_transform_edt(np.where(top, p, 1) > .5) < 2.2) & top & (np.mgrid[0:H, 0:W][0] < 276)
    rgb[edge] = f[edge]
    if n == "lamia__14__hsuit_helm":                                   # ухо телесного цвета под шлемом - в тон шлема
        Y, X = np.mgrid[0:H, 0:W]
        ear = (X > 336) & (X < 352) & (Y > 242) & (Y < 266) & (rgb[..., 0] > rgb[..., 1] * 1.08)
        ear = ndi.binary_dilation(ear, iterations=2) & (X > 336) & (X < 352) & (Y > 242) & (Y < 266)
        L = (rgb * [.3, .59, .11]).sum(-1)
        rgb[ear] = np.stack([L * .42, L * .62, L * .40], -1)[ear]
    for q in SKIN.get(n, []):                                          # куски руки в слое брони: пусть видна рука своего тела
        z = poly(q, 1) > .5
        sk = z & (rgb[..., 0] > rgb[..., 2] * 2.3) & (rgb[..., 0] > 70) & (rgb[..., 1] < rgb[..., 0] * .72)
        sk = ndi.binary_opening(sk, iterations=1)
        aA = aA * (1 - cv2.GaussianBlur(sk.astype(np.float32), (0, 0), .8))
    if n == "lamia__7__royal_armor":                                 # серые клочья подложки у наплечника и подола
        Y, X = np.mgrid[0:H, 0:W]
        fl = (np.abs(rgb[..., 0] - rgb[..., 2]) < 14) & (rgb.max(-1) > 120) & (rgb.max(-1) < 185) & (np.abs(rgb[..., 0] - rgb[..., 1]) < 9)
        fl = ndi.binary_dilation(ndi.binary_opening(fl & (((X < 268) & (Y < 300)) | (Y > 440)), iterations=1), iterations=2)
        aA = aA * (1 - cv2.GaussianBlur(fl.astype(np.float32), (0, 0), .7))
    outA = np.dstack([np.where((aA > 0)[..., None], rgb, 0), aA * 255])
    b = back(n, s[..., 3]) * np.where(np.where(top, p, 1) > .02, np.where(top & (p > 0) & (p < .98) & (al > .3), 1, 0), 1)
    aB = aA + b * (1 - aA)
    rB = np.where((aB > 0)[..., None], rgb * (aA / np.maximum(aB, 1e-3))[..., None] + np.array([4, 4, 6], np.float32) * (b * (1 - aA) / np.maximum(aB, 1e-3))[..., None], 0)
    outB = np.dstack([rB, aB * 255])
    im(outA).save(OA / f"{n}.png")
    im(outB).save(OB / f"{n}.png")

# --- плащ сзади
c = Image.open(LAM / "Hoplite/Hopl_Cloak_Back.png")
m = (np.asarray(c.convert("P") if c.mode != "P" else c) > 0).astype(np.uint8)
m = np.kron(ndi.binary_fill_holes(ndi.binary_opening(m, iterations=2)), np.ones((4, 4))).astype(np.uint8)
k = max(cv2.findContours(m, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)[0], key=cv2.contourArea)
k = cv2.approxPolyDP(k, 7, True)[:, 0].astype(float) + .5
print("контур плаща", k.round().astype(int).tolist())
a = poly(k, 3.2)
ys, xs = np.nonzero(a > .5)
Y, X = np.mgrid[0:H, 0:W].astype(np.float32)
cx, y0, y1 = (xs.min() + xs.max()) / 2, ys.min(), ys.max()
t = np.clip((Y - y0) / (y1 - y0), 0, 1)
u = (X - cx) / (70 + 42 * t)                                            # складки расходятся книзу
rng = np.random.default_rng(648)
n1 = ndi.gaussian_filter1d(rng.standard_normal(1200), 26)
n2 = ndi.gaussian_filter1d(rng.standard_normal(1200), 11)
uu = np.clip((u + 1.6) / 3.2 * 1199, 0, 1199)
fold = np.interp(uu, np.arange(1200), n1 / n1.std()) * .7 + np.interp(uu, np.arange(1200), n2 / n2.std()) * .45 * t
base = np.array([92, 34, 36], np.float32)
sh = np.clip(.62 + .22 * fold + .16 * t, .22, 1.25)
weave = ndi.gaussian_filter(rng.standard_normal((H, W)), .7)
rgb = base * (sh + .035 * weave / weave.std())[..., None]
d = ndi.distance_transform_edt(a > .5)
side = (Y > y0 + 26)
trim = np.clip(1.2 - np.abs(d - 4.2) / 3.0, 0, 1) * side
gold = np.array([176, 128, 62], np.float32) * (.62 + .3 * np.clip(sh, .3, 1.2) + .12 * np.sin((X + Y) * .9))[..., None]
rgb = rgb * (1 - trim[..., None]) + gold * trim[..., None]
rgb = rgb * np.clip(.55 + d / 5, 0, 1)[..., None]
im(np.dstack([np.where((a > 0)[..., None], rgb, 0), a * 255])).save(OA / "lamia__1__hopl_cape_back.png")

# --- просмотр: слои на синем, прежнее | A | B; затем боец в бронзе
N = list(HELM)
Z = 4
S = Image.new("RGB", (4 * 124 * Z, 3 * 124 * Z // 1), (58, 66, 84))
for i, n in enumerate(N):
    for r, dd in enumerate((UI, OA, OB)):
        q = Image.open(dd / f"{n}.png").convert("RGBA").crop((264, 176, 388, 300)).resize((124 * Z, 124 * Z), Image.LANCZOS)
        S.paste(q, (i * 124 * Z, r * 124 * Z), q)
S.save(D / "lam3.png")
q = Image.open(OA / "lamia__1__hopl_cape_back.png").crop((200, 250, 450, 520))
S = Image.new("RGB", (500, 540), (58, 66, 84))
q = q.resize((500, 540), Image.LANCZOS)
S.paste(q, (0, 0), q)
S.save(D / "lam3c.png")
