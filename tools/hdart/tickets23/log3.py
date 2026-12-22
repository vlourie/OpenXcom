# второй проход 649: маска дерева по насыщенности, MOUNT - только край; коряги 51/52 - ровный край
from log2 import *


def wood_mask(rgb, al):
    q = cv2.GaussianBlur(rgb, (0, 0), 1.2)
    s = (q[..., 0] - q[..., 2]) / (q.max(-1) + 6)
    w = (s > .36) & (al > 60)
    w = ndi.binary_opening(w, iterations=1)
    n_, n = ndi.label(w)
    sz = ndi.sum(w, n_, range(1, n + 1))
    big = np.isin(n_, 1 + np.flatnonzero(sz > 250))
    big = ndi.binary_closing(np.pad(big, 6), iterations=3)[6:-6, 6:-6]
    big = ndi.binary_fill_holes(big)
    return cv2.GaussianBlur(big.astype(np.float32), (0, 0), .9)


def logs():
    for k, fam in FAM.items():
        a = hd("MOUNT", k)
        rgb, al = a[..., :3], a[..., 3]
        rgb = np.where((al > 60)[..., None], rgb, fill(rgb, al > 60))
        al2 = al * poly(CUT[k])
        w = wood_mask(rgb, al)
        im(np.dstack([np.repeat((w * 255)[..., None], 3, 2), np.maximum(al2, 90)])).resize((512, 640)).save(D / f"wood{k}.png")
        q = lab(rgb)
        sel = al2 > 200
        for s, f in fam:
            if s == "MOUNT":
                put(s, f, np.dstack([rgb, al2]))
                continue
            c = cl(s, f)
            ww, gg = wood_mask_cl(c)
            cw, cg = curve(c[ww][:, :3]), curve(c[gg][:, :3])
            A = transfer(q, w * sel + 1e-6, (cw[0], cw[1], cw[2] + 7, cw[3], cw[4]), gain=.95)
            if cg is None:                                    # земля того же песка, что дерево (MOUNTMUD)
                cg = (cw[0] * .6, cw[1] * .6, 30., 5., (8, 60))
            G = transfer(q, (1 - w) * sel + 1e-6, (cg[0], cg[1], np.clip(cg[2], 20, 30), cg[3], cg[4]), gain=.9, keep=.5)
            put(s, f, np.dstack([unlab(A * w[..., None] + G * (1 - w[..., None])), al2]))


SNAG = [(s, f) for s in ("MOUNT", "MOUNTGRASS", "MOUNTROCK", "MOUNTTROP") for f in (51, 52)]


def snags():
    """Коряги: рисунок прежний, край - силуэт классики, спрямлённый линиями."""
    for s, f in SNAG:
        a = hd(s, f)
        op = cl(s, f)[..., 3] > 0
        op = ndi.binary_opening(np.pad(op, 1), structure=np.ones((2, 2)))[1:-1, 1:-1] | False
        al = straight_alpha(op)
        al = cv2.GaussianBlur(al.astype(np.float32), (0, 0), 2.2)
        al = np.clip((al - .5) * 2.6 + .5, 0, 1)                 # зубцы 4 px уходят, линия остаётся резкой
        rgb = fill(a[..., :3], a[..., 3] > 200)
        put(s, f, np.dstack([rgb, al * 255]))


if __name__ == "__main__":
    logs()
    snags()
    sheet(FAM[48] + FAM[49], "log3.png", zoom=2, cols=6)
    sheet(SNAG, "log3b.png", zoom=2, cols=8)
    ims = crop_same(scene(S649, 55, 64, 5, 4, zmax=1))
    for t, i in zip(("c", "hd", "new"), ims):
        i.save(D / f"s649_{t}.png")
    print(ims[0].size)
