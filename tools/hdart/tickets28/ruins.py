# -*- coding: utf-8 -*-
r"""Разбитые, мясные и затонувшая лестницы (Vitali 25.12: «разбитые и мясные: рисовать»). Кодом, без видеокарты.

Разбитые (тёмный город, он же в снегу, сгоревшая церковь): целая лестница того же набора, что уже поставлена, и пролом в ней.
Поле высот делится на обломки (ячейки Вороного с прямыми краями); где классика разбитого кадра отличается от целого - обломки
просели и наклонены, цвет каждого взят с пикселя классики под ним. Нетронутые места - точь-в-точь целая лестница, поэтому
стыки с целыми соседями сходятся. Мясные: свет и цвет - плавно с классики, края - гладкая кривая, по ромбу клетки - прямые.

    py -3.13 tools\hdart\tickets28\ruins.py [блок ...]     -> art/tickets28/ruins/<a|b>/<НАБОР>_<кадр>.png, family.json
В мод ничего не ставит (сначала страница Vitali).
"""
import functools
import json
import sys
from multiprocessing import Pool

import numpy as np
from PIL import Image
from scipy import ndimage as ndi
from scipy.spatial import cKDTree

import stairs as st
import stairs_more as sm

OUT = st.ROOT / "art/tickets28/ruins"
VARIANTS = ("a", "b")
N, SS = st.N, st.SS
sx, sy = st.sx, st.sy
X, Y = "x", "y"

# clean - целая лестница того же вида (кадр в stairs_more.GROUPS), base - классика целой для сравнения
GROUPS = [
    dict(block="k40", style="ruin", kind="low", ax=Y, mem="URBAN40K:51 URBAN40K2MOON:51", clean="URBAN40K:49"),
    dict(block="k40", style="ruin", kind="high", ax=Y, mem="URBAN40K:52 URBAN40K2MOON:52", clean="URBAN40K:50"),
    dict(block="k40", style="ruin", kind="low", ax=X, mem="URBAN40K:57 URBAN40K2MOON:61", clean="URBAN40K:55"),
    dict(block="k40", style="ruin", kind="high", ax=X, mem="URBAN40K:58 URBAN40K2MOON:62", clean="URBAN40K:56"),
    dict(block="k40", style="ruin", kind="low", ax=Y, mem="URBAN40KN1:51", clean="URBAN40KN1:49"),
    dict(block="k40", style="ruin", kind="high", ax=Y, mem="URBAN40KN1:52", clean="URBAN40KN1:50"),
    dict(block="k40", style="ruin", kind="low", ax=X, mem="URBAN40KN1:57", clean="URBAN40KN1:55"),
    dict(block="k40", style="ruin", kind="high", ax=X, mem="URBAN40KN1:58", clean="URBAN40KN1:56"),
    dict(block="church", style="ruin", kind="low", ax=Y, mem="ACHURCH:33", clean="ACHURCH:31"),
    dict(block="church", style="ruin", kind="high", ax=Y, mem="ACHURCH:34", clean="ACHURCH:32"),
    dict(block="church", style="ruin", kind="low", ax=X, mem="ACHURCH:37", clean="ACHURCH:35"),
    dict(block="church", style="ruin", kind="high", ax=X, mem="ACHURCH:38", clean="ACHURCH:36"),
    dict(block="meat", style="meat", kind="low", ax=Y, mem="CAVEMEAT:27 U_WALL:52"),
    dict(block="meat", style="meat", kind="high", ax=Y, mem="CAVEMEAT:28 U_WALL:53"),
    dict(block="meat", style="meat", kind="low", ax=X, mem="CAVEMEAT:30 U_WALL:54"),
    dict(block="meat", style="meat", kind="high", ax=X, mem="CAVEMEAT:29 U_WALL:55"),
    dict(block="torn", style="torn", kind="low", ax=Y, mem="CAVEMEAT:31 U_WALL:63"),
    dict(block="torn", style="torn", kind="high", ax=Y, mem="CAVEMEAT:32 U_WALL:64"),
    dict(block="torn", style="torn", kind="low", ax=X, mem="U_WALL:65"),
    dict(block="torn", style="torn", kind="high", ax=X, mem="U_WALL:66"),
    dict(block="wreck", style="wreck", kind="low", ax=Y, mem="SEASUNK6:13"),
    dict(block="wreck", style="wreck", kind="high", ax=Y, mem="SEASUNK6:14"),
]
for g in GROUPS:
    g["mem"] = [(m.split(":")[0], int(m.split(":")[1])) for m in g["mem"].split()]


def classic(s, f, ax):
    c = st.classic(s, f)
    return c[:, ::-1].copy() if ax == X else c


