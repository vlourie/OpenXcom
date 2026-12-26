# 651, шесть наград: вырезки вокруг пятен - оригинал / HD. Параметры: имя x0 y0 x1 y1 [ещё ...]
import sys
from aw6_look import *

a = sys.argv[1:]
rows = [(a[i], tuple(int(v) for v in a[i + 1:i + 5])) for i in range(0, len(a), 5)]
Z = 2
S = Image.new("RGB", (max(2 * (b[2] - b[0]) * Z + 6 for _, b in rows), sum((b[3] - b[1]) * Z + 6 for _, b in rows)), (120, 40, 120))
y = 0
for n, b in rows:
    h = Image.open(UI / f"{n}.png").convert("RGB")
    o = Image.open(AW / f"{n}.png").convert("RGB").resize(h.size, Image.NEAREST)
    w, t = (b[2] - b[0]) * Z, (b[3] - b[1]) * Z
    S.paste(o.crop(b).resize((w, t), Image.NEAREST), (0, y))
    S.paste(h.crop(b).resize((w, t), Image.LANCZOS), (w + 6, y))
    y += t + 6
S.save(OUT / "crop.png")
print(S.size)
