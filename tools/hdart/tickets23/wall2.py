# 652: стена "доска" кодом: ровные полосы кромки и плинтуса по профилю классики, доска с канавками, окно
# Рисуется в одной ориентации (торец справа, как COMMERCE:14); кадры другого наклона - зеркалом (классика зеркалится до).
from scn import *
from scipy import ndimage as ndi
import cv2
import probe_object as po

SS = 4                                                       # сверхвыборка
H, W = 160 * SS, 128 * SS
yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
X = (xx + .5) / (4 * SS)                                      # координаты классики
Y = (yy + .5) / (4 * SS)
DD = Y - X / 2                                                # постоянна вдоль стены
W709 = np.array([.299, .587, .114], np.float32)
FLIP = {14: False, 15: True, 16: False, 17: True}
JOBS = [("COMMERCE", 14, 0), ("COMMERCE", 15, 1), ("COMMERCE", 16, 0), ("COMMERCE", 17, 1),
        ("GOVT", 14, 0), ("GOVT", 15, 1), ("GOVT", 16, 0), ("GOVT", 17, 1),
        ("ISLANDURBAN1", 38, 0), ("ISLANDURBAN1", 39, 1), ("WHITEBITS", 35, 1), ("XBITSUFO", 35, 1)]


def grain(seed=652):
    """Вертикальное волокно, по горизонтали период 64 px HD (одна клетка стены) - стык клеток бесшовный."""
    r = np.random.default_rng(seed)
    w = 64
    def n(su, sv):
        a = r.standard_normal((400, w))
        a = ndi.gaussian_filter(a, (sv, su), mode="wrap")
        return a / a.std()
    warp = ndi.gaussian_filter(r.standard_normal((400, w)), (45, 7), mode="wrap")
    warp = warp / warp.std() * 1.6
    g = .55 * n(.55, 26) + .35 * n(1.3, 40) + .45 * n(4.5, 60)
    v, u = np.mgrid[0:400, 0:w].astype(np.float32)
    return ndi.map_coordinates(g, [v, (u + warp) % w], order=1, mode="grid-wrap")


G = grain()


def is_wall(c):
    """Обойные коричневые цвета: тёплые, не оранжевые и не розовые."""
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    return (c[..., 3] > 0) & (r < 190) & (g > .55 * r) & (g < .82 * r) & (b < .5 * r + 10) & (b > .28 * r)


def profile(c, x0, x1):
    """Средний цвет вдоль стены по D с шагом 0.5 классики."""
    acc = {}
    for y in range(40):
        for x in range(x0, x1):
            if c[y, x, 3] > 0:
                acc.setdefault(int(np.floor((y + .5 - (x + .5) / 2) * 2)), []).append(c[y, x, :3])
    return {k / 2 + .25: np.mean(v, 0) for k, v in acc.items() if len(v) >= 3}


def interp(P, D, lo, hi):
    ks = np.array(sorted(k for k in P if lo <= k <= hi))
    v = np.array([P[k] for k in ks])
    return np.dstack([np.interp(D, ks, v[:, i]) for i in range(3)])


def lerp(a, b, t):
    return a * (1 - t[..., None]) + b * t[..., None]