# ---------------------------------------------------------------- поле высот: x, y клетки 0..1, высота в пикселях классики
G = 512
gy, gx = (np.mgrid[0:G, 0:G] + .5) / G
CX = (sx - 16) / 16              # x - y
INSIDE = (sx >= 0) & (sx <= 32) & (sy <= 40 - np.abs(sx - 16) / 2)      # призма клетки: ниже ромба пола ничего нет


def steps_h(kind):
    return 3. * (np.clip(np.floor((2 - gy - (kind == "low")) * 4), 0, 7) + 1)


def cast(H, ds=1 / 320):
    """луч каждого отсчёта экрана спереди назад до первой точки не выше H -> x, y, h (nan - мимо), край клетки?"""
    px, py, ph = (np.full(sx.size, np.nan) for _ in range(3))
    wall = np.zeros(sx.size, bool)
    c, y = CX.ravel(), sy.ravel()
    act = np.nonzero(np.abs(c) < 1)[0]
    s1 = 2 - np.abs(c) - 1e-6
    i = 0
    while act.size:
        s = s1[act] - i * ds
        h = 24 + 8 * s - y[act]
        keep = (h >= 0) & (s >= np.abs(c[act]))
        act, s, h = act[keep], s[keep], h[keep]
        a, b = (s + c[act]) / 2, (s - c[act]) / 2
        hit = H[np.minimum((b * G).astype(int), G - 1), np.minimum((a * G).astype(int), G - 1)] >= h
        k = act[hit]
        px[k], py[k], ph[k], wall[k] = a[hit], b[hit], h[hit], i == 0
        act = act[~hit]
        i += 1
    return tuple(v.reshape(sx.shape) for v in (px, py, ph, wall))


def at(T, px, py):
    q = np.nan_to_num
    return T[np.clip((q(py) * G).astype(int), 0, G - 1), np.clip((q(px) * G).astype(int), 0, G - 1)]


def light(H, px, py, wall, tone):
    """свет по нормали: tone = (сверху, к зрителю влево (+y), вправо (+x), от зрителя)"""
    k = 1 / (.866 * 22.63)
    S = ndi.gaussian_filter(H, 1.3, mode="nearest")
    ny, nx = -np.gradient(S, 1 / G, axis=0) * k, -np.gradient(S, 1 / G, axis=1) * k
    n = 1 + nx * nx + ny * ny
    L = (tone[0] + np.where(ny > 0, tone[1], tone[3]) * ny * ny + np.where(nx > 0, tone[2], tone[3]) * nx * nx) / n
    L = at(L, px, py)
    return np.where(wall, np.where(CX > 0, tone[2], tone[1]), L)


def cavity(H, px, py, ph):
    """затенение впадин: насколько точка ниже среднего вокруг, в трёх масштабах"""
    out = np.ones(sx.shape)
    for s, k in ((5, .16), (14, .13), (34, .07)):
        B = ndi.gaussian_filter(H, s, mode="nearest")
        out *= np.exp(-k * np.clip(at(B, px, py) - np.nan_to_num(ph), -1.2, 6))
    return out


def cells(n, seed):
    """обломки: точки со случайным сдвигом по решётке n x n, период клетки не нужен - по краям клетки всё целое"""
    r = np.random.default_rng(seed)
    j, i = np.mgrid[-1:n + 1, -1:n + 1]
    p = np.stack([(i + .5 * (j % 2) + .25 + r.uniform(-.42, .42, i.shape)) / n, (j + .5 + r.uniform(-.42, .42, i.shape)) / n], -1).reshape(-1, 2)
    d, k = cKDTree(p).query(np.stack([gx.ravel(), gy.ravel()], -1), k=2)
    return p, k[:, 0].reshape(G, G), ((d[:, 1] - d[:, 0]) * n).reshape(G, G), r


def smp(a, x, y):
    """значение пикселя классики под точкой экрана"""
    return a[np.clip(np.floor(y).astype(int), 0, 39), np.clip(np.floor(x).astype(int), 0, 31)]


@functools.lru_cache(None)
def clean_render(s, f, var):
    g = next(g for g in sm.GROUPS if (s, f) in g["mem"])
    cl = classic(*g["mem"][0], g["ax"])
    rgb, lab = sm.STYLES[g["style"]](g, cl, var)
    return np.clip(rgb, 0, 255), lab, classic(s, f, g["ax"])


