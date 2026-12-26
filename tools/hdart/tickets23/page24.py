# картинки страницы, круг 24 -> p24/r24/*.jpg
from lib23 import *
P = D / "p24/r24"
P.mkdir(parents=True, exist_ok=True)
ALT = D / "alt/hd/TERRAIN"
B = (84, 96, 74)
FB = ImageFont.truetype("arialbd.ttf", 18)


def jpg(i, n, w=None, q=88):
    i = i.convert("RGB")
    if w and i.width > w:
        i = i.resize((w, round(i.height * w / i.width)), Image.LANCZOS)
    i.save(P / f"{n}.jpg", quality=q, optimize=True, progressive=True)
    print(n, i.size, (P / f"{n}.jpg").stat().st_size // 1024, "KB")


for s in ("649", "652", "653"):
    for v in ("c", "hd", "new"):
        jpg(Image.open(D / f"s{s}_{v}.png"), f"{s}_{v}")
jpg(Image.open(D / "s652_zoom.png"), "652_zoom")
jpg(Image.open(D / "s653_zoom.png"), "653_zoom")


def rows(frames, out, cols, labels, top=0, bg=B, z=2):
    """Строка = кадр: классика x4, сейчас, новое (и вариант Б)."""
    cw, ch = 128 * z + 8, (160 - top) * z + 4
    n = len(labels)
    gw = 0
    S = Image.new("RGB", (cols * (n * cw + 14), ((len(frames) + cols - 1) // cols) * (ch + 24) + 26), bg)
    d = ImageDraw.Draw(S)
    for c in range(cols):
        for j, t in enumerate(labels):
            d.text((c * (n * cw + 14) + j * cw + 6, 4), t, fill=(255, 255, 255), font=FB)
    for i, (s, f) in enumerate(frames):
        x0, y0 = (i % cols) * (n * cw + 14), 26 + (i // cols) * (ch + 24)
        d.text((x0 + 6, y0 + 3), f"{s} {f}", fill=(255, 240, 120), font=F)
        im_ = [im(cl(s, f)).resize((128, 160), Image.NEAREST), im(hd(s, f)), im(new(s, f))]
        if n == 4:
            im_.append(Image.open(ALT / f"{s}.PCK/{f}.png").convert("RGBA"))
        for j, a in enumerate(im_):
            a = a.crop((0, top, 128, 160)).resize((128 * z, (160 - top) * z), Image.NEAREST)
            S.paste(a, (x0 + j * cw + 4, y0 + 22), a)
    jpg(S, out)


L3 = ("классика", "сейчас", "новое")
rows([("MOUNTGRASS", 47), ("MOUNTGRASS", 48), ("MOUNTGRASS", 49), ("MOUNT", 48), ("MOUNTTROP", 48), ("MOUNTROCK", 49),
      ("MOUNTMUD", 46), ("MOUNTMUD", 49), ("MOUNTWASTE2", 47), ("FORESTJUNGLESTYX", 14)], "649_frames", 2, L3, top=56)
rows([("MOUNTGRASS", 51), ("MOUNTGRASS", 52), ("MOUNT", 51), ("MOUNTROCK", 52)], "649_ab", 1,
     ("классика", "сейчас", "А", "Б"), top=72)
rows([("COMMERCE", 14), ("COMMERCE", 15), ("COMMERCE", 16), ("COMMERCE", 11), ("ISLANDURBAN1", 38), ("XBITSUFO", 34)],
     "652_frames", 2, L3, bg=(60, 62, 70))

# 651: целиком и крупно, оригинал / сейчас / новое (уже в палитре)
UI = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI"
org = Image.open(ROOT / "Пиратки/Dioxine_XPiratez/user/mods/Piratez/Resources/Awards/MISSION_KILLS_5.png").convert("RGB")
org = org.resize((1280, 800), Image.NEAREST)
now = Image.open(UI / "MISSION_KILLS_5.png").convert("RGB")
nw = Image.open(D / "b/hd/UI/MISSION_KILLS_5.png").convert("RGB")
m = np.abs(np.asarray(now).astype(int) - np.asarray(nw).astype(int)).max(-1) > 24
ys, xs = np.where(m)
x0, x1, y0, y1 = np.percentile(xs, 1), np.percentile(xs, 99), np.percentile(ys, 1), np.percentile(ys, 99)
cx, cy, r = (x0 + x1) / 2, (y0 + y1) / 2, max(x1 - x0, y1 - y0) / 2 + 40
bx = (int(max(0, cx - r)), int(max(0, cy - r)), int(min(1280, cx + r)), int(min(800, cy + r)))
S = Image.new("RGB", (3 * 610, 640), (20, 18, 16))
d = ImageDraw.Draw(S)
for i, (p, t) in enumerate(((org, "оригинал"), (now, "сейчас"), (nw, "новое"))):
    d.text((i * 610 + 6, 6), t, fill=(255, 255, 255), font=FB)
    c = p.crop(bx)
    k = min(600 / c.width, 600 / c.height)
    S.paste(c.resize((int(c.width * k), int(c.height * k)), Image.LANCZOS), (i * 610, 32))
jpg(S, "651")

# скан наград: шесть найденных, клетки со снятых листов (оригинал | HD)
A, C = Image.open(D / "aw_sheet.png").convert("RGB"), Image.open(D / "aw_sheet2.png").convert("RGB")
cells = [(A, 990, 0), (A, 0, 350), (A, 660, 0), (C, 660, 0), (C, 1320, 0), (C, 330, 0)]
S = Image.new("RGB", (990, 700), (38, 38, 44))
for i, (s, x, y) in enumerate(cells):
    S.paste(s.crop((x, y, x + 326, y + 342)), ((i % 3) * 330, (i // 3) * 350))
jpg(S.resize((1485, 1050), Image.LANCZOS), "awards")

jpg(Image.open(D / "s648.png"), "648")
jpg(Image.open(D / "s648_heads.png"), "648_heads")
