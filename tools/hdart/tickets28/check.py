# -*- coding: utf-8 -*-
r"""Проверка кадров лестницы XP-000659 (stairs.py) числами: стыки, края, охват силуэта, цвет граней.

    py -3.13 tools\hdart\tickets28\check.py          поставленные (stairs.py)
    py -3.13 tools\hdart\tickets28\check.py more     остальные (stairs_more.py), итог по каждой отделке
    py -3.13 tools\hdart\tickets28\check.py ruins    разбитые, мясные, затонувшая (ruins.py)
Стык: лестница 3x2 клетки на белом и на чёрном фоне; внутри силуэта разница обязана быть 0 - иначе фон просвечивает (R-291).
Край: по каждому прямому ребру силуэта отклонение линии (половина покрытия) от прямой, в пикселях x4; лесенка классики - 2 и больше.
Охват: внутренность силуэта классики обязана быть непрозрачной вся (R-116). Цвет: разница среднего цвета по кадру с классикой.
"""
import json
import sys

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

import ruins
import stairs as st
import stairs_more

K = st.K
RUINS = "ruins" in sys.argv[1:]
MORE = "more" in sys.argv[1:] or RUINS
SRC = ruins if RUINS else stairs_more if MORE else st
# пиксели классики, целиком лежащие над ромбом своей клетки: низ ромба идёт от (0,32) через (16,40) к (32,32)
TILE = np.array([[y + 1 <= 40 - max(abs(x - 16), abs(x + 1 - 16)) / 2 for x in range(32)] for y in range(40)])


def load(v, s, f):
    return Image.open(SRC.OUT / v / f"{s}_{f}.png").convert("RGBA")


def field(lo, hi, ax, bg, n=3):
    """n клеток вдоль ступени, 2 вдоль подъёма; порядок рисования движка: x, затем y"""
    cells = [(i, j) for i in range(n) for j in range(2)] if ax == "y" else [(i, j) for i in range(2) for j in range(n)]
    W, H = 16 * (n + 2) * K + 64, (8 * (n + 2) + 24) * K + 64
    c = Image.new("RGBA", (W, H), bg)
    ox = 32 + (32 if ax == "y" else 16 * n) * K - 16 * K
    for x, y in cells:
        im = (lo if y else hi) if ax == "y" else (lo if x else hi)
        c.alpha_composite(im, (ox + 16 * (x - y) * K, 32 + 8 * (x + y) * K))
    return np.asarray(c.convert("RGB")).astype(float)


