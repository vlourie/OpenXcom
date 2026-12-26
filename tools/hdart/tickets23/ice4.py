# 653: глыба и трещина одним куском из 2x2 клеток - грани с увеличенной классики, снег - пол POLAR:32, без швов
from scn import *
from scipy import ndimage as ndi
import cv2
from ice1 import GR

UP = D / "up_out"
W709 = np.array([.299, .587, .114], np.float32)
CW, CH = 256, 224
# контур льда в клетках классики (композит 64x56): прямые отрезки
POLY = {
    "glob": [(23.6, 12.2), (28.2, 11.3), (30.5, 10.8), (33.4, 11.2), (34.6, 13.4), (36.2, 15.6), (39.5, 15.9), (43.0, 17.0), (46.8, 18.6), (50.6, 21.6),
             (50.4, 23.8), (48.4, 26.2), (45.8, 28.6), (43.4, 31.0), (41.4, 34.2), (39.6, 37.4), (38.2, 40.6), (36.4, 44.2), (33.4, 45.9), (29.4, 45.6), (26.0, 44.6),
             (22.6, 42.2), (17.0, 40.6), (11.6, 38.6), (10.2, 35.6), (11.4, 32.0), (13.6, 28.0), (16.4, 23.6), (18.8, 19.4), (21.2, 15.4)],
    "crack": [(8.4, 22.6), (10.2, 19.6), (11.8, 18.2), (13.6, 19.0), (17.0, 20.6), (20.6, 22.2), (25.6, 23.8), (28.4, 25.2), (32.0, 26.0), (37.0, 28.2), (43.0, 31.2),
              (48.0, 34.2), (52.4, 37.2), (55.6, 40.2), (55.0, 41.9), (51.2, 42.9), (46.0, 42.8), (40.0, 41.6), (35.0, 39.6), (30.0, 36.8), (26.4, 33.8), (22.6, 31.0), (19.0, 28.6), (15.0, 26.8), (11.0, 25.2)],
}
SHADOW = {                                                       # тень на снегу: (центр, полуоси, угол, сила)
    "glob": [((41.5, 40.0), (7.6, 4.4), -8, .42), ((33.0, 45.4), (6.5, 1.6), 6, .22)],
    "crack": [((28.5, 38.6), (6.4, 3.4), 6, .36), ((41.0, 42.6), (14.0, 2.0), 12, .26)],
}


def poly_mask(pts, n=8, r=1.0):
    m = np.zeros((CH * n, CW * n), np.uint8)
    cv2.fillPoly(m, [np.round(np.array(pts, float) * 4 * n).astype(np.int32)], 255)
    m = np.where(cv2.GaussianBlur(m, (0, 0), r * n) > 127, 255, 0).astype(np.uint8)
    return cv2.resize(m, (CW, CH), interpolation=cv2.INTER_AREA).astype(np.float32) / 255


def floor_canvas():
    """HD-пол POLAR:32 на четырёх клетках композита (тот же рисунок, что у соседних клеток карты)."""
    f = im(hd("POLAR", 32))
    o = Image.new("RGBA", (CW, CH), (0, 0, 0, 0))
    for cy in range(2):
        for cx in range(2):
            o.alpha_composite(f, ((16 + (cx - cy) * 16) * 4, (cx + cy) * 8 * 4))
    return np.asarray(o).astype(np.float32)


def noise(seed, sx, sy, ang):
    r = np.random.default_rng(seed).standard_normal((420, 420))
    r = ndi.gaussian_filter(r, (sy, sx))
    r = ndi.rotate(r, ang, reshape=False, order=1, mode="wrap")
    c = r[90:90 + CH, 80:80 + CW]
    return (c / c.std()).astype(np.float32)


