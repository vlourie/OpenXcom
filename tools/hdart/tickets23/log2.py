# 649: пень без бежевого кольца, бревна MOUNT:48/49 на семью с цветом классики, коряги 51/52 - ровный край
from scn import *
from scipy import ndimage as ndi
import cv2
import probe_object as po

W709 = np.array([.299, .587, .114], np.float32)
lum = lambda a: (a[..., :3] * W709).sum(-1)


def straight_alpha(op):
    m = Image.fromarray(op.astype(np.uint8) * 255, "L")
    a = np.asarray(po.smooth_silhouette(m, 4), np.float32) / 255.0
    sil4 = np.kron(op, np.ones((4, 4), bool))
    return np.where(ndi.binary_dilation(sil4, iterations=2), a, 0.0)


def fill(rgb, ok):
    """Цвет вне ok - от ближайшего пикселя ok."""
    i = ndi.distance_transform_edt(~ok, return_distances=False, return_indices=True)
    return rgb[i[0], i[1]]


def poly(pts, n=8, r=1.1):
    """Маска многоугольника 128x160 со сглаживанием, углы чуть скруглены."""
    m = np.zeros((160 * n, 128 * n), np.uint8)
    cv2.fillPoly(m, [np.round(np.array(pts, float) * n).astype(np.int32)], 255)
    m = cv2.GaussianBlur(m, (0, 0), r * n)
    m = np.where(m > 127, 255, 0).astype(np.uint8)
    return cv2.resize(m, (128, 160), interpolation=cv2.INTER_AREA).astype(np.float32) / 255


def stump():
    a = hd("MOUNTGRASS", 47)
    rgb, al = a[..., :3], a[..., 3]
    d = ndi.distance_transform_edt(np.pad(al > 100, 1, constant_values=False))[1:-1, 1:-1]
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    base = lum(cv2.GaussianBlur(rgb, (0, 0), 3))
    beige = (d < 4.5) & (r > 105) & (g > 85) & (b > 50) & (r > b + 18) & (np.arange(160)[:, None] > 60)
    beige = ndi.binary_dilation(beige) & (d < 5)
    ok = (al > 200) & (d >= 2.5) & ~beige
    out = fill(rgb, ok)
    keep = (al > 200) & (d >= 2.5) & ~beige
    rgb2 = np.where(keep[..., None], rgb, out)
    al2 = np.clip(d - 1.0, 0, 1) * 255                    # край на 1 px внутрь, со сглаживанием
    al2 = np.minimum(al2, 255)
    al2 = np.where(d > 3, al, al2)
    sm = cv2.GaussianBlur(al2, (0, 0), .6)
    al2 = np.where((d > 0) & (d < 3.2), np.minimum(sm, 255), al2)
    print("MOUNTGRASS:47 бежевых у края", int(beige.sum()))
    put("MOUNTGRASS", 47, np.dstack([rgb2, al2]))


# ------ бревна: ровный контур поверх хорошего HD (только срезает), земля остаётся мягкой
CUT = {
    48: [(0, 60), (66, 60), (71.5, 68.5), (77, 74), (84, 81), (89.5, 88), (91.3, 95), (91, 102), (88.5, 109.5), (96, 113), (112, 120.5), (112, 126), (92, 140), (0, 160)],
    49: [(3.5, 101), (9, 99), (30, 88), (70, 76), (75, 80), (128, 80), (128, 160), (62, 160), (34, 143), (23, 137), (12, 129), (4.5, 120), (1.2, 112), (1.2, 106)],
}
BASE = {48: "MOUNT", 49: "MOUNT"}
FAM = {48: [("MOUNT", 48), ("MOUNTGRASS", 48), ("MOUNTTROP", 48), ("MOUNTROCK", 48), ("MOUNTMUD", 46), ("FORESTJUNGLESTYX", 14)],
       49: [("MOUNT", 49), ("MOUNTGRASS", 49), ("MOUNTTROP", 49), ("MOUNTROCK", 49), ("MOUNTMUD", 47), ("MOUNTWASTE2", 48)]}


def lab(x):
    return cv2.cvtColor(np.clip(x, 0, 255).astype(np.float32) / 255, cv2.COLOR_RGB2LAB)


def unlab(x):
    return cv2.cvtColor(x.astype(np.float32), cv2.COLOR_LAB2RGB) * 255


