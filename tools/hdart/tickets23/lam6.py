# чей серый остался в сборке A: верхний непрозрачный слой в этих точках (числа, без показа тел)
from lam4 import *
from scipy import ndimage as ndi
key = np.array([135, 136, 138], np.float32)


def grey(a):
    m = (a[..., 3] > 60) & (np.abs(a[..., :3] - key).max(-1) < 16)
    s = np.sqrt(np.maximum(ndi.uniform_filter(a[..., 1] ** 2, 3) - ndi.uniform_filter(a[..., 1], 3) ** 2, 0))
    return ndi.binary_opening(m & (s < 6), iterations=1)


if __name__ == "__main__":
    pick = pk(OA, UI)
    top = np.full((800, 1280), -1)
    L = [np.asarray(pick(n)).astype(np.float32) for n in LAY]
    for i, a in enumerate(L):
        top[a[..., 3] > 120] = i
    c = np.asarray(look(pick, LAY)).astype(np.float32)
    g = grey(np.dstack([c, np.full(c.shape[:2], 255.)]))
    g[430:] = False
    for i, n in enumerate(LAY):
        z = g & (top == i)
        ys, xs = np.nonzero(z)
        print(n, int(z.sum()), (xs.min(), ys.min(), xs.max(), ys.max()) if len(xs) else "")
    for b in [f"{s}{i}" for s in "mf" for i in range(8)]:
        a = np.asarray(Image.open(UI / f"lamia__2__{b}_nude.png").convert("RGBA")).astype(np.float32)
        z = grey(a)
        z[430:] = False
        edge = ndi.distance_transform_edt(a[..., 3] > 60) < 12
        print(b, "серого у края", int((z & edge).sum()), end="; ")
