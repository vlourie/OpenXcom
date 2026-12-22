# довесок семьи 652: WHITEBITS:34, XBITSUFO:34, окна ISLANDURBAN1 40/41 (стекло прежнее), угловые столбики
import wall2
from wall2 import *

for s, f, fl in JOBS + [("WHITEBITS", 34, 0), ("XBITSUFO", 34, 0)]:
    build(s, f, fl)

# окна с голубым стеклом: доска новая, проём - прежний HD, рама прямая
for f, fl, src in ((40, False, 38), (41, True, 39)):
    a = new("ISLANDURBAN1", src)
    old = hd("ISLANDURBAN1", f)
    c = cl("ISLANDURBAN1", f)
    if fl:
        a, old, c = a[:, ::-1].copy(), old[:, ::-1].copy(), c[:, ::-1].copy()
    blue = (c[..., 3] > 0) & (c[..., 2] > c[..., 0] + 60)
    ys, xs = np.nonzero(blue | ((c[..., 3] > 0) & (c[..., 0] - c[..., 2] > 150) & (np.arange(40)[:, None] > 5) & (np.arange(40)[:, None] < 24) & (np.arange(32) < 28)))
    ds = ys + .5 - (xs + .5) / 2
    bl = np.nonzero(blue)
    db = bl[0] + .5 - (bl[1] + .5) / 2
    xl, xr = bl[1].min(), bl[1].max() + 1
    t0, t1 = np.percentile(db, 1) - .2, np.percentile(db, 99) + .3
    print("ISLANDURBAN1", f, "стекло x", xl, xr, "D %.2f..%.2f" % (t0, t1))
    x = (np.arange(128) + .5) / 4
    y = ((np.arange(160) + .5) / 4)[:, None]
    d = y - x / 2
    aa = lambda v: np.clip(v * 4 + .5, 0, 1)
    glass = aa(x - xl) * aa(xr - x) * aa(d - t0) * aa(t1 - d)
    frame = aa(x - (xl - 1)) * aa(xr - x) * aa(d - t0) * aa(t1 + .5 - d)
    # прежнее стекло: где в углах его закрыла рама - ближайший пиксель стекла
    isg = (old[..., 2] > old[..., 0] + 25) | ((np.abs(old[..., 0] - old[..., 2]) < 70) & (old[..., :3].mean(-1) > 120) & (x > xl + .5) & (x < xr - .5) & (d > t0 + .5) & (d < t1 - .5))
    isg &= (x > xl) & (x < xr)
    i = ndi.distance_transform_edt(~isg, return_distances=False, return_indices=True)
    g_ = old[i[0], i[1]]
    # кайма стекла у старого кадра непрозрачная - берём обычную прозрачность середины
    ga = np.median(old[(glass > .9) & isg][:, 3])
    q = (g_[..., 2] > g_[..., 0] + 25)
    g_[..., 3] = np.where(q, ga, 255)
    med = np.median(g_[(glass > .9) & q][:, :3], 0)
    if ga < 250:
        g_[..., :3] = np.where((q & (np.abs(g_[..., :3] - med).sum(-1) > 60))[..., None], med, g_[..., :3])
    org = np.array([208, 136, 0.]) if not fl else np.array([196, 120, 0.])
    fr = np.dstack([np.broadcast_to(org * .96, (160, 128, 3)), np.full((160, 128), 255.)])
    r = a * (1 - frame[..., None]) + fr * frame[..., None]
    r = r * (1 - glass[..., None]) + g_ * glass[..., None]
    if fl:
        r = r[:, ::-1]
    put("ISLANDURBAN1", f, r)

# угловые столбики
for s, f, l, rr in (("COMMERCE", 11, 14, 15), ("GOVT", 11, 14, 15), ("ISLANDURBAN1", 37, 38, 39)):
    c, L_, R_ = cl(s, f), cl(s, l), cl(s, rr)[:, ::-1]
    PL, PR = profile(L_, 14, 29), profile(R_, 14, 29)
    dc = Y - 8 + np.abs(X - 16) / 2
    left = X < 16
    fc = np.stack([c[4:20, x, :3].mean(0) for x in (14, 15, 16, 17)])
    img = np.dstack([np.interp(X, np.arange(14, 18) + .5, fc[:, i]) for i in range(3)])
    g = ndi.map_coordinates(G, [np.clip(Y * 4 + 60, 0, 399), (X * 4) % 64], order=1, mode="grid-wrap")
    img = img * (1 + .04 * g)[..., None]
    img = img * (1 - .10 * np.exp(-((X - 16) / .14) ** 2))[..., None]
    pk = [np.mean([k[y, x, :3] for y in range(0, 12) for x in range(16, 31) if k[y, x, 3] > 0 and abs(y + .5 - (x + .5) / 2 + 7.0) < .3], 0) for k in (L_, R_)]
    rim = dc <= -6.5
    img = np.where(rim[..., None], np.where(left[..., None], pk[0], pk[1]), img)
    p0 = 16.1
    pl = np.where(left[..., None], interp(PL, dc, p0, max(PL) + .25), interp(PR, dc, 16.6, max(PR) + .25))
    img = np.where((dc >= p0)[..., None], pl, img)
    al = np.where(dc >= p0, (X >= 13) & (X < 19), (X >= 14) & (X < 18)) & (dc <= max(PL) + .25 - .9) & (dc >= -7.5)
    al = al.astype(np.float32)
    pm = cv2.resize((img * al[..., None]).astype(np.float32), (128, 160), interpolation=cv2.INTER_AREA)
    a = cv2.resize(al, (128, 160), interpolation=cv2.INTER_AREA)
    put(s, f, np.dstack([pm / np.maximum(a, 1e-4)[..., None], a * 255]))

if __name__ == "__main__":
    sheet([("COMMERCE", 11), ("GOVT", 11), ("ISLANDURBAN1", 37), ("ISLANDURBAN1", 40), ("ISLANDURBAN1", 41), ("WHITEBITS", 34), ("XBITSUFO", 34), ("COMMERCE", 14)], "wall4.png", zoom=2, cols=8)
    ims = crop_same(scene(S652, 4, 14, 5, 4, zmax=0))
    for t, i in zip(("c", "hd", "new"), ims):
        i.save(D / f"s652_{t}.png")
    ims[2].crop((560, 0, 1200, 480)).resize((1280, 960), Image.NEAREST).save(D / "s652_zoom.png")
