# 648: боец в бронзе со щитом - классика | сейчас | A | B (броня закрывает тело)
from lib23 import *
import re
UI = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI"
P = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/Piratez"
OA, OB = D / "b/hd/UI", D / "alt/hd/UI"
LAY = ["lamia__1__hopl_cape_back", "lamia__2__m3_nude", "lamia__6__horr_vambr", "lamia__7__royal_armor", "lamia__15__shild_a1"]
t = (P / "Ruleset/Piratez_Wardrobe.rul").read_text(encoding="utf-8", errors="ignore")


def cls(n):
    m = re.search(re.escape(n) + r"\b", t, re.I)
    q = re.search(r"(Resources/[^\s\"']+\.(?:png|gif))", t[m.start():m.start() + 400], re.I).group(1)
    o = Image.open(P / q)
    x = np.asarray(o)
    a = np.dstack([np.asarray(o.convert("RGB")), np.where(x > 0, 255, 0).astype(np.uint8)])
    return Image.fromarray(a, "RGBA").resize((1280, 800), Image.NEAREST)


def look(pick, lays):
    c = Image.new("RGBA", (1280, 800), (40, 46, 58, 255))
    for n in lays:
        c.alpha_composite(pick(n))
    return c.convert("RGB")


def pk(*dirs):
    def f(n):
        for d in dirs:
            if (d / f"{n}.png").exists():
                return Image.open(d / f"{n}.png").convert("RGBA")
    return f


def four(lays, bx, out, z=1.0):
    ims = [look(cls, lays), look(pk(UI), lays), look(pk(OA, UI), lays), look(pk(OB, OA, UI), lays)]
    w, h = int((bx[2] - bx[0]) * z), int((bx[3] - bx[1]) * z)
    S = Image.new("RGB", (4 * w + 30, h), (0, 0, 0))
    for i, m in enumerate(ims):
        q = m.crop(bx).resize((w, h), Image.LANCZOS if i else Image.NEAREST)
        q.save(D / f"{out}_{i}.png")
        S.paste(q, (i * (w + 10), 0))
    S.save(D / f"{out}.png")


if __name__ == "__main__":
    four(LAY, (180, 176, 520, 560), "s648", 1.4)