def s_ruin(g, cl, var):
    s, f = g["clean"].split(":")
    rgb0, lab0, cl0 = clean_render(s, int(f), "a")
    church = s == "ACHURCH"
    H0 = steps_h(g["kind"])
    x0, y0, h0, w0 = cast(H0)
    # где классика разбитой не та же, что у целой: 0..1, чуть размыто
    d = np.abs(cl[..., :3] - cl0[..., :3]).max(-1) * (cl[..., 3] > 0) * (cl0[..., 3] > 0)
    d = np.clip((d - 6) / (40 if church else 22), 0, 1)
    M, W = ndi.gaussian_filter(d, .8), ndi.gaussian_filter(d, 2.6)
    n = 7 if var == "a" else 14
    # зеркальный кадр - тот же рисунок обломков: семя от низа/верха и набора
    p, idx, gap, r = cells(n, {"low": 5, "high": 8}[g["kind"]] + n + 40 * church)
    y00 = 1 if g["kind"] == "low" else 0
    base = 12 * (2 - gy - y00) + 1.5                            # наклонная через середины ступеней
    ph = np.minimum(12 * (2 - p[:, 1] - y00) + 1.5, 24)
    ex, ey = 16 + 16 * (p[:, 0] - p[:, 1]), 24 + 8 * (p[:, 0] + p[:, 1]) - ph
    m = smp(M, ex, ey)
    edge = np.minimum.reduce([p[:, 0], 1 - p[:, 0], p[:, 1], 1 - p[:, 1]])
    out = (m > (.58 if church else .34)) & (edge > .03)
    border = np.minimum.reduce([gx, 1 - gx, gy, 1 - gy])        # к краю клетки пролом мельчает: сосед может быть целым
    gyy, gxx = 24 + 8 * (gx + gy) - np.minimum(base, 24), 16 + 16 * (gx - gy)
    deep = ndi.map_coordinates(W, [gyy - .5, gxx - .5], order=1, mode="nearest") * np.clip(border / .20, .1, 1)
    bowl = base - 1.2 - (4.6 if church else 5.2) * np.clip(deep * 1.5, 0, 1)
    bowl = ndi.gaussian_filter(bowl, 20, mode="nearest")
    dy, dx = np.gradient(bowl, 1 / G)
    ic, jc = np.clip((p[:, 1] * G).astype(int), 0, G - 1), np.clip((p[:, 0] * G).astype(int), 0, G - 1)
    k = 6. if var == "a" else 8.
    tx, ty = r.normal(0, k, (2, len(p)))
    lift = r.uniform(-.75, .95, len(p)) * (1. if var == "a" else .8)
    C = (bowl[ic, jc] + lift)[idx] + (gx - p[idx, 0]) * (.55 * dx[ic, jc] + tx)[idx] + (gy - p[idx, 1]) * (.55 * dy[ic, jc] + ty)[idx]
    if var == "a":                                             # крупные плиты, между ними мелочь
        p2, i2, g2, r2 = cells(22, 90 + (g["kind"] == "high"))
        small = bowl - .9 + r2.uniform(-.5, .7, len(p2))[i2]
        C = np.where(gap < .17, np.minimum(small, C), C)
    else:
        C = C - .8 * np.exp(-gap / .10)
    C = np.minimum(C, bowl + 1.1)                               # без столбов: обломок не торчит над проломом
    C = C + .14 * st.noise((G, G), 12, 21) + .04 * st.noise((G, G), 5, 22)
    H = np.where(out[idx], np.clip(np.minimum(C, H0 + .6), .5, 24), H0)
    # сколы на уцелевших кромках рядом с проломом: срезан носик ступени
    near = ndi.gaussian_filter(out[idx].astype(float), 22, mode="nearest")
    p3, i3, g3, r3 = cells(26, 70)
    chip = np.clip(r3.uniform(-1.0, 2.0, len(p3))[i3], 0, 2) * np.clip(near * 3, 0, 1) * np.clip(border / .06, 0, 1)
    H = np.where(out[idx], H, np.maximum(np.minimum(H0, np.maximum(base + 1.5 - chip, H0 - 2.4)), .5))
    H = np.where(border < .035, np.maximum(H, H0 - .7), H)       # крайняя полоска цела: потёков на переднюю стенку нет
    H = np.where(np.minimum(gx, gy) < .06, H0, H)                # задний край - силуэт целой: за ним сосед или фон
    x, y, h, w = cast(H)
    ok = ~np.isnan(x)
    same = ok & ~np.isnan(x0) & (np.abs(np.nan_to_num(h) - np.nan_to_num(h0)) < .10) & (np.abs(np.nan_to_num(x) - np.nan_to_num(x0)) < .01)
    # цвет обломка - пиксель классики под точкой, сглаженный на размер обломка; щели темнее
    hole = d > .5
    med = np.median(cl[hole][:, :3], 0)
    dark = np.sort(cl[hole][:, :3], 0)[max(int(hole.sum() * .06), 1)]
    col = np.where((smp(cl[..., 3], ex, ey) > 0)[:, None], smp(cl[..., :3], ex, ey), med)
    ci = at(idx, x, y)
    here = palette_up(cl, .50)
    c = (.8 * here + .2 * col[ci]) if church else (.55 * here + .45 * col[ci])
    tint = (1 + .16 * np.sin(np.arange(len(p)) * 2.4))[ci]
    c = c * tint[..., None]
    inh = at(out[idx].astype(float), x, y) > .5
    chipc = np.median(rgb0[lab0 == sm.RISER], 0) * 1.12 + 5
    c = np.where(inh[..., None], c, chipc * .35 + here * (.55 if church else .75))
    tone = (1.30, .72, .96, .50) if not church else (1.22, .74, .92, .50)
    cav = cavity(H, x, y, h)
    L = light(H, x, y, w, tone) * cav
    u, v = np.nan_to_num(x), np.nan_to_num(y) + np.nan_to_num(h) / 24
    c = c * L[..., None] * (1 + .07 * st.tex(st.ROUGH, u, v) + .05 * st.tex(st.FINE, u, v))[..., None]
    gp = at(gap, x, y)
    c = c + (dark * .7 - c) * (.75 * np.exp(-(gp / (.07 if var == "a" else .10)) ** 2) * inh)[..., None]
    rim = at(ndi.gaussian_filter(H, 6) - ndi.gaussian_filter(H, 18), x, y)      # светлая кромка скола
    c = c * (1 + (.08 if church else .20) * np.clip(rim, 0, 1))[..., None]
    # уцелевшее: у пролома чуть темнее, у церкви - копоть с классики; бок и перёд не трогаются
    lo = up(cl[..., :3].mean(-1), cl[..., 3], .7) / np.maximum(up(cl0[..., :3].mean(-1), cl0[..., 3], .7), 20)
    a = np.clip(cav / np.maximum(cavity(H0, x0, y0, h0), .2), .6, 1.05) * (np.clip(lo, .15, 1.12) if church else np.clip(lo, .5, 1.) ** .6)
    a = np.where(np.isin(lab0, (sm.TREAD, sm.RISER)) & ~w, a, 1)
    rgb = np.where(same[..., None], rgb0 * a[..., None], c)
    lab = np.where(ok & INSIDE, 1, 0)
    lab[same] = lab0[same]
    if g["kind"] == "high" and church:                          # проём с косяками - как у целой
        fr = lab0 == sm.FRONT
        rgb[fr], lab[fr] = rgb0[fr], 1
    return rgb, lab