def build(s, f, flip):
    c = cl(s, f)
    if flip:
        c = c[:, ::-1].copy()
    win = c[14, 18, 3] == 0 and c[14, 19, 3] == 0
    wall = is_wall(c)
    face = wall.copy()
    face[:, :15] = False
    face[:, 30:] = False
    base = c[face][:, :3].mean(0)
    P = profile(c, 14, 29)
    # плинтус: сверху вниз первый D, где цвет перестал быть обойным (ниже середины)
    lb = (base * W709).sum()
    sat = lambda q: q[0] - q[2]
    dp0 = next(k for k in sorted(P) if k > 13 and sat(P[k]) > sat(base) + 25) - .15
    dp1 = max(P) + .25
    img = np.zeros((H, W, 3), np.float32)
    # --- доска
    u = (xx / SS - 14 * 4) % 64
    v = np.clip((DD * 4 + 60), 0, 399)
    g = ndi.map_coordinates(G, [v, u], order=1, mode="grid-wrap")
    m = 1 + .045 * np.clip(g, -2.2, 2.2)
    pu = u % 32                                              # панель 8 колонок; канавка на границе
    col = {x: c[(face[:, x]), x, :3] for x in range(15, 30)}
    dark = lambda t, w_: np.exp(-(t / w_) ** 2)
    m *= 1 - .30 * dark(np.minimum(pu + .9, 32 - pu - .9 + 0), 1.0) * 1.0
    m *= 1 + .13 * dark(pu - 1.6, 1.0)
    m *= 1 - .05 * np.clip(1 - np.minimum(pu, 32 - pu) / 6, 0, 1)
    b_ = img + base * m[..., None]
    # --- торцевая полоса (колонка 30) и кирпичики (колонка 31)
    side = c[14:28, 30, :3].mean(0)
    img = np.where((X >= 30)[..., None], side * (1 + .02 * g)[..., None], b_)
    bricks = np.dstack([np.interp(Y, np.arange(40) + .5, np.where(c[:, 31, 3] > 0, c[:, 31, i], c[12, 31, i])) for i in range(3)])
    img = np.where((X >= 31)[..., None], bricks, img)
    # --- тень под кромкой и над плинтусом
    top = -7.5
    on = (X < 31)
    img = img * (1 - .16 * np.exp(-np.clip(DD - (top + 1.3), 0, 9) / .5) * on)[..., None]
    img = img * (1 - .13 * np.exp(-np.clip(dp0 - DD, 0, 9) / .5) * (X < 30))[..., None]
    # --- розовая кромка и оранжевая нитка
    pink = c[8, 31, :3] if c[8, 31, 3] > 0 else c[1, 16, :3]
    rim = [c[y, x, :3] for y in range(0, 12) for x in range(16, 31) if c[y, x, 3] > 0 and abs(y + .5 - (x + .5) / 2 + 7.0) < .3]
    pink = np.mean(rim, 0)
    und = [c[y, x, :3] for y in range(0, 12) for x in range(15, 31) if c[y, x, 3] > 0 and abs(y + .5 - (x + .5) / 2 + 6.25) < .1]
    und = np.mean(und, 0) if und else base
    orange = und[0] - und[2] > 110
    if orange:
        img = np.where(((DD > top + 1.0) & (DD < top + 1.42) & on)[..., None], und, img)
    band = (DD <= top + 1.0)
    img = np.where(band[..., None], pink * np.where(DD < top + .3, 1.08, np.where(DD > top + .8, .9, 1.0))[..., None], img)
    # --- плинтус
    pl = interp(P, DD, dp0 + .1, dp1)
    img = np.where(((DD >= dp0) & (X < 30))[..., None], pl * (1 + .015 * g)[..., None], img)
    # --- альфа
    x0 = np.where(DD >= dp0, 13, 14)
    al = (X >= x0) & (X < 32) & (DD >= top) & (DD <= dp1) & (Y <= np.where(X >= 30, 33, 34))
    al &= ~((X < 16) & (DD < top + 1.0))                      # розовая кромка - от вершины клетки (x=16), как в классике
    # --- окно
    if win:
        t0, t1, xl, xr = -1.75, 9.95, 17., 28.
        op = (X >= xl) & (X < xr) & (DD >= t0) & (DD < t1)
        al2 = al & ~op
        # оконная рама: левая стойка, подоконник, прутья - цвет классики
        colc = lambda x: np.dstack([np.interp(Y, np.arange(40) + .5, fillcol(c, x)[:, i]) for i in range(3)])
        st = op & (X < 18)
        img = np.where(st[..., None], colc(17) * np.where(X < 17.3, 1.08, np.where(X > 17.75, .82, 1))[..., None], img)
        sl = (X >= xl) & (X < xr) & (DD >= t1) & (DD < t1 + .55)
        sill = [c[y, x, :3] for y in range(18, 25) for x in range(18, 28) if c[y, x, 3] > 0 and c[y, x, 0] - c[y, x, 2] > 110]
        img = np.where(sl[..., None], np.mean(sill, 0), img)
        al2 |= st
        gray = (c[..., 3] > 0) & (np.abs(c[..., 0] - c[..., 2]) < 14)
        gray[:, :18] = gray[:, 28:] = False
        ga = np.asarray(po.smooth_silhouette(Image.fromarray(gray.astype(np.uint8) * 255, "L"), 4), np.float32)
        ga = cv2.resize(ga, (W, H), interpolation=cv2.INTER_CUBIC) > 127
        i = ndi.distance_transform_edt(~gray, return_distances=False, return_indices=True)
        gc = cv2.resize(cv2.GaussianBlur(c[i[0], i[1], :3], (0, 0), .5), (W, H), interpolation=cv2.INTER_LINEAR)
        gl = ga & op & (X >= 18)
        img = np.where(gl[..., None], gc, img)
        al2 |= gl
        for bx in (22, 24):
            bar = op & (X >= bx + .05) & (X < bx + .95)
            q = c[(np.abs(c[:, bx, 0] - 212) < 8), bx, :3]
            q = q.mean(0) if len(q) else np.array([212, 183, 150.])
            tt = (X - bx - .05) / .9
            img = np.where(bar[..., None], q * (1.1 - .38 * np.abs(tt - .32) / .68)[..., None], img)
            al2 |= bar
        al = al2
    al = al.astype(np.float32)
    # усреднение вниз с учётом альфы
    pm = cv2.resize(img * al[..., None], (128, 160), interpolation=cv2.INTER_AREA)
    a = cv2.resize(al, (128, 160), interpolation=cv2.INTER_AREA)
    rgb = pm / np.maximum(a, 1e-4)[..., None]
    out = np.dstack([np.where((a > 0)[..., None], rgb, 0), a * 255])
    if flip:
        out = out[:, ::-1]
    put(s, f, out)
    return dict(win=bool(win), base=[int(t) for t in base], dp0=round(dp0, 2), dp1=dp1, orange=bool(orange))


def fillcol(c, x):
    v = c[:, x, :3].copy()
    ok = (c[:, x, 3] > 0) & (c[:, x, 0] - c[:, x, 2] > 110)
    idx = np.flatnonzero(ok)
    for i in range(3):
        v[:, i] = np.interp(np.arange(40), idx, v[idx, i])
    return v


if __name__ == "__main__":
    for s, f, fl in JOBS:
        print(s, f, build(s, f, fl))
    sheet([(s, f) for s, f, _ in JOBS], "wall2.png", zoom=2, cols=6)
    ims = crop_same(scene(S652, 4, 14, 5, 4, zmax=0))
    for t, i in zip(("c", "hd", "new"), ims):
        i.save(D / f"s652_{t}.png")
