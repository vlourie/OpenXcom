# -*- coding: utf-8 -*-
r"""Лестница XP-000659 и вся её семья: рисуется кодом по осям карты, без видеокарты.

Геометрия снята с классики (VILBAN 21/22): 8 одинаковых ступеней на две клетки, шаг - четверть клетки в глубину и 3 пикселя в высоту.
Кадр «низ» - ступени 0-3 и подступёнок ступени 4, кадр «верх» - ступени 4-7, спереди проход под лестницей (видны пол и стенка),
у наборов с цоколем сбоку подвальный лаз. Всё считается в общих координатах двух клеток, фактура повторяется с периодом в клетку:
стыки соседних клеток и половин совпадают сами. Подъём к -x - переворот (R-051). Цвет граней - с классики своего набора,
выщербины URBANWAR и URBAN_WASTE - разница их классики с целой сестрой. Края сглажены сверхдискретизацией (R-121). Перехлёста
(R-291) нет: под сглаженным левым краем всегда лежит непрозрачный бок соседней клетки, фон в стык не проходит (check.py).

    py -3.13 tools\hdart\tickets28\stairs.py            все кадры -> art/tickets28/t659/<вариант>/<НАБОР>_<кадр>.png, family.json
В мод ничего не ставит (сначала страница Vitali).
"""
import functools
import json
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

ROOT = Path(__file__).resolve().parents[3]
os.chdir(ROOT)
sys.path.insert(0, str(ROOT / "tools/hdart"))
import glass_alpha as ga  # noqa: E402

OUT = ROOT / "art/tickets28/t659"
K, SS = 4, 4                     # HD x4, внутри ещё x4 на сглаживание
N = K * SS
VARIANTS = ("a", "b")            # a - гладкая, как в классике; b - доски (бетон - плиты)

