# 651, пять наград: дыры на месте чёрного закрашены материалом рисунка, края ровные, вне правки файл прежний.
#   python tools/hdart/tickets23/aw6_fix.py [имя ...]     -> art/tickets24/src/b6/hd/UI/*.png и лист aw6/fix_*.png
# SPY_AWARD - волосы по маске чёрного из оригинала; остальные - ручные контуры предметов, фон размыт по своим точкам.
# VOIDKILL не делается: в HD открытая грудь.
import sys
from aw6_mask import *
from scipy.spatial import cKDTree

OUTP = D / "b6/hd/UI"
OUTP.mkdir(parents=True, exist_ok=True)
W709 = np.array([.299, .587, .114], np.float32)
sm = lambda a, s: cv2.GaussianBlur(a.astype(np.float32), (0, 0), s)
# окно работы многоугольником, порог светлоты оригинала, порог ряби, наибольший островок в блоках, запас замыкания, добавка к маске
CFG = {
    "SPY_AWARD": dict(poly=[(888, 12), (1092, 12), (1092, 392), (888, 392)], lo=16, rip=2.2, isl=5, close=1, hard=1, grow=2,
                      add=[(1041, 150), (1040, 172), (1035, 190), (1029, 208), (1026, 230), (1025, 262), (1046, 262), (1050, 150)]),
}


def pmask(shape, pts):
    m = np.zeros(shape, np.uint8)
    cv2.fillPoly(m, [np.array(pts, np.int32)], 1)
    return m > 0


