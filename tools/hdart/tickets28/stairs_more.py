# -*- coding: utf-8 -*-
r"""Остальные лестницы игры (Vitali 25.12: «остальные лестницы: рисовать») тем же способом, что stairs.py: по осям карты, без видеокарты.

Разметка та же: подъём на этаж за две клетки, 4 ступени на клетку (COMMERCE_MAG и URBANLUX - 5). Отличается отделка: гладкие
(базы, пещеры), амбары, культ, неон, тёмный бетон 40К и он же в снегу, порт, церковь и белые базы, металл. Цвета - с классики
своего кадра: по строкам ступени (4 на проступь, 3 на подступёнок) и самый частый цвет бока.

    py -3.13 tools\hdart\tickets28\stairs_more.py       все кадры -> art/tickets28/more/<a|b>/<НАБОР>_<кадр>.png, family.json
В мод ничего не ставит (сначала страница Vitali).
"""
import functools
import json
import sys

import numpy as np
from PIL import Image

import stairs as st

OUT = st.ROOT / "art/tickets28/more"
VARIANTS = ("a", "b")
N, SS = st.N, st.SS
sx, sy = st.sx, st.sy
Y, X = "y", "x"
TREAD, RISER, SIDE, FRONT = 1, 2, 3, 4
LINTEL = 11.3                    # сквозной проём не доходит до ступени: в сглаженный стык с «низом» не должен проходить фон (R-291)


def fam4(style, low_y, high_y, low_x, high_x, **kw):
    """четыре кадра одной лестницы: списки "НАБОР:кадр" через пробел, пустой - кадра нет"""
    return [dict(style=style, kind=k, ax=a, mem=m, **kw)
            for k, a, m in (("low", Y, low_y), ("high", Y, high_y), ("low", X, low_x), ("high", X, high_x)) if m]


def cave(sets, mat="stone", block="base"):
    """порядок кадров в наборах: низ-y, верх-y, верх-x, низ-x; первый кадр у каждого набора свой"""
    it = [(s.split(":")[0], [int(v) for v in s.split(":")[1].split(",")]) for s in sets.split()]
    j = [" ".join("%s:%d" % (s, f[i] if len(f) > 1 else f[0] + i) for s, f in it) for i in range(4)]
    return fam4("plain", j[0], j[1], j[3], j[2], mat=mat, block=block)


GROUPS = [
    *cave("A_FRN:37 CAVEBROWN:28", "wood", "brown"),
    *cave("CAVEBONE:28 COMMERCE:46,47,54,53 IDT_HUMAN:26 SIBERIABASE:26 XBASE1_AMB:26 XBASE1_NTR:26"),
    *cave("XBASE1:26"), *cave("U_FRN:37"), *cave("CAVEAQUA:28"), *cave("CAVEBLACK:28"), *cave("CAVEDOOM:28"),
    *cave("CAVEMARS:28"), *cave("CAVEPINK:28"), *cave("CAVERED:28 CRYPTEK2:21"),
    *fam4("plain", "COMMERCE_MAG:46 URBANLUX:48", "COMMERCE_MAG:47 URBANLUX:49", "COMMERCE_MAG:53 URBANLUX:55",
          "COMMERCE_MAG:54 URBANLUX:56", mat="stone", block="mag", n=5, x0=.125),
    *fam4("barn", "BARN:15 BOAT_XPZ:18 IDT_BARNFLOOR:15 IDT_SNOWBARN:15", "BARN:16 BOAT_XPZ:19 IDT_BARNFLOOR:16 IDT_SNOWBARN:16",
          "IDT_SNOWVILBAN:21", "IDT_SNOWVILBAN:22", block="barn"),
    *fam4("barn", "BARN_GROX:15", "BARN_GROX:16", "", "", block="barn"),
    *fam4("barn", "BARN_PP:15", "BARN_PP:16", "", "", block="barn"),
    *fam4("neon", "BARN_VR:15", "BARN_VR:16", "", "", block="neon"),
    *fam4("gold", "CULTAN:21 ACHURCH3:0", "CULTAN:22 ACHURCH3:1", "", "", block="cult"),
    *fam4("carpet", "CULTAN:48 U_FRNCHURCH:37", "CULTAN:49 U_FRNCHURCH:38", "CULTAN:55 U_FRNCHURCH:40", "CULTAN:56 U_FRNCHURCH:39", block="cult"),
    *fam4("dark", "URBAN40K:49 URBAN40K2MOON:49 MUCONCRETE:18", "URBAN40K:50 URBAN40K2MOON:50 MUCONCRETE:19",
          "URBAN40K:55 URBAN40K2MOON:59 MUCONCRETE:23", "URBAN40K:56 URBAN40K2MOON:60 MUCONCRETE:22", block="k40"),
    *fam4("snow", "URBAN40KN1:49", "URBAN40KN1:50", "URBAN40KN1:55", "URBAN40KN1:56", block="k40"),
    *fam4("curb", "PORTROADS:20", "PORTROADS:21", "PORTROADS:23", "PORTROADS:22", block="port"),
    *fam4("block", "ACHURCH:31", "ACHURCH:32", "ACHURCH:35", "ACHURCH:36", block="church"),
    *fam4("block", "WHITEBASES05:30", "WHITEBASES05:31", "WHITEBASES05:32", "WHITEBASES05:33", block="church"),
    *fam4("block", "THULBASES05:30", "THULBASES05:31", "THULBASES05:32", "THULBASES05:33", block="church", brick=1),
    *fam4("metal", "LAM_FRN:7 USOINT1:30", "LAM_FRN:8 USOINT1:32", "LAM_FRN:10 USOINT1:34", "LAM_FRN:9 USOINT1:35", block="metal"),
    *fam4("metal", "XB1BR:26 XBR1NEUTRAL:25", "XB1BR:27 XBR1NEUTRAL:26", "XB1BR:29 XBR1NEUTRAL:28", "XB1BR:28 XBR1NEUTRAL:27", block="metal"),
    *fam4("strip", "UAC_DECOR_V:29", "", "UAC_DECOR_V:32", "", block="strip"),
]
for g in GROUPS:
    g["mem"] = [(m.split(":")[0], int(m.split(":")[1])) for m in g["mem"].split()]
    for k, v in dict(mat="stone", n=4, x0=0., brick=0, dx=0).items():
        g.setdefault(k, v)