# (основа с целой классикой, что за кадр, материал) -> члены семьи. Кадр: low/high, зеркало - подъём к -x
Y, X = "y", "x"
GROUPS = [
    # дерево с цоколем, подъём к -y
    dict(m="wood", kind="low", ax=Y, mem="URBANLUX:21 URBAN_GOODS:21 VILBAN:21"),
    dict(m="wood", kind="high", ax=Y, mem="URBANLUX:22 URBAN_GOODS:22 VILBAN:22"),
    dict(m="wood", kind="low", ax=Y, mem="URBAN:21"),
    dict(m="wood", kind="high", ax=Y, mem="URBAN:22"),
    dict(m="wood", kind="low", ax=Y, mem="URBANWAR:21", clean="VILBAN:21"),
    dict(m="wood", kind="high", ax=Y, mem="URBANWAR:22", clean="VILBAN:22"),
    dict(m="wood", kind="low", ax=X, niche=0, mem="CULTDECOR:49 DECORLUX:48 MADDECOR:48 MADDECOR_WASTE:45 SEAMADDECOR:48 VILFRNITURE:67"),
    dict(m="wood", kind="high", ax=X, niche=0, mem="CULTDECOR:50 DECORLUX:49 MADDECOR:49 MADDECOR_WASTE:46 SEAMADDECOR:49 VILFRNITURE:68"),
    dict(m="stone", kind="low", ax=Y, mem="SEAURBANDIO:21"),
    dict(m="stone", kind="high", ax=Y, mem="SEAURBANDIO:22"),
    # бетон с оштукатуренным боком, без цоколя
    dict(m="stone", kind="low", ax=Y, plinth=0, mem="CORP:51"),
    dict(m="stone", kind="low", ax=Y, plinth=0, mem="CYBERWAREAN:21 DAWNURBAN:48 METRO1:21"),
    dict(m="stone", kind="low", ax=Y, plinth=0, mem="DUSKURBAN:48 URBAN_GOODS:48"),
    dict(m="stone", kind="high", ax=Y, plinth=0, mem="CORP:52 CYBERWAREAN:22 DAWNURBAN:49 DUSKURBAN:49 METRO1:22 URBAN_GOODS:49"),
    dict(m="stone", kind="low", ax=X, plinth=0, mem="CYBERWAREAN:27 DAWNURBAN:55"),
    dict(m="stone", kind="low", ax=X, plinth=0, mem="CORP:55 DUSKURBAN:55 METRO1:27 URBAN_GOODS:55"),
    dict(m="stone", kind="high", ax=X, plinth=0, mem="CORP:56 CYBERWAREAN:28 DAWNURBAN:56 DUSKURBAN:56 METRO1:28 URBAN_GOODS:56"),
    dict(m="stone", kind="low", ax=Y, plinth=0, mem="URBAN:48"),
    dict(m="stone", kind="high", ax=Y, plinth=0, mem="URBAN:49"),
    dict(m="stone", kind="low", ax=X, plinth=0, mem="URBAN:55"),
    dict(m="stone", kind="high", ax=X, plinth=0, mem="URBAN:56"),
    dict(m="stone", kind="low", ax=Y, plinth=0, mem="SEAURBANDIO:48"),
    dict(m="stone", kind="high", ax=Y, plinth=0, mem="SEAURBANDIO:49"),
    dict(m="stone", kind="low", ax=X, plinth=0, mem="SEAURBANDIO:55"),
    dict(m="stone", kind="high", ax=X, plinth=0, mem="SEAURBANDIO:56"),
    dict(m="stone", kind="low", ax=Y, plinth=0, mem="URBANWAR:48", clean="CORP:51"),
    dict(m="stone", kind="high", ax=Y, plinth=0, mem="URBANWAR:49 URBAN_WASTE:49 URBAN_WASTE_WALLS:43", clean="CORP:52"),
    dict(m="stone", kind="low", ax=X, plinth=0, mem="URBANWAR:55", clean="CORP:55"),
    dict(m="stone", kind="high", ax=X, plinth=0, mem="URBANWAR:56", clean="CORP:56"),
    # классика этих двух сдвинута на пиксель вбок (dx - на сколько вернуть)
    dict(m="stone", kind="low", ax=Y, plinth=0, mem="URBAN_WASTE:48 URBAN_WASTE_WALLS:42", clean="CORP:51", dx=1),
    dict(m="stone", kind="low", ax=X, plinth=0, mem="URBAN_WASTE:55 URBAN_WASTE_WALLS:49", clean="CORP:55"),
    dict(m="stone", kind="high", ax=X, plinth=0, mem="URBAN_WASTE:56 URBAN_WASTE_WALLS:50", clean="CORP:56", dx=-1),
]
for g in GROUPS:
    g["mem"] = [(m.split(":")[0], int(m.split(":")[1])) for m in g["mem"].split()]
    g.setdefault("plinth", 1)
    g.setdefault("niche", 1 if g["plinth"] and g["kind"] == "high" else 0)
    g.setdefault("clean", None)
    g.setdefault("dx", 0)

TREAD, RISER, SIDE, RIM, PLINTH, FRAME, HWALL, HFLOOR, NWALL, NFLOOR = range(1, 11)
PLH, PLR = 4.0, 5.0              # цоколь: тёмное до 4 пикселей классики, светлая кромка до 5
LIPH = 0.55                      # толщина светлой кромки ступени, пиксели классики

sheets = {}


def classic(s, f, dx=0):
    """кадр классики RGBA float, dx - сдвиг вправо на столько пикселей"""
    if s not in sheets:
        sheets[s] = ga.SetSheet(s)
    S = sheets[s]
    fr = S.frame(f)
    op = S.opaque(fr)
    a = np.dstack([np.where(op[..., None], S.pal[fr], 0), op * 255.0]).astype(float)
    if dx:
        b = np.zeros_like(a)
        if dx > 0:
            b[:, dx:] = a[:, :-dx]
            b[:, :dx] = a[:, :1]
        else:
            b[:, :dx] = a[:, -dx:]
            b[:, dx:] = a[:, -1:]
        a = b
    return a