def find(n, a, h, al):
    c = CFG[n]
    H, W = al.shape
    k = H // a.shape[0]
    L = h @ W709
    hp = np.abs(L - sm(L, 1.2)) + np.abs(cv2.Laplacian(L, cv2.CV_32F)) * .5
    e = hp.reshape(H // k, k, W // k, k).mean((1, 3))                      # рябь блока
    lo = a @ W709
    b = (lo < c["lo"]) & (e < c["rip"])
    b |= (a.max(-1) < 9) & ((e < c["rip"] * 1.8) | bool(c.get("hard")))
    R = pmask((H, W), c["poly"])
    r = R.reshape(H // k, k, W // k, k).mean((1, 3)) > .5
    b &= r
    b = ndi.binary_opening(b) | (b & (ndi.uniform_filter(b.astype(np.float32), 3) > .5))
    q = ndi.binary_closing(np.pad(b, 8), iterations=c["close"])[8:-8, 8:-8] & r
    lab, m = ndi.label(~q)                                                 # островки прежнего рисунка внутри дыры
    if m:
        s = ndi.sum(~q, lab, range(1, m + 1))
        q |= np.isin(lab, 1 + np.flatnonzero(s <= c["isl"])) & r
    M = np.kron(q, np.ones((k, k), np.float32))
    if c.get("add"):                                                       # прядь вдоль щеки вместо выемки
        M = np.maximum(M, pmask((H, W), c["add"]).astype(np.float32))
    if c.get("grow"):                                                      # зубцы прежнего рисунка у края блока
        M = ndi.binary_dilation(M > .5, iterations=c["grow"]).astype(np.float32)
    return M, R & al


def soft(M, s=3.2, w=1.6):
    """Ровный край: блоки 4x4 сглажены и снова обрезаны по половине, переход около двух точек."""
    f = sm(M, s)
    g = np.maximum(np.hypot(*np.gradient(f)), 1e-3)
    return np.clip((f - .5) / g / w + .5, 0, 1)


def noise(rng, shape, s):
    f = ndi.gaussian_filter(rng.standard_normal(shape), s)
    return f / f.std()


def fill(n, h, M, al, rng):
    H, W = M.shape
    Y, X = np.mgrid[0:H, 0:W].astype(np.float32)
    inn = M > .5
    if n == "SPY_AWARD":                                                    # пряди от пробора вниз
        w = 1 - np.exp(-np.maximum(Y - 6, 1) / 62)
        c = (X - 988) / w + 7 * np.sin(Y / 47) + 3 * np.sin(Y / 19 + X / 40)
        t = np.arange(-900, 900, .25)
        base = noise(rng, t.size, 5) * .5 + noise(rng, t.size, 16) * .6 + noise(rng, t.size, 60) * .35
        f = np.interp(c, t, base)
        f = f * (.75 + .25 * noise(rng, (H, W), (30, 8)))
        sheen = .55 + .9 * np.exp(-((Y - 78) / 40) ** 2) + .35 * np.exp(-((Y - 215) / 50) ** 2)
        V = np.maximum(10 + 13 * np.clip(f, -.8, 2.6) * sheen, 3)
        return np.dstack([V * .55, V * 1.06, V * 1.22])


FRAME = (760, 12, 1268, 788)                                              # поле картинки награды внутри рамки


def aa(shape, pts, q=4):
    """Многоугольник с ровным сглаженным краем."""
    H, W = shape
    m = np.zeros((H * q, W * q), np.uint8)
    cv2.fillPoly(m, [np.round((np.array(pts, float)) * q).astype(np.int32)], 1)
    return cv2.resize(m.astype(np.float32), (W, H), interpolation=cv2.INTER_AREA)


def spread(h, use, s):
    """Размытие только по точкам use: предмет в фон не подмешивается."""
    use = np.asarray(use, np.float32)
    w = sm(use, s) + 1e-4
    return np.dstack([sm(h[..., q] * use, s) / w for q in range(3)])


def bg(n, h, al, rng):
    """Фоновые: (новый рисунок, маска). Предметы обведены вручную, у открытого фона переход широкий."""
    H, W = al.shape
    Y, X = np.mgrid[0:H, 0:W].astype(np.float32)
    P = lambda p: aa((H, W), p)
    ins = (X >= FRAME[0]) & (X < FRAME[2]) & (Y >= FRAME[1]) & (Y < FRAME[3])     # рамку экрана не трогать и в фон не брать
    al = al & ins
    tex = lambda k: 1 + k * noise(rng, (H, W), (6, 9)) + k * .7 * noise(rng, (H, W), 3)
    grain = (1.0 * noise(rng, (H, W), .8))[..., None]
    if n == "SHELLSHOCKED_CPAL":
        coat = P([(900, 255), (892, 266), (880, 285), (872, 305), (862, 325), (861, 341), (857, 352), (851, 361), (842, 376), (833, 398), (828, 412), (832, 424), (836, 441), (842, 455), (850, 465), (858, 475), (868, 483), (880, 488),
                  (879, 492), (874, 508), (869.5, 530), (869, 547), (873, 556), (762, 609), (767, 623.5), (868, 584.5), (860, 598), (857, 609), (850, 618), (838, 630), (833, 641), (832, 651), (821, 653),
                  (816, 659), (814.5, 681), (816, 692), (816, 714), (811, 721), (808, 745), (804, 800), (900, 800)])
        blade = P([(824, 186.5), (900, 186.5), (900, 204), (824, 204)])
        zone = sm(P([(700, -40), (834, -40), (834, 186), (834, 254), (846, 262), (846, 296), (866, 312), (862, 345), (880, 372), (880, 640), (812, 700), (806, 738), (700, 734)]), 5)
        keep = np.maximum(coat, blade)
        old = P([(780, 186), (824, 186), (824, 206), (780, 206)])              # обломки прежнего клинка в фон не брать
        S = spread(h, al * (keep < .02) * (old < .02), 6.5) * tex(.035)[..., None] + grain
        m = np.clip(zone * 1.25, 0, 1) * (1 - keep)
        out = h * (1 - m[..., None]) + S * m[..., None]
        t = P([(783, 190.6), (826, 188.2), (826, 203.2), (791, 202.6)])        # клинок продолжен до острия
        src = cv2.remap(h, X + 46, Y, cv2.INTER_LINEAR)
        out = out * (1 - t[..., None]) + src * t[..., None]
        return out, np.maximum(m, t)
    if n == "PURPLE_HEART_CPAL":
        gun = P([(850, 430), (926, 430), (925, 456), (917, 474), (915, 500), (908, 514), (900, 522), (894, 519), (889, 529), (882, 534), (872, 544.5), (864, 543.5), (840, 560), (780, 565), (780, 430)])
        hol = P([(898, 555.5), (909, 561), (917, 574), (904, 588), (897, 597), (886, 603), (878, 613), (870, 629), (863, 649), (858, 646), (858, 622), (861, 607), (871, 597), (880, 589), (887, 572)])
        coat = P([(927, 430), (927, 460), (937, 467), (950.5, 474), (950, 480), (938, 501), (927, 519), (926, 535), (909, 536), (909, 548), (925, 552.5), (939, 560), (942, 567), (934, 577), (919, 579), (905, 586), (909, 602), (905, 622), (902, 642), (902, 664), (913, 687), (913, 701), (919, 716), (926, 738), (936, 752), (962, 757), (984, 762), (990, 800), (1100, 800), (1100, 430)])
        keep = np.maximum(np.maximum(gun, hol), coat)
        zone = sm(P([(700, 606), (828, 606), (846, 588), (858, 566), (876, 545), (886, 528), (902, 500), (912, 440), (940, 430), (960, 480), (960, 740), (1000, 750), (1000, 850), (700, 850)]), 5)
        zone = np.clip(zone * 1.3, 0, 1)
        t = np.clip((Y - 590) / 95, 0, 1)[..., None]
        c = np.array([19, 24, 28], np.float32) * (1 - t) + np.array([9, 11, 12], np.float32) * t
        q = np.clip((X - 868) / 30, 0, 1)[..., None] * np.clip((600 - Y) / 30, 0, 1)[..., None]
        c = c * (1 - q) + np.array([15, 14, 15], np.float32) * q
        S = c * tex(.07)[..., None] + grain * .8
        m = zone * (1 - keep)
        out = h * (1 - m[..., None]) + S * m[..., None]
        z2 = np.clip(sm(P([(1070, 641), (1130, 641), (1160, 649), (1225, 650), (1290, 647), (1290, 850), (1070, 850)]), 3) * 1.2, 0, 1)      # земля справа
        z2 = z2 * (1 - P([(1000, 600), (1084, 600), (1086, 660), (1088, 676), (1089, 800), (1000, 800)]))
        t = np.clip((Y - 640) / 60, 0, 1)[..., None]
        c = np.array([33, 21, 18], np.float32) * (1 - t) + np.array([10, 11, 12], np.float32) * t
        out = out * (1 - z2[..., None]) + (c * tex(.08)[..., None] + grain * .8) * z2[..., None]
        z3 = P([(760, 12), (767, 12), (767, 46), (760, 46)])                     # уголок рамки, залезший на картинку
        out = out * (1 - z3[..., None]) + cv2.remap(h, X + 7, Y, cv2.INTER_LINEAR) * z3[..., None]
        return out, np.maximum(np.maximum(m, z2), z3)
    if n == "THORNY":                                                       # чёрная кожа сапога: к камню и ремню край ровный, к блику переход
        boot = P([(1123, 699.5), (1128, 691), (1176, 643), (1262, 700), (1262, 730), (1234, 790), (1150, 790), (1156, 770), (1168, 751), (1180, 729), (1174, 720.5), (1168, 716), (1157, 712), (1148, 708.5), (1136, 704.5)])
        zone = np.clip(sm(P([(1080, 690), (1176, 590), (1184, 655), (1200, 688), (1222, 703), (1238, 716), (1243, 745), (1224, 830), (1080, 830)]), 5) * 1.25, 0, 1)
        m = boot * zone
        d = np.clip(1 - np.abs((X - 1172) * .80 - (Y - 700) * .60 - 30) / 34, 0, 1)
        V = 9 + 7 * d ** 1.5 + 1.2 * noise(rng, (H, W), (7, 4)) + .9 * noise(rng, (H, W), 1)
        S = np.dstack([V * .62, V * 1.0, V * 1.25])
        return h * (1 - m[..., None]) + S * m[..., None], m
    bow = P([(950, 25), (956, 21), (963, 22), (965, 44), (968, 66), (964, 100), (958, 126), (945, 190), (936, 230), (926, 230), (938, 170), (951, 112), (953, 60)])
    cord = P([(964, 58), (968, 58), (990, 180), (986, 180)])
    hair = P([(1034, 80), (1018, 108), (1008, 140), (1008, 170), (1100, 190), (1100, 60)])
    keep = np.maximum(np.maximum(bow, cord), hair)
    zone = sm(P([(700, -40), (1100, -40), (1100, 20), (1040, 60), (1026, 100), (1008, 74), (930, 62), (932, 150), (906, 172), (872, 204), (840, 206), (836, 150), (818, 128), (770, 96), (700, 96)]), 6)
    S = spread(h, al * (keep < .02), 7.5)
    S = S * (tex(.05) * .92)[..., None] + grain
    m = np.clip(zone * 1.3, 0, 1) * (1 - keep)
    return h * (1 - m[..., None]) + S * m[..., None], m


def to_palette(im, rgb, ch):
    """Прежняя палитра: нетронутые точки сохраняют индекс, изменённые - ближайший цвет с растром."""
    idx = np.asarray(im).copy()
    t = im.info["transparency"]
    t = t if isinstance(t, int) else int(np.flatnonzero(np.frombuffer(t, np.uint8) == 0)[0])
    pal = np.asarray(im.getpalette()[:768]).reshape(-1, 3).astype(np.float32)
    ch = ch & (idx != t)
    use = np.array([i for i in range(len(pal)) if i != t])
    w = np.array([.55, .77, .34], np.float32)
    d2, k2 = cKDTree(pal[use] * w).query(rgb[ch] * w, k=2)
    B = (np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) + .5) / 16
    ys, xs = np.where(ch)
    second = d2[:, 0] / np.maximum(d2.sum(1), 1e-6) > B[ys % 4, xs % 4]
    near = np.abs(pal[use][k2[:, 0]] - pal[use][k2[:, 1]]).max(-1) < 14
    idx[ch] = use[np.where(second & near, k2[:, 1], k2[:, 0])]
    r = Image.fromarray(idx, "P")
    r.putpalette(im.getpalette())
    return r, im.info["transparency"], ch


def main():
    names = sys.argv[1:] or list(REG)
    sheet, y = Image.new("RGB", (2100, 3400), (60, 60, 70)), 0
    for n in names:
        a, im, h, al = load(n)
        rng = np.random.default_rng(651)
        if n in CFG:
            M, R = find(n, a, h, al)
            m = soft(M) * R
            S = fill(n, h, M, al, rng)
            new = h * (1 - m[..., None]) + S * m[..., None]
        else:
            new, m = bg(n, h, al, rng)
            Y, X = np.mgrid[0:h.shape[0], 0:h.shape[1]]
            ins = (X >= FRAME[0]) & (X < FRAME[2]) & (Y >= FRAME[1]) & (Y < FRAME[3])
            m = m * (al & ins)
            new = np.where(ins[..., None], new, h)
        r, t, ch = to_palette(im, new, m > .02)
        p = OUTP / f"{n}.png"
        r.save(p, transparency=t, optimize=True)
        q, o = np.asarray(Image.open(p).convert("RGBA")), np.asarray(im.convert("RGBA"))
        print(n, "изменено", int(ch.sum()), "вне правки прежнее:", bool((q[~ch] == o[~ch]).all()), "размер", p.stat().st_size, "было", (UI / f"{n}.png").stat().st_size)
        b = REG[n]
        z = 2
        cell = ((b[2] - b[0]) * z, (b[3] - b[1]) * z)
        tint = h.copy()
        tint = tint * (1 - .5 * m[..., None]) + np.array([255, 40, 200]) * .5 * m[..., None]
        for i, v in enumerate((h, Image.open(p).convert("RGB"), tint)):
            v = v if isinstance(v, Image.Image) else Image.fromarray(v.astype(np.uint8))
            sheet.paste(v.crop(b).resize(cell, Image.LANCZOS), (i * (cell[0] + 6), y))
        y += cell[1] + 6
    sheet.crop((0, 0, 3 * 446, y)).save(OUT / ("fix_%s.png" % (names[0] if len(names) == 1 else "all")))


if __name__ == "__main__":
    main()