# ---------------------------------------------------------------- плавно с классики
def fill(a, m):
    """прозрачное - ближайшим непрозрачным"""
    i = ndi.distance_transform_edt(~m, return_distances=False, return_indices=True)
    return a[tuple(i)]


def up(a, al, s):
    """поле классики в сетку рисунка: размыть на s пикселей, кубический сплайн"""
    b = ndi.gaussian_filter(np.pad(fill(a.astype(float), al > 0), 6, mode="edge"), s) if s else np.pad(fill(a.astype(float), al > 0), 6, mode="edge")
    return ndi.map_coordinates(b, [sy + 5.5, sx + 5.5], order=3, mode="nearest")


def palette_up(cl, s=.55, pw=3.5):
    """увеличение по цветам: у каждого цвета классики размытая маска, смешение по степени - пятна с гладкой чёткой границей"""
    al = cl[..., 3] > 0
    p = cl[..., :3].round().astype(int)
    code = p[..., 0] * 65536 + p[..., 1] * 256 + p[..., 2]
    num, den = np.zeros(sx.shape + (3,)), np.full(sx.shape, 1e-9)
    for c in np.unique(code[al]):
        w = np.clip(up((code == c) * 1., al, s), 0, 1) ** pw
        num += w[..., None] * np.array((c >> 16, c >> 8 & 255, c & 255), float)
        den += w
    return num / den[..., None]


def outline(al, s=.95):
    """гладкий край: силуэт классики продолжен за ромб клетки, размыт, срез по половине; сам ромб и бока - прямыми"""
    py, px = np.mgrid[0:40, 0:32] + .5
    big = np.pad((al > 0).astype(float), 8)
    ins = np.pad((py < 40 - np.abs(px - 16) / 2), 8)            # за ромбом - ближайшее внутри
    big = fill(big, ins)
    return (ndi.map_coordinates(ndi.gaussian_filter(big, s), [sy + 7.5, sx + 7.5], order=1) > .5) & INSIDE


def ramp(L, cols):
    """яркость -> цвет по цветам классики"""
    c = np.unique(cols.reshape(-1, 3), axis=0)
    k = c.mean(1)
    o = k.argsort()
    c, k = c[o], k[o]
    k, i = np.unique(np.round(k), return_index=True)
    return np.dstack([np.interp(L, k, c[i, j]) for j in range(3)])