# ---------------------------------------------------------------- фактуры, период 1 клетка
def noise(shape, sigma, seed):
    r = np.random.default_rng(seed).normal(size=shape)
    r = ndi.gaussian_filter(r, sigma, mode="wrap")
    return r / r.std()


TEX = 256                        # отсчётов на клетку
GRAIN = .55 * noise((TEX, TEX), (1.1, 34), 1) + .35 * noise((TEX, TEX), (3.2, 60), 2) + .25 * noise((TEX, TEX), (.7, 9), 3)
ROUGH = .5 * noise((TEX, TEX), 1.3, 4) + .5 * noise((TEX, TEX), 5, 5) + .6 * noise((TEX, TEX), 18, 6)
FINE = noise((TEX, TEX), .9, 7)


def tex(t, u, v):
    """u вдоль волокон, v поперёк, обе в долях клетки; ближайший отсчёт - дальше всё равно усредняется"""
    return t[(np.floor(v * TEX).astype(int)) % TEX, (np.floor(u * TEX).astype(int)) % TEX]


def step(d, w):
    """1 внутри полосы шириной w вокруг d == 0, края мягкие"""
    return np.clip(1.5 - np.abs(d) / w, 0, 1)


# ---------------------------------------------------------------- рисунок
sy, sx = np.mgrid[0:40 * N, 0:32 * N]
sx = (sx + .5) / N               # экран, пиксели классики
sy = (sy + .5) / N