# ---------------------------------------------------------------- разметка: какая грань и где на ней точка
@functools.lru_cache(None)
def geom(kind, n, x0, topriser):
    """lab; u - вдоль ступени (бок: ys, перед: xf); v - у проступи глубина от кромки 0..1, у подступёнка 0..3 сверху вниз,
    у бока и переда высота над полом в пикселях; q - номер ступени; d - на боку расстояние до верха"""
    r = 12 / n
    y0 = 1 if kind == "low" else 0
    lab = np.zeros(sx.shape, np.uint8)
    u, v, d = (np.zeros(sx.shape) for _ in range(3))
    q_ = np.zeros(sx.shape, int)
    ys = (32 - sx) / 16
    hs = 24 + 8 * (1 + ys) - sy
    k = np.clip(np.floor((2 - ys - y0) * n), 0, 2 * n - 1)
    m = (sx >= 16) & (hs >= 0) & (hs <= r * (k + 1))
    lab[m], u[m], v[m], q_[m], d[m] = SIDE, ys[m], hs[m], k[m], (r * (k + 1) - hs)[m]
    xf = sx / 16
    hf = 24 + 8 * (xf + 1) - sy
    if kind == "high":
        m = (sx < 16) & (xf >= x0) & (hf >= 0) & (hf < 12)
        lab[m], u[m], v[m] = FRONT, xf[m], hf[m]
    last = n + 1 if kind == "low" and topriser else n
    for q in reversed(range(0 if y0 else n, last if y0 else 2 * n)):
        yr = 2 - q / n - y0
        h0, h1 = r * q, r * (q + 1)
        x = (sx - 16) / 16 + yr
        h = 24 + 8 * (x + yr) - sy
        m = (x >= x0) & (x < 1) & (h >= h0) & (h <= h1)
        lab[m], u[m], v[m], q_[m] = RISER, x[m], (h1 - h)[m] * 3 / r, q
        a, b = (sx - 16) / 16, (sy - 24 + h1) / 8
        xt, yt = (a + b) / 2, (b - a) / 2
        dep = (yr - yt) * n
        m = (xt >= x0) & (xt < 1) & (dep >= 0) & (dep <= (1 if q < n or not y0 else 0))
        lab[m], u[m], v[m], q_[m] = TREAD, xt[m], dep[m], q
    return lab, u, v, q_, d


def scr(x, y, h):
    return 16 + 16 * (x - y), 24 + 8 * (x + y) - h


def seg(p, q):
    """расстояние до отрезка между точками клетки (x, y, h), пиксели классики"""
    (ax, ay), (bx, by) = scr(*p), scr(*q)
    vx, vy = bx - ax, by - ay
    t = np.clip(((sx - ax) * vx + (sy - ay) * vy) / max(vx * vx + vy * vy, 1e-9), 0, 1)
    return np.hypot(sx - ax - t * vx, sy - ay - t * vy)


def sm(d, w=.12):
    """мягкая ступенька: 0 при d < 0, 1 при d > 0"""
    return np.clip(d / w + .5, 0, 1)


def mix(a, b, t):
    return a + (np.asarray(b, float) - a) * t[..., None]


def paint(col):
    return np.broadcast_to(np.asarray(col, float), sx.shape + (3,)).copy()