def classes(cl, masks, s=.75):
    """какой из классов классики в точке: у каждого размытая маска, берётся наибольшая - границы гладкие и чёткие"""
    al = cl[..., 3] > 0
    w = np.stack([up(m.astype(float), al, s) for m in masks])
    return w.argmax(0), w


def is_skin(p):
    """лиловая кожа (не мясо и не свечение)"""
    r, g_, b = p[..., 0], p[..., 1], p[..., 2]
    return (b >= r) & (b - g_ < 75) & (r < 215)


def veins(var, seed, u, v):
    """прожилки: гребни шума"""
    t = st.tex(st.noise((256, 256), 11, seed), u, v) + .5 * st.tex(st.noise((256, 256), 5, seed + 1), u, v)
    return np.exp(-(t / .11) ** 2)


def flow(L, s=1.3):
    """единичный вектор вдоль складок (dy, dx) - тензор структуры яркости, размытый на s пикселей классики"""
    a = ndi.gaussian_filter(L, N * .35)
    gy_, gx_ = np.gradient(a)
    jxx, jyy, jxy = (ndi.gaussian_filter(v, N * s) for v in (gx_ * gx_, gy_ * gy_, gx_ * gy_))
    th = .5 * np.arctan2(2 * jxy, jxx - jyy) + np.pi / 2
    return np.sin(th), np.cos(th)


def along(L, F, s, step_=.18):
    """среднее вдоль складок, s - сигма в пикселях классики: зубцы пиксельной сетки уходят, поперёк чёткость цела"""
    jy, jx = np.mgrid[0:L.shape[0], 0:L.shape[1]].astype(float)
    num, den = L.copy(), 1.
    k = int(np.ceil(2.4 * s / step_))
    for sign in (1, -1):
        y, x = jy.copy(), jx.copy()
        py, px = F[0] * sign, F[1] * sign
        for i in range(1, k + 1):
            y, x = y + py * step_ * N, x + px * step_ * N
            iy, ix = np.clip(y, 0, L.shape[0] - 1).astype(int), np.clip(x, 0, L.shape[1] - 1).astype(int)
            fy, fx = F[0][iy, ix], F[1][iy, ix]
            f = np.where(fy * py + fx * px < 0, -1., 1.)       # у направления нет знака - держим прежнее
            py, px = fy * f, fx * f
            w = np.exp(-(i * step_ / s) ** 2 / 2)
            num = num + w * ndi.map_coordinates(L, [y, x], order=1, mode="nearest")
            den += w
    return num / den


def fibre(F, seed, s=1.6, thick=.10):
    """волокна вдоль складок, разброс 1"""
    r = ndi.gaussian_filter(np.random.default_rng(seed).normal(size=sx.shape), N * thick)
    r = along(r, F, s)
    return r / r.std()