@functools.lru_cache(None)
def draw(kind, plinth, niche, variant, mat):
    """-> метка грани, множитель яркости, где перехватывает «верх» цвета (торцы досок) - всё в сетке N на пиксель классики"""
    lab = np.zeros(sx.shape, np.uint8)
    lum = np.ones(sx.shape)
    wood, boards = mat == "wood", variant == "b"
    y0 = 1 if kind == "low" else 0
    # общие координаты двух клеток: Y от 0 (верх лестницы) до 2 (низ); экран этой клетки: y = Y - y0

    # бок: плоскость x = 1
    ys = (32 - sx) / 16          # 0..1
    Ys = ys + y0
    hs = 24 + 8 * (1 + ys) - sy  # высота в точке бока
    k = np.clip(np.floor((2 - Ys) * 4), 0, 7)
    top = 3 * (k + 1)
    side = (sx >= 16) & (hs <= top) & (hs >= 0)
    lab[side] = SIDE
    if wood and boards:          # вертикальные доски, 6 на клетку
        p = ys * 6
        b = np.floor(p)
        l = 1 + .045 * tex(GRAIN, hs / 24 + b * .37, ys * .9 + b * .13) + .05 * np.sin(b * 2.4 + 1)
        l *= 1 - .34 * step(((p + .5) % 1 - .5), .055)
    elif wood:
        l = 1 + .028 * tex(GRAIN, hs / 24, ys) + .012 * tex(ROUGH, ys, hs / 24)
    elif boards:                 # крупные блоки: 2 ряда на высоту половины, шов тонкий
        r = np.floor(hs / 6)
        l = 1 + .03 * tex(ROUGH, ys, hs / 18) + .02 * tex(FINE, ys, hs / 18)
        l *= 1 - .13 * step((hs + 3) % 6 - 3, .22)
        l *= 1 - .13 * step(((ys * 2 + .5 * (r % 2) + .5) % 1 - .5) * 8, .22)
    else:
        l = 1 + .026 * tex(ROUGH, ys, hs / 18) + .018 * tex(FINE, ys, hs / 18)
    d = top - hs                 # расстояние до верха бока
    l = l * (1 - .10 * np.exp(-np.maximum(d - (LIPH if boards else 0), 0) / .5))
    lum = np.where(side, l, lum)
    if plinth:
        pl = side & (hs < PLR)
        lab[pl] = RIM
        lum = np.where(pl, 1 + .05 * tex(ROUGH, ys, hs / 18), lum)
        pl = side & (hs < PLH)
        lab[pl] = PLINTH
        lum = np.where(pl, (1 + .07 * tex(ROUGH, ys, hs / 18 + .3) + .04 * tex(FINE, ys, hs / 18))
                       * (1 - .14 * np.exp(-(PLH - hs) / .5)) * (1 - .25 * step((ys * 2 + .5) % 1 - .5, .03) * boards), lum)
    # торец ступени на боку; у гладкой с цоколем - только у первой ступени и тоньше: без него тёмный цоколь подмешивался
    # в сглаженный край соседней клетки ниткой на стыке
    e = side & (d <= (LIPH if boards else .4)) & (boards or (bool(plinth) & (top == 3)))
    lab[e] = TREAD
    lum = np.where(e, .93 + .03 * tex(FINE, ys * 3, hs / 6), lum)
    if niche:                    # подвальный лаз: x экрана 22..28, от цоколя вверх 7 пикселей
        n = side & (sx > 22) & (sx < 28) & (hs > PLR - .6) & (hs < PLR + 6.6)
        # внутри видны пол (от нижнего края вглубь, влево вверх) и стенка справа; граница - диагональ, как в классике
        dv = (sx - 22) * .5 + 25.2 - sy
        fl = n & (dv < 0)
        lab[n] = NWALL
        lum = np.where(n, (.80 + .32 * np.clip((hs - PLR) / 6.6, 0, 1)) * (1 - .22 * np.clip((sx - 26.4) / 1.6, 0, 1))
                       * (1 + .04 * tex(GRAIN, ys, hs / 24)), lum)
        lab[fl] = NFLOOR
        lum = np.where(fl, (.86 + .20 * np.exp(-((sx - 23.8) ** 2 + (sy - 30.4) ** 2) / 6)) * (1 + .04 * tex(ROUGH, ys, hs / 18)), lum)
        lum = np.where(n, lum * (1 - .55 * np.exp(-(PLR + 6.6 - hs) / .30)) * (1 - .45 * np.exp(-(sx - 22) / .30)), lum)
        lum = np.where(n, lum * (1 - .30 * np.exp(-np.abs(dv) / .22)), lum)
        # рама лаза
        fr = side & ~n & (sx > 21.3) & (sx < 28.7) & (hs > PLR) & (hs < PLR + 7.5)
        lum = np.where(fr, 1.10 + .03 * tex(FINE, ys * 3, hs / 6), lum)
        lum = np.where(fr & (hs > PLR + 7.2), 1.18, lum)

    # проход под верхней половиной: плоскость y = 1 этой клетки
    xf = sx / 16                 # x на плоскости y = 1: экран x = 16 + 16(x - 1)
    hf = 24 + 8 * (xf + 1) - sy
    if kind == "high":
        f = (sx < 16) & (hf >= 0) & (hf < 15)
        lab[f] = FRAME
        lum = np.where(f, (1 + .05 * tex(GRAIN, xf, hf / 24)) * (1 + .18 * (hf > 14.75) - .22 * (hf < .25)), lum)
        f = (sx > .9) & (sx < 15.1) & (hf > 1) & (hf < 14)
        # пол: параллелограмм от нижнего края вглубь; стенка x = 0 над ним
        back = 32 - sx / 2       # ребро «пол - левая стенка»
        fl = f & (sy > back)
        lab[f] = HWALL
        lum = np.where(f, (1 + .06 * tex(GRAIN, hf / 24, xf)) * (.80 + .35 * np.clip((sy - 16) / 16, 0, 1)), lum)
        lab[fl] = HFLOOR
        u, v = (sx - 16) / 32 + (sy - 24) / 16, (sy - 24) / 16 - (sx - 16) / 32
        q = v * 4 if boards else v * 2
        lum = np.where(fl, (.72 + .42 * np.clip(v, 0, 1)) * (1 + .06 * tex(GRAIN, u, v))
                       * (1 - .30 * step((q + .5) % 1 - .5, .05) * wood), lum)
        lum = np.where(f, lum * (1 - .45 * np.exp(-(14 - hf) / .5)) * (1 - .35 * np.exp(-(sx - .9) / .4)), lum)
        lum = np.where(f, lum * (1 - .22 * np.exp(-np.abs(sy - back) / .35)), lum)

    # ступени: подступёнок, проступь, кромка
    ks = range(0, 5) if kind == "low" else range(4, 8)
    for q in reversed(list(ks)):
        yr = 2 - q / 4 - y0      # плоскость подступёнка в клетке
        h0, h1 = 3 * q, 3 * (q + 1)
        # экран: sx = 16 + 16(x - y), sy = 24 + 8(x + y) - h
        x = (sx - 16) / 16 + yr
        h = 24 + 8 * (x + yr) - sy
        inx = (x >= 0) & (x < 1)
        if not (kind == "high" and q == 4):
            r = inx & (h >= h0) & (h <= h1)
            t = (h - h0) / 3
            l = .97 + .08 * np.clip(t, 0, 1)
            if wood:
                l = l * (1 + (.05 if boards else .035) * tex(GRAIN, x, t / 8 + q * .173))
            else:
                l = l * (1 + .032 * tex(ROUGH, x, t / 6 + q * .173) + .02 * tex(FINE, x, t / 6 + q * .11))
            l = l * (1 - .34 * np.exp(-np.maximum(h1 - LIPH - h, 0) / .55)) * (1 - .16 * np.exp(-(h - h0) / .35))
            lab[r] = RISER
            lum = np.where(r, l, lum)
        # проступь: h = h1, y от yr - 1/4 до yr
        a = (sx - 16) / 16
        b = (sy - 24 + h1) / 8
        xt, yt = (a + b) / 2, (b - a) / 2
        dep = (yr - yt) * 4          # 0 у края, 1 у следующего подступёнка
        back = yr - .25 if (kind == "low" and q < 4) or kind == "high" else 1 - y0 - .0
        t = (xt >= 0) & (xt < 1) & (yt <= yr) & (yt >= back)
        l = 1.03 - .05 * dep
        if wood and boards:      # две доски на ступень
            nb = np.floor(np.clip(dep, 0, .999) * 2)
            l = l * (1 + .055 * tex(GRAIN, xt + nb * .31 + q * .17, dep / 8 + nb * .21 + q * .137) + .035 * (nb - .5) * (1 if q % 2 else -1))
            l = l * (1 - .36 * step(dep - .52, .035))
        elif wood:
            l = l * (1 + .04 * tex(GRAIN, xt + q * .17, dep / 8 + q * .137))
        elif boards:             # плиты по полклетки, шов вразбежку
            l = l * (1 + .035 * tex(ROUGH, xt, dep / 6 + q * .137) + .025 * tex(FINE, xt, dep / 6 + q * .11))
            l = l * (1 - .30 * step(((xt * 2 + .5 * (q % 2)) + .5) % 1 - .5, .016))
        else:
            l = l * (1 + .035 * tex(ROUGH, xt, dep / 6 + q * .137) + .025 * tex(FINE, xt, dep / 6 + q * .11))
        l = l * (1 - .20 * np.exp(-np.maximum(1 - dep, 0) / .10) * (q < 7)) * (1 + .13 * np.exp(-np.maximum(dep, 0) / .05))
        lab[t] = TREAD
        lum = np.where(t, l, lum)
        # кромка ступени: верх подступёнка, светлая полоса (у «верха» она же закрывает раму прохода под стыком с «низом»)
        e = inx & (h <= h1) & (h >= h1 - LIPH)
        lab[e] = TREAD
        lum = np.where(e, .87 + .03 * tex(GRAIN if wood else FINE, x, q * .3), lum)
    return lab, lum