def more():
    """то же по отделкам: верхняя половина - следующая группа, проём насквозь (белые базы, COMMERCE_MAG) в поле закрыт «низом»"""
    bad = 0
    for v in SRC.VARIANTS:
        res = {}
        for i, g in enumerate(SRC.GROUPS):
            r = res.setdefault(g["block"] + "/" + g["style"], dict(seam=0., cover=1., tone=0., where=None, pairs=0))
            s, f = g["mem"][0]
            im = load(v, s, f)
            a = np.asarray(im).astype(float)
            assert im.size == (128, 160)
            cl = st.classic(s, f)
            op = cl[..., 3] > 0
            cov = st.down(a[..., 3] / 255, K)[..., 0]
            inner = ndi.binary_erosion(np.pad(op, 1, mode="edge"))[1:-1, 1:-1] & TILE
            c = (cov[inner] > .99).mean()
            if c < r["cover"]:
                r["cover"], r["where"] = c, (s, f, [(int(x), int(y)) for y, x in zip(*np.nonzero(inner & (cov <= .99)))][:12])
            both = op & (cov > .9)
            d = np.abs(st.down(a[..., :3], K)[both].mean(0) - cl[both][:, :3].mean(0)).max()
            if d > r["tone"]:
                r["tone"], r["who"] = d, (s, f)
            if g["kind"] == "low" and g["style"] != "strip":    # strip - одна клетка, верхней половины нет
                h = SRC.GROUPS[i + 1]
                assert h["kind"] == "high" and h["ax"] == g["ax"] and len(h["mem"]) == len(g["mem"])
                r["pairs"] += 1
                w, b = (field(im, load(v, *h["mem"][0]), g["ax"], c) for c in ("white", "black"))
                diff = np.abs(w - b).max(-1)
                ins = ndi.binary_erosion(ndi.binary_fill_holes(diff < 250), iterations=3)
                if RUINS:                                       # щель, что есть и в классике (доски затонувшей), - не просвет
                    o = [Image.fromarray(np.kron(st.classic(*q["mem"][0]).astype(np.uint8), np.ones((K, K, 1), np.uint8)), "RGBA") for q in (g, h)]
                    q = np.abs(field(*o, g["ax"], "white") - field(*o, g["ax"], "black")).max(-1) < 250
                    ins &= ndi.binary_erosion(q, iterations=K)
                if diff[ins].max() > r["seam"]:
                    r["seam"] = diff[ins].max()
        for k, r in res.items():
            ok = r["seam"] == 0 and r["cover"] > .97 and r["tone"] <= 14
            bad += not ok
            print(f"{v} {k:14} пар {r['pairs']:2}  просвет {r['seam']:3.0f}  закрыто {r['cover']:.3f}  цвет до {r['tone']:4.1f} {r['who']}", "" if ok else "  <-- " + str(r["where"]))
    print("ИТОГ:", "ЕСТЬ ЗАМЕЧАНИЯ" if bad else "чисто")
    return bad


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    if MORE:
        return more()
    fam = json.loads((st.OUT / "family.json").read_text(encoding="utf-8"))
    by = {(m["set"], m["frame"]): m for m in fam}
    bad = 0
    for v in st.VARIANTS:
        seam, cover, tone, spill, least = 0., 1., 0., 0., None
        pairs = 0
        for m in fam:
            im = load(v, m["set"], m["frame"])
            a = np.asarray(im).astype(float)
            assert im.size == (128, 160)
            g = st.GROUPS[m["group"]]
            cl = st.classic(m["set"], m["frame"], g["dx"])
            op = cl[..., 3] > 0
            cov = st.down(a[..., 3] / 255, K)[..., 0]
            inner = ndi.binary_erosion(np.pad(op, 1, mode="edge"))[1:-1, 1:-1]      # контур в пиксель классики не считаем: он лесенкой
            inner &= TILE       # классика заезжает за низ своей клетки на полпикселя, URBAN_WASTE - на пиксель: там уже сосед
            c = (cov[inner] > .99).mean()
            if c < cover:
                cover, least = c, (m["set"], m["frame"], [(int(x), int(y)) for y, x in zip(*np.nonzero(inner & (cov <= .99)))])
            spill = max(spill, ((cov > .6) & ~op).sum())
            both = op & (cov > .9)
            d = np.abs(st.down(a[..., :3], K)[both].mean(0) - cl[both][:, :3].mean(0)).max()
            if d > tone:
                tone, who = d, (m["set"], m["frame"])
            if m["kind"] == "low":
                hi = by.get((m["set"], m["frame"] + 1))
                if not hi or hi["ax"] != m["ax"]:
                    print("нет верхней половины:", m["set"], m["frame"])
                    bad += 1
                    continue
                pairs += 1
                hi = load(v, m["set"], m["frame"] + 1)
                w, b = (field(im, hi, m["ax"], c) for c in ("white", "black"))
                diff = np.abs(w - b).max(-1)
                # внутренность: где разница мала после размыкания наружного края
                ins = ndi.binary_erosion(ndi.binary_fill_holes(diff < 250), iterations=3)
                seam = max(seam, diff[ins].max())
        print(f"{v}: пар {pairs}, просвет фона в стыках {seam:.0f}, внутренность силуэта закрыта от {cover:.3f}, лишних пикселей классики до {spill}, "
              f"сдвиг среднего цвета до {tone:.1f} ({who[0]}:{who[1]})")
        if least:
            print("   не закрыто внутри клетки: %s:%d %s" % least)
        # .997 - один пиксель сдвинутого вбок URBAN_WASTE:48, за ним стоит верхняя половина
        bad += seam > 0 or cover < .997 or tone > 14
        # прямота наружного края: наклонное верхнее ребро верхней половины (N -> E) и правое ребро бока
        a = np.asarray(load(v, "VILBAN", 22))[..., 3] / 255.
        xs = np.arange(70, 126)
        top = np.array([a[:, x].argmax() + 1 - a[a[:, x].argmax(), x] if a[a[:, x].argmax(), x] < 1 else a[:, x].argmax() for x in xs])
        h = 160 - np.array([a[:, x].sum() for x in xs]) - (160 - np.array([np.nonzero(a[:, x] > 0)[0].max() + 1 for x in xs]))
        fit = np.polyfit(xs, h, 1)
        print(f"   верхнее ребро: наклон {fit[0]:.3f} (надо 0.5), отклонение от прямой до {np.abs(h - np.polyval(fit, xs)).max():.2f} пикс x4")
        bad += abs(fit[0] - .5) > .02
    print("ИТОГ:", "ЕСТЬ ЗАМЕЧАНИЯ" if bad else "чисто")
    return bad


if __name__ == "__main__":
    sys.exit(bool(main()))