def s_meat(g, cl, var):
    al = cl[..., 3]
    lum = cl[..., :3].mean(-1)
    high = g["kind"] == "high"
    front = np.zeros((40, 32), bool)
    if high:
        py, px = np.mgrid[0:40, 0:32] + .5
        front = (px < 16) & (24 + 8 * (px / 16 + 1) - py < 15.1)
    F = np.zeros(sx.shape, bool)
    if high:
        hf = 24 + 8 * (sx / 16 + 1) - sy
        F = (sx < 16) & (hf < 15.1)
    skin = (al > 0) & ~front
    L = up(lum, skin * 1., .50)
    W = flow(L)
    L = along(L, W, 1.7)
    # складки: между местным низом и верхом яркости ребро выпуклое, а впадина узкая и тёмная
    lo = ndi.gaussian_filter(ndi.minimum_filter(L, N * 6 + 1), N * 1.5)
    hi = ndi.gaussian_filter(ndi.maximum_filter(L, N * 6 + 1), N * 1.5)
    ph = np.clip((L - lo) / np.maximum(hi - lo, 6), 0, 1)
    amp = np.clip((hi - lo - 12) / 34, 0, 1)
    crease = lo * .70 + (hi * 1.04 - lo * .70) * (1 - (1 - ph) ** 2.3)
    crease = crease * (1 - .22 * np.exp(-(ph / .13) ** 2))
    L = L + (crease - L) * amp
    fine = L - ndi.gaussian_filter(L, N * 1.1)
    # кожа: тонкие складки вдоль рёбер (по градиенту яркости не считаем - берём оси клетки)
    a_, b_ = sx / 32, (sy - sx / 2) / 32                       # вдоль ребра и поперёк
    t = .040 * fibre(W, 35) + .025 * st.tex(st.FINE, a_, b_) + .035 * st.tex(st.GRAIN, a_, b_)
    t = t + (1 - amp) * .060 * fibre(W, 36, .8, .30)     # тёмный бок - мелкие бугры, а не муть
    c = ramp(L * (1 + t), cl[skin][:, :3])
    if var == "b":
        ve = veins(var, 31, a_ * .8, b_ * .9)
        c = c * (1 - .20 * ve)[..., None] + np.array((16., 2, 10)) * ve[..., None]
        crest = np.clip((L - 104) / 26, 0, 1) ** 2 * np.clip(fine / 9, 0, 1)
        sp = crest * (.50 + .40 * np.clip(fibre(W, 33, 1.4, .22), -1, 1.5))
        c = c + np.array((62., 58, 70)) * np.clip(sp, 0, 1)[..., None]
    if high:
        p = cl[..., :3]
        flesh = (p[..., 0] > p[..., 2] * 1.25)
        k, w = classes(np.dstack([p, np.where(front, 255., 0)]), [flesh & front, ~flesh & front], .62)
        u, hv = sx / 16, (24 + 8 * (sx / 16 + 1) - sy) / 24
        fl = ramp(up(lum, (front & flesh) * 1., 1.1), p[front & flesh])
        fl = fl * (1 + .07 * st.tex(st.GRAIN, hv * 1.2, u * .6) + .05 * st.tex(st.ROUGH, u, hv))[..., None]
        glow = front & (p[..., 0] > p[..., 1] * 1.35) & (p[..., 2] > p[..., 1] * 1.5)
        gl = ramp(up(lum, glow * 1., .62), p[glow])
        gl = gl * (1 + .05 * st.tex(st.GRAIN, hv, u * .5))[..., None]
        if var == "b":
            ve = veins(var, 41, u * .5, hv * .7)
            fl = fl * (1 - .28 * ve)[..., None]
            gl = gl + np.array((40., 50, 30)) * (ve * np.clip(.6 - hv, 0, .5) * 1.6)[..., None]
        e = np.clip((w[0] - w[1]) / .30 + .5, 0, 1)             # край мяса и тень под ним
        fr = gl * (1 - .30 * np.exp(-np.clip((w[1] - w[0]) / .35, 0, 9)))[..., None]
        fr = fr + (fl - fr) * e[..., None]
        fr = fr * (1 - .30 * np.exp(-np.maximum(15.1 - (24 + 8 * (sx / 16 + 1) - sy), 0) / .5))[..., None]
        top = np.exp(-(np.maximum(15.1 - (24 + 8 * (sx / 16 + 1) - sy), 0) / .55) ** 2)       # под сглаженным краем «низа» - кожа, а не мясо
        fr = fr + (c - fr) * top[..., None]
        c = np.where(F[..., None], fr, c)
    return c, outline(al).astype(int)


HD = st.ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/TERRAIN"


def s_torn(g, cl, var):
    """обломок мясной лестницы: рваное мясо, тёмные полости, лиловая кожа"""
    al = cl[..., 3]
    lab = outline(al, .75).astype(int)
    if var == "b":                                             # рисунок нынешнего HD из CAVEMEAT, край ровный
        f = {"low": 31, "high": 32}[g["kind"]]
        im = np.asarray(Image.open(_prev("CAVEMEAT", f)).convert("RGBA")).astype(float)
        c = fill(im[..., :3], im[..., 3] > 250)
        c = np.dstack([ndi.map_coordinates(c[..., j], [sy * 4 - .5, sx * 4 - .5], order=3, mode="nearest") for j in range(3)])
        q = st.classic("CAVEMEAT", f)                          # оттенок - к классике своего кадра
        for j in range(3):
            c[..., j] *= cl[al > 0][:, j].mean() / q[q[..., 3] > 0][:, j].mean()
        return c, lab
    c = palette_up(cl, .80, 3.)
    L = ndi.gaussian_filter(c.mean(-1), N * .12)
    r, g_, b = (ndi.gaussian_filter(c[..., j], N * .15) for j in range(3))
    flesh = np.clip((r - b) / 14, 0, 1)                         # мясо комками, кожа почти гладкая
    rnd = np.random.default_rng(51)
    lump = sum(k * w / w.std() for k, w in ((k, ndi.gaussian_filter(rnd.normal(size=sx.shape), (N * s * .75, N * s))) for k, s in ((1., .62), (.55, .30), (.25, .14))))
    lump = np.abs(lump) ** .8 * np.sign(lump)
    Z = L / 9 + lump * (.25 + .85 * flesh)
    dy, dx = np.gradient(ndi.gaussian_filter(Z, 1.2), 1 / N)
    e = (dy * .8 + dx * .35) * .085                             # свет сверху слева
    c = c * (1 + np.clip(e, -.38, .42) + .05 * np.clip(lump, -2, 2) * flesh)[..., None]
    return c, lab