# ---------------------------------------------------------------- цвета с классики
def rows(cl, g):
    """7 строк ступени: 4 проступь (от задней кромки), 3 подступёнок (сверху вниз) - медиана середины по всем ступеням кадра"""
    lab, u, v, q, _ = (a[N // 2::N, N // 2::N] for a in geom(g["kind"], g["n"], g["x0"], False))
    ok = (cl[..., 3] > 0) & (u > .2) & (u < .8) & (q != (0 if g["kind"] == "low" else 2 * g["n"] - 1))
    out = []
    for i in range(7):
        m = ok & ((lab == TREAD) & (np.floor((1 - v) * 4) == i) if i < 4 else (lab == RISER) & (np.floor(v) == i - 4))
        out.append(np.median(cl[m][:, :3], 0))
    return np.array(out)


def modes(cl, g, t, k=1):
    """k самых частых цветов классики на грани t"""
    lab = geom(g["kind"], g["n"], g["x0"], False)[0]
    m = (st.down((lab == t).astype(float), N)[..., 0] > .9) & (cl[..., 3] > 0)
    c, n = np.unique(cl[m][:, :3], axis=0, return_counts=True)
    return c[n.argsort()[::-1][:k]]


def shade_steps(rgb, L, R, crisp=()):
    """проступь и подступёнок полосами по строкам классики; crisp - номера строк, которые остаются чёткой линией"""
    lab, u, v, q, _ = L
    p = np.where(lab == TREAD, (1 - v) * 4, 4 + v)             # 0..7 сверху вниз на экране
    base = R.copy()
    for i in crisp:                                            # под чёткой линией - цвет соседа той же грани
        base[i] = R[i - 1 if i not in (0, 4) else i + 1]
    a = np.dstack([np.interp(p, np.arange(4) + .5, base[:4, c]) for c in range(3)])
    b = np.dstack([np.interp(p, np.arange(3) + 4.5, base[4:, c]) for c in range(3)])
    s = np.where((lab == TREAD)[..., None], a, b)
    for i in crisp:
        s = mix(s, R[i], sm(p - i, .16) * sm(i + 1 - p, .16))
    m = (lab == TREAD) | (lab == RISER)
    rgb[m] = s[m]


def grain(L, var, k=1.):
    """шероховатость: ступени - вдоль себя, бок и перед - по своей плоскости"""
    lab, u, v, q, _ = L
    vv = np.where(np.isin(lab, (SIDE, FRONT)), v / 18, v / 8 + q * .137)
    t = .034 * st.tex(st.ROUGH, u, vv) + .022 * st.tex(st.FINE, u, vv)
    return 1 + k * t * (1.35 if var == "b" else 1)


def shadows(L):
    """тень под носиком ступени, затемнение у задней кромки проступи и под ступенями на боку"""
    lab, u, v, q, d = L
    s = np.ones(sx.shape)
    s = np.where(lab == RISER, 1 - .16 * np.exp(-v / .35) - .10 * np.exp(-(3 - v) / .3), s)
    s = np.where(lab == TREAD, 1 - .16 * np.exp(-(1 - v) / .10) + .10 * np.exp(-v / .05), s)
    return np.where(lab == SIDE, 1 - .10 * np.exp(-d / .5), s)


def joints(rgb, m, d, w=.2, k=.62, hi=.10):
    """шов кладки: тёмная линия и светлая фаска рядом (d - расстояние со знаком)"""
    s = 1 - (1 - k) * np.exp(-(d / w) ** 2) + hi * np.exp(-((d - 2.2 * w) / w) ** 2)
    rgb[m] *= s[m][..., None]


def slab(u, q, k=2):
    """расстояние до шва плит, k на клетку, вразбежку по рядам"""
    return (((u * k + .5 * (q % 2)) + .5) % 1 - .5) * 16 / k


def course(rgb, m, u, v, k=.82, hi=.07):
    """кладка блоками: ряд 6 пикселей, блок полклетки"""
    joints(rgb, m, (v + 3) % 6 - 3, .2, k, hi)
    joints(rgb, m, slab(u, np.floor(v / 6)), .2, k, hi)


def passage(rgb, L, wall, floor, line=None, frame=None):
    """проход под верхней половиной: стенка, пол и ребро между ними"""
    lab, u, v, *_ = L
    f = lab == FRONT
    back = sy - (32 - sx / 2)                                  # > 0 - пол
    w = paint(wall) * (.85 + .3 * np.clip((sy - 16) / 16, 0, 1))[..., None]
    fl = paint(floor) * (.85 + .3 * np.clip((sy - 24) / 12, 0, 1))[..., None]
    c = mix(w, fl, sm(back, .2))
    c = c * (1 - .4 * np.exp(-(12 - v) / .6))[..., None]
    if line is not None:
        c = mix(c, line, .8 * np.exp(-(back / .55) ** 2))
    if frame is not None:
        c = mix(c, frame, np.maximum(1 - sm(u * 16 - .9), 1 - sm(15.1 - u * 16)))
    rgb[f] = c[f]


# ---------------------------------------------------------------- отделки; каждая -> rgb, метки (0 - прозрачно)
def s_plain(g, cl, var):
    """пять ступеней на клетку, светлый камень (COMMERCE_MAG, URBANLUX)"""
    L = geom(g["kind"], g["n"], g["x0"], False)
    lab, u, v, q, d = L
    px = cl[cl[..., 3] > 0][:, :3]
    tread = px[px.sum(1) > 540].mean(0)
    dark = np.array((48., 44., 49.)) if g["ax"] == X else np.array((142., 116., 101.))
    rgb = paint(modes(cl, g, SIDE)[0])
    rgb[lab == TREAD] = tread
    rgb[lab == RISER] = dark
    rgb = mix(rgb, tread * .93, ((lab == RISER) * (1 - sm(v - .55, .1))).astype(float))
    if g["kind"] == "high":
        if g["ax"] == Y:                                       # проём насквозь: видна только внутренняя стенка
            wall = modes(cl, g, FRONT)[0]
            passage(rgb, L, wall, wall)
            lab = lab.copy()
            lab[(lab == FRONT) & (sy > 33.8 - sx / 2) & (v < LINTEL)] = 0
            rgb[(lab == FRONT) & (u < g["x0"] + .055)] = (16, 13, 20)
        else:
            rgb[lab == FRONT] = modes(cl, g, FRONT)[0]
    if var == "b":
        joints(rgb, lab == TREAD, slab(u, q), .16, .72)
        course(rgb, lab == SIDE, u, v, .84, .05)
        course(rgb, (lab == FRONT) & (g["ax"] == X), u, v, .84, .05)
    return rgb * (grain(L, var) * shadows(L))[..., None], lab


def s_gold(g, cl, var):
    """фиолетовые ступени с двумя золотыми полосами"""
    L = geom(g["kind"], 4, 0., True)
    lab, u, v, q, d = L
    R = rows(cl, g)
    rgb = paint(modes(cl, g, SIDE)[0])
    shade_steps(rgb, L, R, crisp=(3,))
    x16 = u * 16
    if var == "b":
        joints(rgb, lab == TREAD, x16 - 8, .16, .72)
        course(rgb, lab == SIDE, u, v)
    for c in (2., 14.):
        w = sm(1. - np.abs(x16 - c), .12)
        e = np.exp(-((np.abs(x16 - c) - 1.) / .18) ** 2)       # тёмный кант по краям полосы
        gold = np.where((lab == TREAD)[..., None], (168., 132., 54.), (124., 93., 37.)) * (1 + .13 * np.exp(-((x16 - c + .55) / .3) ** 2))[..., None]
        t = (lab == TREAD) | (lab == RISER)
        rgb = np.where(t[..., None], mix(rgb * (1 - .35 * e)[..., None], gold, w), rgb)
    if g["kind"] == "high":
        passage(rgb, L, (15, 12, 19), (24, 21, 28), line=R[4], frame=(52, 40, 76))
    return rgb * (grain(L, var) * shadows(L))[..., None], lab


def marble(c0, c1, u, v, var, seed=0.):
    t = .55 * st.tex(st.ROUGH, u + seed, v) + .45 * st.tex(st.GRAIN, v + seed, u)
    return mix(paint(c0), c1, np.clip(t * (.75 if var == "b" else .4) + .32, 0, 1))


def s_carpet(g, cl, var):
    """ступени с красной кромкой, под ней золотой кант; подступёнок и бок - пёстрый мрамор"""
    L = geom(g["kind"], 4, 0., True)
    lab, u, v, q, d = L
    side = modes(cl, g, SIDE, 2)
    ris = ((195., 167., 110.), (220., 164., 138.)) if g["ax"] == Y else ((92., 65., 64.), (124., 82., 43.))
    rgb = marble(side[0], side[1], u, v / 24, var)
    if var == "b":
        course(rgb, lab == SIDE, u, v, .80, .08)
    c = marble(ris[0], ris[1], u, v / 12 + q * .173, var, .3) * (.95 + .02 * v)[..., None]
    c = mix(c, (164, 128, 50) if g["ax"] == Y else (124, 82, 43), 1 - sm(v - .62, .12))
    rgb[lab == RISER] = c[lab == RISER]
    t = mix(paint((136, 103, 93)), (112, 82, 74), np.clip(v - .35, 0, 1) * .8)
    t = mix(t, (120, 78, 50), sm(.42 - v, .05))                # тёмная подложка кромки
    t = mix(t, (158, 26, 44), sm(.27 - v, .04))                # красная кромка
    rgb[lab == TREAD] = t[lab == TREAD]
    if g["kind"] == "high":
        a, b = ((24, 9, 5), (52, 28, 14)) if g["ax"] == Y else ((41, 20, 29), (66, 42, 44))
        passage(rgb, L, a, b, frame=side[1] * .8)
    return rgb * (grain(L, var) * shadows(L))[..., None], lab


def s_dark(g, cl, var):
    """тёмный бетон 40К, перёд глухой"""
    L = geom(g["kind"], 4, 0., False)
    lab, u, v, q, d = L
    R = rows(cl, g)
    R[1] = R[2]
    rgb = paint(modes(cl, g, SIDE)[0])
    shade_steps(rgb, L, R)
    if g["kind"] == "high":
        rgb[lab == FRONT] = modes(cl, g, FRONT)[0]
    f = np.isin(lab, (SIDE, FRONT))
    if var == "b":
        joints(rgb, lab == TREAD, slab(u, q), .16, .70)
        course(rgb, f, u, v, .78, .09)
    rgb[f] *= (1 - .22 * np.exp(-v / .45))[f][..., None]
    return rgb * (grain(L, var, 1.3) * shadows(L))[..., None], lab


def s_snow(g, cl, var):
    """та же, что dark, в снегу: снег на проступях и по верху бока, край бахромой"""
    L = geom(g["kind"], 4, 0., False)
    lab, u, v, q, d = L
    snow, blue = np.array((131., 166., 192.)), (75, 88, 135)
    rgb = paint((93, 88, 90))
    rgb[lab == RISER] = (60, 56, 60)
    edge = .24 + .035 * st.tex(st.ROUGH, u, q * .137 + .2)
    t = mix(mix(paint((104, 100, 102)), snow, sm(v - edge, .06)), (104, 112, 122), .7 * sm(v - .84, .2))
    t *= (1 + (.022 if var == "a" else .05) * st.tex(st.ROUGH, u, v / 6 + q * .21))[..., None]
    rgb[lab == TREAD] = t[lab == TREAD]
    y0 = 1 if g["kind"] == "low" else 0
    T = 9.2 - 2.8 * (u + y0) + (1.1 if var == "b" else .7) * st.tex(st.ROUGH, u, u * 0) + .35 * st.tex(st.FINE, u, v / 24)
    if var == "b":
        course(rgb, (lab == FRONT) | (lab == SIDE), u, v)
    c = mix(rgb, snow * (1 + (.018 if var == "a" else .045) * st.tex(st.ROUGH, u, v / 18))[..., None], sm(T - d, .5))
    c = c * (1 - .22 * np.exp(-np.maximum(d - T, 0) / .35) * (d > T))[..., None]
    c = mix(c, blue, sm(.8 - v, .4) * .85)
    rgb[lab == SIDE] = c[lab == SIDE]
    return rgb * (grain(L, var, .7) * np.where(lab == SIDE, 1, shadows(L)))[..., None], lab


def s_curb(g, cl, var):
    """портовая: тёмные ступени, понизу бордюр; у «верха» сбоку торец бордюра верхней площадки"""
    L = geom(g["kind"], 4, 0., False)
    lab, u, v, q, d = L
    y, high = g["ax"] == Y, g["kind"] == "high"
    rgb = paint((37, 35, 39) if y else (72, 71, 74))
    rgb[lab == TREAD] = (65, 63, 67)
    rgb[lab == RISER] = (82, 81, 84) if y else (43, 41, 45)
    rgb[lab == FRONT] = (62, 60, 64) if y else (39, 37, 41)
    f = np.isin(lab, (SIDE, FRONT))
    rgb[f] *= (1 + (.09 if var == "a" else .14) * st.tex(st.ROUGH, u, v / 14))[f][..., None]
    sd = lab == SIDE
    parts = [(f, .9, 5., 9.), (sd, 14.6, 19.4, .30)] if high else [(sd, .9, 5., .62)]
    for m, h0, h1, um in parts:
        c = np.where(sd[..., None], (180., 144., 119.) if y else (200., 167., 138.), (200., 167., 138.) if y else (180., 144., 119.))
        c = c * (1 + .05 * st.tex(st.ROUGH, u, v / 14) + .03 * st.tex(st.FINE, u, v / 14))[..., None]
        c = mix(c, (128, 97, 88), 1 - sm(h1 - v - .8, .3))     # верхняя фаска
        if var == "b":                                         # бордюрные камни
            c = c * (1 - .42 * np.exp(-(slab(u, u * 0) / .18) ** 2))[..., None]
        if um < 1:                                             # торец, где бордюр кончается
            c = mix(c, (110, 80, 74), sm(u - um + .055, .03))
        w = sm(v - h0, .15) * sm(h1 - v, .15) * sm(um - u, .02)
        if not high:
            w = w * sm(d - .25, .15)                           # уходит под ступени
        rgb[m] = mix(rgb, c, w)[m]
    rgb[f] *= (1 - .55 * sm(.9 - v, .15))[f][..., None]
    if var == "b":
        joints(rgb, lab == TREAD, slab(u, q), .16, .70)
    return rgb * (grain(L, var) * shadows(L))[..., None], lab


def s_block(g, cl, var):
    """каменные ступени со светлой кромкой, под ними косая плита, ниже кладка; в проёме деревянные косяки"""
    L = geom(g["kind"], 4, 0., False)
    lab, u, v, q, d = L
    y0 = 1 if g["kind"] == "low" else 0
    church = g["mem"][0][0] == "ACHURCH"
    R = rows(cl, g)
    R[6] = (R[5] + R[6]) / 2
    R[5] = R[4]
    s = modes(cl, g, SIDE, 6)
    wall, dark = s[0], s[s.sum(1).argmin()]
    if g["brick"]:
        wall, dark = np.array((5., 10., 104.) if g["ax"] == Y else (11., 34., 134.)), np.array((10., 8., 22.))
    rgb = paint(wall)
    shade_steps(rgb, L, R, crisp=(3,))
    if var == "b":
        joints(rgb, (lab == TREAD) | (lab == RISER), slab(u, q), .16, .70)
    m = lab == SIDE
    pitch = 12 * (2 - u - y0) - v                              # глубина под наклонной через внутренние углы ступеней
    low = pitch > .9
    if g["brick"]:
        row = np.floor(v / 4)
        dj, dv = (v + 2) % 4 - 2, slab(u, row, 3)
        tone = 1 + .16 * np.sin(np.floor(u * 3 + .5 * (row % 2) + .001) % 3 * 2.1 + row * 1.7)
    elif var == "b":
        row = np.floor((v + 5) / 6)
        dj, dv = (v + 2) % 6 - 3, slab(u, row)
        tone = 1 + .06 * np.sin(np.floor(u * 2 + .5 * (row % 2) + .5) % 2 * 2.6 + row * 1.7)
    else:                                                      # классика: шов на высоте 7 и по одному вертикальному в ряду
        dj = v - 7
        dv = np.where(v < 7, 9. if y0 else (u - .53) * 16, (u - .03) * 16)
        tone = 1 + .02 * np.sin(np.floor(v / 7) * 2.4 + ((u > .53) & (v < 7)) * 1.9)
    w = .42 if g["brick"] else .33
    c = rgb * np.where(low, tone, 1.03)[..., None]
    hi = np.minimum(wall * 1.22 + 6, 255)
    for dd, k in ((np.where(low, dj, 9), .75), (np.where(low, dv, 9), .75), (pitch - .9, .9)):
        c = mix(c, hi, .5 * np.exp(-((dd - 2.1 * w * (-1 if k == .75 else 1)) / w) ** 2) * low)
        c = mix(c, dark, k * np.exp(-(dd / w) ** 2))
    rgb[m] = c[m]
    if g["kind"] == "high":
        f = lab == FRONT
        x16 = u * 16
        jamb = np.array((112., 82., 78.)) if church else np.array((176., 139., 115.))
        c = mix(paint(wall * 1.12), wall * .85, sm(1 - x16, .1))
        for a in (1., 12.):                                    # косяк со шляпками гвоздей
            j = paint(jamb) * (1 + .05 * st.tex(st.GRAIN, v / 24, u))[..., None]
            j = j * (1 - .28 * np.exp(-((x16 - a) / .2) ** 2) - .28 * np.exp(-((x16 - a - 2) / .2) ** 2))[..., None]
            r = np.hypot(x16 - a - 1, (v + 2.) % 4 - 2)
            j = mix(j, (104, 72, 68), sm(.62 - r, .1))
            j = mix(j, (205, 160, 132) if church else (238, 214, 170), sm(.46 - r, .1))
            c = mix(c, j, sm(x16 - a, .1) * sm(a + 2 - x16, .1))
        c = mix(c, jamb * np.array((.70, .65, .67)), sm(x16 - 3, .1) * sm(5 - x16, .1))
        hole = (x16 > 5) & (x16 < 12)
        lab = lab.copy()
        if church:                                             # в церкви за проёмом темно, у баз - насквозь
            c = np.where(hole[..., None], mix(paint((13, 2, 10)), (34, 16, 20), sm(sy - (32 - sx / 2) - 1.5, 3.)), c)
        else:
            lab[f & hole & (v < LINTEL)] = 0
        c = c * (1 - .35 * np.exp(-(12 - v) / .5))[..., None]
        rgb[f] = c[f]
    return rgb * (grain(L, var, 1.6 if g["brick"] else 1.) * shadows(L))[..., None], lab


METAL = {  # носик, кромка, низ подступёнка, проступь, прорезь, светлый кант прорези, линия у задней кромки, ребро (плоскость, гребень, канавка), низ бока, верхняя площадка, точка
    ("LAM", Y): ((212, 183, 150), (216, 209, 222), (109, 104, 104), (101, 98, 99), (70, 67, 70), (142, 146, 150), (30, 70, 43),
                 ((30, 70, 43), (82, 81, 84), (44, 43, 46)), (17, 62, 10), (96, 92, 93), (120, 120, 124)),
    ("LAM", X): ((118, 114, 115), (166, 169, 173), (99, 96, 98), (101, 98, 99), (70, 67, 70), (142, 146, 150), (30, 70, 43),
                 ((109, 104, 104), (150, 153, 158), (49, 48, 51)), (17, 62, 10), (96, 92, 93), (214, 207, 222)),
    ("XB1", Y): ((200, 167, 138), (229, 201, 162), (77, 72, 75), (77, 72, 75), (40, 36, 41), (150, 118, 98), (73, 49, 51),
                 ((73, 49, 51), (30, 26, 32), (12, 9, 16)), (43, 24, 28), (50, 46, 51), (93, 88, 90)),
    ("XB1", X): ((82, 76, 79), (194, 156, 127), (50, 46, 51), (77, 72, 75), (40, 36, 41), (150, 118, 98), (73, 49, 51),
                 ((77, 72, 75), (176, 139, 115), (12, 9, 16)), (43, 24, 28), (50, 46, 51), (229, 201, 162)),
}


def s_metal(g, cl, var):
    """металл: рифлёный бок с отверстиями, носик с кромкой, прорези в проступи"""
    L = geom(g["kind"], 4, 0., False)
    lab, u, v, q, d = L
    nose, edge, foot, grey, slot, line, back, rib, base, top, spot = METAL[g["mem"][0][0][:3], g["ax"]]
    rgb = paint(grey)
    t = mix(paint(grey), back, sm(v - .80, .05))
    x4 = (u * 16 - 1.3) % 4 - 2                                # прорези через 4 пикселя
    a, b = np.maximum(np.abs(x4) - .55, 0), np.maximum(np.abs(v - .47) * 4 - .35, 0)
    ins = sm(u * 16 - 1.2, .2) * sm(14.8 - u * 16, .2)
    if var == "b":                                             # сплошная плита, отверстия рядком у задней кромки
        t = mix(paint(np.array(nose) * .45 + np.array(grey) * .45), back, sm(v - .86, .05))
        a, b = np.maximum(np.abs((u * 16 - .3) % 2 - 1) - .1, 0), np.maximum(np.abs(v - .66) * 4 - .12, 0)
        a, b = a * 1.35, b * 1.35
    r = np.hypot(a, b)
    t = mix(t, line, sm(.72 - r, .12) * ins * (var == "a"))
    t = mix(t, slot, sm(.48 - r, .12) * ins)
    t = mix(t, nose, sm(.17 - v, .04))
    t = np.where((q == 7)[..., None], mix(paint(top), line, sm(.22 - v, .04)), t)
    rgb[lab == TREAD] = t[lab == TREAD]
    c = mix(mix(paint(nose), edge, sm(v - .95, .1)), foot, sm(v - 1.95, .1))
    c = np.where((q == 7)[..., None], mix(paint(line), foot, sm(v - .9, .1)), c)
    c = mix(c, back, .8 * np.maximum(1 - sm(u * 16 - .8, .15), 1 - sm(15.2 - u * 16, .15)))
    rgb[lab == RISER] = c[lab == RISER]
    p = (32 - sx) % 4                                          # бок: канавка 0..1, плоскость 1..3, гребень 3..4, от правого края влево
    c = mix(paint(rib[2]), rib[0], sm(p - 1., .15) * sm(3. - p, .15))
    c = mix(c, rib[1], sm(p - 3., .15))
    c = c * (1 + .10 * np.exp(-((p - 1.25) / .2) ** 2))[..., None]
    hy = (v + 1.2) % 5 - 2.5                                   # отверстия через 5 пикселей по высоте
    ok = sm(v - 2.2, .1) * sm(d - 1.4, .1)
    c = mix(c, (14, 12, 18), sm(.42 - np.maximum(np.abs(p - 2.) - .1, np.abs(hy) - .75), .12) * ok)
    c = mix(c, spot, sm(.42 - np.hypot(p - 2., hy + 1.25), .12) * ok)
    c = mix(c, base, sm(1.1 - v, .15))
    c = mix(c, np.array(back) * .9, sm(.55 - d, .12))
    rgb[lab == SIDE] = c[lab == SIDE]
    if g["kind"] == "high":
        passage(rgb, L, (12, 9, 16), (15, 12, 19), line=(74, 70, 73), frame=np.array(back) * .8)
    k = grain(L, var, .7)
    if var == "b":                                             # шлифовка вдоль ступени
        k = k * (1 + .035 * st.tex(st.GRAIN, u, v / 5 + q * .21) * ((lab == TREAD) | (lab == RISER)))
    return rgb * (k * shadows(L))[..., None], lab


def s_strip(g, cl, var):
    """одна клетка без верхней половины: рифлёные подступёнки, на нижней ступени жёлто-чёрная полоса, бок срезан снизу"""
    L = geom(g["kind"], 4, 0., True)
    lab, u, v, q, d = L
    lab = np.where((lab == SIDE) & (v < 5.8 * (1 - u)), 0, lab)
    rgb = paint((73, 49, 51))
    t = mix(paint((124, 94, 85)), (105, 77, 74), .6 * sm(v - .80, .1))
    if var == "b":
        joints(t, lab == TREAD, slab(u, q), .16, .74)
    w = sm(v - .13, .03) * sm(.66 - v, .03) * (q == 0)
    s = sm(np.abs((u * 6 + v * 1.1) % 1 - .5) * 2 - .5, .08)   # косые полосы
    t = mix(t, mix(paint((24, 22, 24)), (226, 166, 0), s), w)
    rgb[lab == TREAD] = t[lab == TREAD]
    k = .5 + .5 * np.cos(u * 2 * np.pi * (8 if var == "a" else 5))
    c = mix(paint((153, 118, 101)), (118, 88, 80), sm(k - .62, .3) * (q > 0) * sm(v - .5, .2) * .8)
    c = mix(c, (105, 77, 74), 1 - sm(v - .45, .3))
    rgb[lab == RISER] = c[lab == RISER]
    return rgb * (grain(L, var) * shadows(L))[..., None], lab


def s_neon(g, cl, var):
    """виртуальный амбар: тёмная заливка и золотые линии по рёбрам"""
    L = geom(g["kind"], 4, 0., True)
    lab, u, v, q, d = L
    y0 = 1 if g["kind"] == "low" else 0
    ln = []
    for k in range(4 * (1 - y0), 5 if y0 else 8):
        yr, h0, h1 = 2 - k / 4 - y0, 3 * k, 3 * (k + 1)
        ln += [((0, yr, h1), (1, yr, h1))] + ([((0, yr, h0), (1, yr, h0))] if k != 4 or y0 else [])
        for x in (0, 1):
            ln += [((x, yr, h0), (x, yr, h1))] + ([((x, yr, h1), (x, yr - .25, h1))] if k < 4 or not y0 else [])
    ln += [((1, 0, 0), (1, 0, 15))] if y0 else [((1, 1, 0), (1, 1, 12)), ((0, 1, 0), (0, 1, 12)), ((1, 0, 0), (1, 0, 24))]
    ds = np.min([seg(a, b) for a, b in ln], 0)
    gold = np.array((164., 128., 50.))
    rgb = paint((20, 13, 42)) * (1 + .10 * (lab == TREAD) - .10 * (lab == SIDE))[..., None]
    if var == "b":                                             # со свечением
        rgb = mix(mix(rgb, gold, .16 * np.exp(-ds / .8)), (200, 160, 74), sm(.42 - ds, .15))
    else:
        rgb = mix(rgb, gold, sm(.42 - ds, .15))
    return rgb, lab


STYLES = dict(plain=s_plain, gold=s_gold, carpet=s_carpet, dark=s_dark, snow=s_snow, curb=s_curb, block=s_block, metal=s_metal, neon=s_neon, strip=s_strip)


def barn(g, cl, var):
    """амбар: бок дощатый и в классике, поэтому a - гладкие ступени с дощатым боком, b - доски везде"""
    lab_a, lum_a = st.draw(g["kind"], 0, 0, "a", "wood")
    lab_b, lum_b = st.draw(g["kind"], 0, 0, "b", "wood")
    lut = np.zeros((11, 3))
    for t, c in st.face_colors(cl, lab_a).items():
        lut[t] = c
    lut[st.SIDE] = cl[(st.down((lab_a == st.SIDE).astype(float), N)[..., 0] > .9) & (cl[..., 3] > 0)][:, :3].mean(0)
    lab = lab_b if var == "b" else lab_a
    lum = lum_b if var == "b" else np.where((lab_a == st.SIDE) & (lab_b == st.SIDE), lum_b, lum_a)
    rgb = lut[lab] * lum[..., None]
    m = lab == st.SIDE                                         # доски разного тона, как пестрота классики
    b = np.floor((32 - sx) / 16 * 6)
    rgb[m] *= (1 + .10 * np.sin(b * 2.4 + 1) + .05 * st.tex(st.GRAIN, sy / 40 + b * .37, b * .13 + .2))[m][..., None]
    return rgb, lab


def finish(g, rgb, lab):
    a = (lab > 0).astype(float)
    al = st.down(a, SS)[..., 0]
    c = st.down(np.clip(rgb, 0, 255) * a[..., None], SS) / np.maximum(al, 1e-6)[..., None]
    out = np.clip(np.rint(np.dstack([np.where(al[..., None] > 0, c, 0), al * 255])), 0, 255).astype(np.uint8)
    if g["ax"] == X:
        out = out[:, ::-1]
    return Image.fromarray(np.ascontiguousarray(out), "RGBA")


def render(g, var):
    s, f = g["mem"][0]
    if g["style"] == "plain" and g["n"] == 4:                  # та же гладкая, что поставлена в круге 28
        return st.render(dict(m=g["mat"], kind=g["kind"], ax=g["ax"], plinth=0, niche=0, clean=None, dx=0, mem=g["mem"]), var)[0]
    cl = st.classic(s, f)
    if g["ax"] == X:
        cl = cl[:, ::-1]
    return finish(g, *(barn if g["style"] == "barn" else STYLES[g["style"]])(g, cl, var))


def main():
    fam = []
    for v in VARIANTS:
        d = OUT / v
        d.mkdir(parents=True, exist_ok=True)
        for i, g in enumerate(GROUPS):
            im = render(g, v)
            for s, f in g["mem"]:
                im.save(d / f"{s}_{f}.png", optimize=True)
                if v == "a":
                    fam.append(dict(set=s, frame=f, group=i, kind=g["kind"], ax=g["ax"], mat=g["block"], style=g["style"]))
    (OUT / "family.json").write_text(json.dumps(fam, ensure_ascii=False, indent=0), encoding="utf-8")
    print("кадров", len(fam), "наборов", len({m["set"] for m in fam}), "разных", len(GROUPS), "вариантов", len(VARIANTS))


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