def down(a, n):
    s = a.shape
    return a.reshape(s[0] // n, n, s[1] // n, n, -1).mean((1, 3))


JX, JY = noise(sx.shape, N * .5, 11), noise(sx.shape, N * .5, 12)


def face_colors(cl, lab):
    """цвет грани - самый частый цвет классики там, где грань занимает пиксель почти целиком"""
    cov = {}
    for t in np.unique(lab[lab > 0]):
        cov[int(t)] = down((lab == t).astype(float), N)[..., 0]
    out = {}
    for t, c in cov.items():
        for th in (.9, .75, .6, .45, .3, .1):
            m = (c >= th) & (cl[..., 3] > 0)
            if m.sum() >= (3 if th > .3 else 1):
                break
        px = cl[m][:, :3]
        u, n = np.unique(px, axis=0, return_counts=True)
        out[t] = u[n.argmax()] if n.max() > 1 and t not in (RIM, NFLOOR, NWALL) else np.median(px, 0)
    return out


def render(g, variant):
    s, f = g["mem"][0]
    lab, lum = draw(g["kind"], g["plinth"], g["niche"], variant, g["m"])
    # цвета мерим по меткам гладкого рисунка: торцы досок на боку не должны красить пробу
    lab0 = lab if variant == "a" else draw(g["kind"], g["plinth"], g["niche"], "a", g["m"])[0]
    base = g["clean"] or "%s:%d" % (s, f)
    cl = classic(base.split(":")[0], int(base.split(":")[1]))
    if g["ax"] == X:
        cl = cl[:, ::-1]
    col = face_colors(cl, lab0)
    lut = np.zeros((11, 3))
    for t, c in col.items():
        lut[t] = c
    rgb = lut[lab] * lum[..., None]
    if g["clean"]:               # выщербины: их классика минус целая сестра, вытянуто на x4 и чуть разбито шумом
        w = classic(s, f, g["dx"])
        if g["ax"] == X:
            w = w[:, ::-1]
        d = np.where(((w[..., 3] > 0) & (cl[..., 3] > 0))[..., None], w[..., :3] - cl[..., :3], 0)
        d[np.abs(d).max(-1) > 70] = 0                    # одиночные чужие пиксели (тёмная точка у верха)
        jx, jy = sx - .5 + .30 * JX, sy - .5 + .22 * JY
        dd = np.dstack([ndi.map_coordinates(ndi.gaussian_filter(d[..., c], (.45, .8)), [jy, jx], order=3, mode="nearest") for c in range(3)])
        rgb = rgb + dd * (lab > 0)[..., None]
    rgb = np.clip(rgb, 0, 255)
    a = (lab > 0).astype(float)
    al = down(a, SS)[..., 0]
    c = down(rgb * a[..., None], SS) / np.maximum(al, 1e-6)[..., None]
    out = np.dstack([np.where(al[..., None] > 0, c, 0), al * 255])
    out = np.clip(np.rint(out), 0, 255).astype(np.uint8)
    if g["ax"] == X:
        out = out[:, ::-1]
    return Image.fromarray(np.ascontiguousarray(out), "RGBA"), col


def main():
    fam = []
    for v in VARIANTS:
        d = OUT / v
        d.mkdir(parents=True, exist_ok=True)
        for i, g in enumerate(GROUPS):
            im, col = render(g, v)
            for s, f in g["mem"]:
                im.save(d / f"{s}_{f}.png", optimize=True)
                if v == "a":
                    fam.append(dict(set=s, frame=f, group=i, kind=g["kind"], ax=g["ax"], mat=g["m"]))
    (OUT / "family.json").write_text(json.dumps(fam, ensure_ascii=False, indent=0), encoding="utf-8")
    print("кадров", len(fam), "наборов", len({m["set"] for m in fam}), "разных", len(GROUPS), "вариантов", len(VARIANTS))


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
