from scn import *
# композиты 2x2: клетка (cx,cy) -> сдвиг экрана ((cx-cy)*16, (cx+cy)*8)
GR = {"crack": {(0, 0): 9, (1, 0): 10, (0, 1): 7, (1, 1): 8}, "glob": {(0, 0): 11, (1, 0): 12, (0, 1): 13, (1, 1): 14}}


def comp(get, g, k):
    im_ = Image.new("RGBA", (64 * k, 56 * k), (0, 0, 0, 0))
    for (cx, cy), f in sorted(GR[g].items(), key=lambda t: (t[0][1], t[0][0])):
        q = im(get("POLAR", f))
        im_.alpha_composite(q, ((16 + (cx - cy) * 16) * k, (cx + cy) * 8 * k))
    return im_


if __name__ == "__main__":
    S = Image.new("RGB", (4 * 530, 460), (60, 60, 70))
    for i, g in enumerate(("crack", "glob")):
        a = comp(cl, g, 1).resize((512, 448), Image.NEAREST)
        b = comp(hd, g, 4).resize((512, 448), Image.NEAREST)
        S.paste(a, (i * 1060, 4), a)
        S.paste(b, (i * 1060 + 530, 4), b)
    S.save(D / "ice1.png")
    c = np.asarray(comp(cl, "glob", 1)).astype(int)
    for g in ("glob", "crack"):
        c = np.asarray(comp(cl, g, 1)).astype(int)
        cols = {}
        for y in range(8, 56):
            print("%2d " % y + "".join(" . " if c[y, x, 3] == 0 else "%3d" % ((c[y, x, :3] * [.3, .59, .11]).sum()) for x in range(64)))