def _prev(s, f):
    """кадр HD до круга 28 (запас установщика), если уже ставили; иначе стоящий"""
    q = st.ROOT / f"art/tickets28/_prev/ruins/game/TERRAIN/{s}.PCK/{f}.png"
    return q if q.exists() else HD / f"{s}.PCK/{f}.png"


# ---------------------------------------------------------------- затонувшая
def line_x(p, q):
    """x прямой через две точки экрана на высоте sy"""
    return p[0] + (sy - p[1]) * (q[0] - p[0]) / (q[1] - p[1])


def poly(pts):
    """внутри выпуклого или простого многоугольника (экран, пиксели классики)"""
    r = np.zeros(sx.shape, bool)
    for (ax, ay), (bx, by) in zip(pts, pts[1:] + pts[:1]):
        m = (ay > sy) != (by > sy)
        r ^= m & (sx < ax + (sy - ay) * (bx - ax) / ((by - ay) or 1e-9))
    return r


def plank(t, along, tone, k, var):
    """доска: t - поперёк в пикселях от левого края (ширина k), along - вдоль в клетках"""
    c = np.asarray(tone, float) * (1 + .09 * st.tex(st.GRAIN, along, t / 26 + tone[0] * .017) + .03 * st.tex(st.FINE, along * 2, t / 8))[..., None]
    c = c * (1 - .42 * np.exp(-np.maximum(t, 0) / .16) - .50 * np.exp(-np.maximum(k - t, 0) / .20))[..., None]
    c = c * (1 + .12 * np.exp(-((t - .5) / .25) ** 2))[..., None]
    if var == "b":                                             # трещины вдоль волокон
        n = st.tex(st.noise((256, 256), (1.6, 26), 61), along, t / 26 + tone[0] * .017)
        c = c * (1 - .42 * np.clip((n - 1.25) / .5, 0, 1))[..., None]
    return c