def wood_mask_hd(rgb, al, s0):
    """Дерево (тёплое) против земли/камней (серое) - мягкая доля 0..1."""
    q = lab(cv2.GaussianBlur(rgb, (0, 0), 1.0))
    c = q[..., 2] * .8 + q[..., 1] * .6                       # теплота
    w = np.clip((c - 7) / 8, 0, 1)
    solid = cv2.GaussianBlur((w > .5).astype(np.float32), (0, 0), 1.2)
    lab_, n = ndi.label((solid > .5) & (al > 120))
    if n:
        sz = ndi.sum(np.ones_like(al), lab_, range(1, n + 1))
        big = lab_ == (1 + int(np.argmax(sz)))
        big = ndi.binary_fill_holes(big)
        w = np.where(ndi.binary_dilation(big, iterations=1), np.maximum(w, big), 0)
    return cv2.GaussianBlur(w.astype(np.float32), (0, 0), .7)


def curve(c):
    """Цвет классики как функция яркости: a(L), b(L) прямой, и сама яркость (среднее, разброс)."""
    if len(c) < 4:
        return None
    q = lab(c[None])[0]
    pa, pb = (np.polyfit(q[:, 0], q[:, i], 1) if q[:, 0].std() > 2 else np.array([0, q[:, i].mean()]) for i in (1, 2))
    return pa, pb, q[:, 0].mean(), q[:, 0].std(), np.percentile(q[:, 0], [2, 98])


def transfer(q, w, cv, gain=1.0, keep=.3):
    """Яркость HD сдвигается к средней классики (контраст HD), цвет - по кривой классики плюс доля своего."""
    pa, pb, m, sd, (lo, hi) = cv
    mh = (q[..., 0] * w).sum() / w.sum()
    L = m + (q[..., 0] - mh) * gain
    L = np.clip(L, 1, 92)
    Lc = np.clip(L, lo, hi + 6)
    A, B = np.polyval(pa, Lc), np.polyval(pb, Lc)
    ha = q[..., 1] - (q[..., 1] * w).sum() / w.sum()
    hb = q[..., 2] - (q[..., 2] * w).sum() / w.sum()
    f = np.clip(L / 12, 0, 1)
    return np.dstack([L, (A + keep * ha) * f, (B + keep * hb) * f])


def wood_mask_cl(c):
    """Дерево классики: тёплые цвета; серо-синее - земля и тень."""
    op = c[..., 3] > 0
    r, b = c[..., 0], c[..., 2]
    warm = op & (r > b * 1.35 + 4)
    return warm, op & ~warm


def logs():
    for k, fam in FAM.items():
        a = hd("MOUNT", k)
        rgb, al = a[..., :3], a[..., 3]
        rgb = fill(rgb, al > 60) * (al <= 60)[..., None] + rgb * (al > 60)[..., None]
        al2 = al * poly(CUT[k])
        w = wood_mask_hd(rgb, al, k)
        im(np.dstack([np.repeat((w * 255)[..., None], 3, 2), al2])).save(D / f"wood{k}.png")
        q = lab(rgb)
        for s, f in fam:
            c = cl(s, f)
            ww, gg = wood_mask_cl(c)
            cw, cg = curve(c[ww][:, :3]), curve(c[gg][:, :3])
            print(s, f, "дерево", int(ww.sum()), "L %.0f" % cw[2], "земля", int(gg.sum()), None if cg is None else "L %.0f" % cg[2])
            sel = al2 > 200
            A = transfer(q, w * sel + 1e-6, (cw[0], cw[1], cw[2] + 4, cw[3], cw[4]))
            if cg is None:
                cg = (np.array([0, 0.]), np.array([0, 2.]), 28., 5., (10, 50))
            m = min(cg[2], cw[2] + 12)
            G = transfer(q, (1 - w) * sel + 1e-6, (cg[0], cg[1], m, cg[3], cg[4]), keep=.5)
            out = unlab(A * w[..., None] + G * (1 - w[..., None]))
            put(s, f, np.dstack([out, al2]))


def snags():
    for s, f in [("MOUNT", 51), ("MOUNT", 52), ("MOUNTGRASS", 51), ("MOUNTGRASS", 52), ("MOUNTROCK", 51), ("MOUNTROCK", 52),
                 ("MOUNTTROP", 51), ("MOUNTTROP", 52), ("MOUNTMUD", 48), ("MOUNTMUD", 49), ("MOUNTMUD", 51), ("MOUNTMUD", 52),
                 ("MOUNTWASTE2", 51), ("MOUNTWASTE2", 49), ("MOUNTWASTE2", 52)]:
        if not (HD / f"{s}.PCK/{f}.png").exists():
            print("нет HD", s, f)


if __name__ == "__main__":
    stump()
    logs()
    snags()
    fr = [("MOUNTGRASS", 47)] + FAM[48] + FAM[49]
    sheet(fr, "log2.png", zoom=2, cols=7)