def build(g, tag="esr"):
    up = np.asarray(Image.open(UP / f"polar_{g}_{tag}.png").convert("RGB")).astype(np.float32)[32:-32, 32:-32]
    ani = np.asarray(Image.open(UP / f"polar_{g}_ani.png").convert("RGB")).astype(np.float32)[32:-32, 32:-32]
    src = up * .65 + ani * .35
    m = poly_mask(POLY[g])
    fl = floor_canvas()
    L = (src * W709).sum(-1) / 255
    # --- лёд: белые грани чуть холоднее кремового снега, на них слабый рисунок скола
    face = np.clip((L - .80) / .18, 0, 1)
    ang = -10 if g == "glob" else -24
    n1, n2 = noise(653, 14, 1.6, ang), noise(12, 5, 5, 0)
    cool = np.array([226, 233, 246], np.float32)
    ice = src * (1 - face[..., None]) + (cool * (1 + .028 * n1 + .016 * n2)[..., None]) * face[..., None]
    ice = ice * (1 + .03 * n1 * (1 - face))[..., None]
    # свет: верх грани светлее, к низу чуть темнее; кромка со светлой ниткой сверху-слева и тёмной справа-снизу
    d = ndi.distance_transform_edt(m > .5)
    gy, gx = np.gradient(cv2.GaussianBlur(m, (0, 0), 1.6))
    rim = np.clip((gx * .6 + gy * .8) * 5, -1, 1) * np.exp(-d / 2.2)
    yy = (np.arange(CH)[:, None] / CH)
    ice = ice * (1.03 - .10 * np.clip((yy - .25) / .6, 0, 1))[..., None]
    ice = ice + (rim * 26)[..., None] * np.array([1, 1, .95])
    edge = np.exp(-d / 1.1) * (rim <= .05)
    ice = ice * (1 - .22 * edge)[..., None]
    # --- снег с тенью
    Y, X = np.mgrid[0:CH, 0:CW].astype(np.float32)
    sh = np.zeros((CH, CW), np.float32)
    for (cx, cy), (rx, ry), a, k in SHADOW[g]:
        t = np.deg2rad(a)
        u = ((X / 4 - cx) * np.cos(t) + (Y / 4 - cy) * np.sin(t)) / rx
        v = (-(X / 4 - cx) * np.sin(t) + (Y / 4 - cy) * np.cos(t)) / ry
        sh = np.maximum(sh, k * np.clip((1.12 - np.hypot(u, v)) / .3, 0, 1))
    tint = np.array([132, 134, 176], np.float32)
    snow = fl[..., :3] * (1 - sh[..., None]) + (fl[..., :3] / 255 * tint) * sh[..., None]
    # подножие: лёд уходит в снег неровной мягкой линией (только снизу)
    low = np.clip((Y / 4 - (33 if g == "glob" else 99)) / 4, 0, 1) * np.clip((36 - X / 4) / 6, 0, 1)
    m2 = m * (1 - low * np.clip((6.0 - d + 2.6 * n2) / 4.0, 0, 1) * .92)
    rgb = snow * (1 - m2[..., None]) + ice * m2[..., None]
    al = np.maximum(fl[..., 3] / 255, m)
    rgb = np.where((al > 0)[..., None], np.where((fl[..., 3] > 8)[..., None], rgb, ice), 0)
    return np.dstack([rgb, al * 255])


def split(g, comp):
    """Кадр берёт из общей картинки всё, что в его силуэте классики с запасом 3 px: перекрытия одинаковы - шва нет."""
    fl = hd("POLAR", 32)[..., 3] > 8
    for (cx, cy), f in GR[g].items():
        x, y = (16 + (cx - cy) * 16) * 4, (cx + cy) * 8 * 4
        c = np.zeros((160, 128, 4), np.float32)
        part = comp[y:y + 160, x:x + 128]
        c[:part.shape[0], :part.shape[1]] = part
        op = np.kron(cl("POLAR", f)[..., 3] > 0, np.ones((4, 4), bool))
        reg = ndi.binary_dilation(op, structure=np.ones((3, 3)), iterations=9) | fl
        c[..., 3] *= reg
        put("POLAR", f, c)


if __name__ == "__main__":
    S = Image.new("RGB", (4 * 530, 460), (60, 60, 70))
    for i, g in enumerate(("crack", "glob")):
        c = build(g)
        split(g, c)
        a = im(c).resize((512, 448), Image.NEAREST)
        S.paste(a, (i * 1060, 4), a)
        o = Image.new("RGBA", (CW, CH), (0, 0, 0, 0))
        for (cx, cy), f in sorted(GR[g].items(), key=lambda t: (t[0][1], t[0][0])):
            o.alpha_composite(im(new("POLAR", f)), ((16 + (cx - cy) * 16) * 4, (cx + cy) * 32))
        a = o.resize((512, 448), Image.NEAREST)
        S.paste(a, (i * 1060 + 530, 4), a)
        dif = np.abs(np.asarray(o).astype(int)[..., :3] - np.clip(np.round(c[..., :3]), 0, 255)) * (c[..., 3:] > 250)
        print(g, "расхождение сборки из кадров с целым, макс", dif.max())
    S.save(D / "ice4.png")
    ims = crop_same(scene(S653, 45, 5, 5, 4, zmax=1, only=(40, 0, 49, 9)))
    for t, i in zip(("c", "hd", "new"), ims):
        i.save(D / f"s653_{t}.png")