def s_wreck(g, cl, var):
    """доски затонувшего судна: ступени, обшивка сбоку, у «верха» спереди дыра и косые стойки; у основания песок"""
    high = g["kind"] == "high"
    L = sm.geom(g["kind"], 4, 0., False)
    lab, u, v, q, d = L
    gg = dict(kind=g["kind"], n=4, x0=0.)
    al, p = cl[..., 3] > 0, cl[..., :3]
    lum = p.mean(-1)
    sand = al & (p[..., 2] > p[..., 0] * .98) & (lum > 85)
    coral = al & (p[..., 0] > 170) & (p[..., 2] < 40)
    R = sm.rows(np.dstack([p, np.where(sand | coral, 0, cl[..., 3])]), gg)
    rgb = sm.paint(R[1])
    sm.shade_steps(rgb, L, R)
    t = lab == sm.TREAD
    r = lab == sm.RISER
    seed = q * .37 + (lab == sm.RISER) * .19
    gr = 1 + .10 * st.tex(st.GRAIN, u + seed, v / np.where(t, 7, 21) + seed) + .03 * st.tex(st.FINE, u * 2, v / 6 + seed)
    gr = np.where(t, gr * (1 - .34 * st.step(v - .52, .04)), gr)                 # две доски на ступень
    if var == "b":
        n = st.tex(st.noise((256, 256), (1.6, 26), 62), u + seed, v / np.where(t, 7, 21) + seed)
        gr = gr * (1 - .45 * np.clip((n - 1.15) / .5, 0, 1))
        j = np.abs(u - (.30 + .42 * ((q * .618) % 1)))                           # стык досок по длине
        gr = gr * (1 - .5 * np.exp(-(j / .010) ** 2) * (t | r))
    rgb = np.where((t | r)[..., None], rgb * gr[..., None], rgb)
    rgb *= np.where(t | r, sm.shadows(L), 1)[..., None]
    lab = lab.copy()
    mid, lit, dim, gapc = np.array((166., 124., 74.)), np.array((186., 146., 92.)), np.array((132., 88., 46.)), np.array((44., 24., 14.))
    S = lab == sm.SIDE
    if high:
        gapx, right = line_x((30.2, 10.), (23.6, 30.)), line_x((31.9, 13.), (28.4, 32.))
        lab[S & (sx > right) & (sy > 13)] = 0
        S = lab == sm.SIDE
        parts = [(sx - 16., 2.2, dim), (sx - 18.3, 2.2, dim * 1.12), (sx - 20.9, None, lit), (sx - gapx - .55, None, mid)]
        c = sm.paint(gapc)
        w3 = gapx - 20.9 - .15
        w4 = np.minimum(right, 32.) - gapx - .55
        for (tt, k, tone), kk in zip(parts, (2.2, 2.2, w3, w4)):
            m = (tt >= 0) & (tt < kk)
            c = np.where(m[..., None], plank(tt, sy / 32 + tone[0] * .01, tone, kk, var), c)
        m = (sx - gapx - .55 >= 0) & (w4 > 2.6)                                  # вторая косая доска там, где хватает ширины
        c = np.where((m & (sx - gapx - .55 > w4 * .52))[..., None], plank(sx - gapx - .55 - w4 * .52, sy / 32 + .3, lit * .95, w4 * .48, var), c)
    else:
        c = sm.paint(gapc)
        x_ = 16.
        for i, (k, tone) in enumerate(((2.9, dim), (2.7, mid), (3.0, dim * 1.1), (2.6, mid * .96), (2.6, lit * .94), (2.4, mid))):
            m = (sx >= x_) & (sx < x_ + k)
            c = np.where(m[..., None], plank(sx - x_, sy / 32 + i * .23, tone, k, var), c)
            x_ += k
    c = c * (1 - .42 * np.exp(-d / .9))[..., None]                              # тень под ступенями
    rgb[S] = c[S]
    if high:
        F = lab == sm.FRONT
        c = sm.paint(gapc)
        for i, (x_, k, tone) in enumerate(((0., 2.5, lit), (2.6, 2.3, mid * 1.05), (5., 2.2, mid * .98), (7.3, 2.6, mid * 1.04), (10., 2.4, lit), (12.5, 1.7, mid * .95), (14.3, 1.7, dim * 1.05))):
            m = (sx >= x_) & (sx < x_ + k)
            c = np.where(m[..., None], plank(sx - x_, sy / 32 + i * .31, tone, k, var), c)
        hole = poly([(6.7, 24.3), (8.6, 25.6), (9.6, 25.2), (12.6, 28.0), (14.9, 28.6), (14.4, 30.4), (12.4, 31.0), (12.1, 33.2), (10.4, 32.4), (9.3, 34.3), (8.5, 31.2), (7.1, 29.2)])
        e = ndi.distance_transform_edt(~hole) / N
        i_ = ndi.distance_transform_edt(hole) / N
        c = c * (1 - .45 * np.exp(-e / .35))[..., None]
        back = plank((sx * .9 + sy * .35) % 3.1, sy / 32, np.array((74., 44., 30.)), 3.1, "a") * np.clip(1.1 - i_ / 1.8, .25, 1)[..., None]
        deep = mixn(back, (15, 9, 26), np.clip((sy - 27.5) / 3, 0, 1) * .8)
        c = np.where(hole[..., None], deep, c)
        c = c * (1 - .45 * np.exp(-np.maximum(12 - v, 0) / .6))[..., None]
        rgb[F] = c[F]
    # песок у основания и кораллы - пятнами с классики
    for m, s, th, seed in ((sand, .62, .42, 71), (coral, .42, .40, 73)):
        if not m.any():
            continue
        w = up(m * 1., np.ones_like(al) * 1., s)
        on = (w > th) & INSIDE & ((lab > 0) | (m is sand))
        c = ramp(up(lum, m * 1., .5), p[m]) if m is sand else sm.paint(np.median(p[m], 0) * np.array((1.08, .92, 1.)))
        k = np.clip((w - th) / .25, 0, 1)
        c = c * (.80 + .26 * k + .05 * st.tex(st.FINE, sx / 16, sy / 16))[..., None]
        rgb = np.where(on[..., None], c, rgb)
        lab = np.where(on & (lab == 0), 1, lab)
    return rgb, lab


def mixn(a, b, t):
    return a + (np.asarray(b, float) - a) * t[..., None]


STYLES = dict(ruin=s_ruin, meat=s_meat, torn=s_torn, wreck=s_wreck)


def render(g, var):
    s, f = g["mem"][0]
    return sm.finish(g, *STYLES[g["style"]](g, classic(s, f, g["ax"]), var))


def job(a):
    i, v = a
    im = render(GROUPS[i], v)
    for s, f in GROUPS[i]["mem"]:
        im.save(OUT / v / f"{s}_{f}.png", optimize=True)


def main():
    want = sys.argv[1:]
    for v in VARIANTS:
        (OUT / v).mkdir(parents=True, exist_ok=True)
    fam = [dict(set=s, frame=f, group=i, kind=g["kind"], ax=g["ax"], mat=g["block"], style=g["style"]) for i, g in enumerate(GROUPS) for s, f in g["mem"]]
    with Pool(8) as pool:
        pool.map(job, [(i, v) for i, g in enumerate(GROUPS) if not want or g["block"] in want for v in VARIANTS], 1)
    (OUT / "family.json").write_text(json.dumps(fam, ensure_ascii=False, indent=0), encoding="utf-8")
    print("кадров", len(fam), "наборов", len({m["set"] for m in fam}), "разных", len(GROUPS), "вариантов", len(VARIANTS))


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
