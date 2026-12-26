# 651: вырезка с координатной сеткой для ручных масок: python aw6_grid.py <имя> x0 y0 x1 y1 [z] -> aw6/grid_<имя>.png (оригинал | HD)
import sys
from aw6_mask import *
from PIL import ImageDraw

n, (x0, y0, x1, y1), z = sys.argv[1], map(int, sys.argv[2:6]), int((sys.argv + ["3"])[6] if len(sys.argv) > 6 else 3)
a, im, h, al = load(n)
k = al.shape[0] // a.shape[0]
src = [Image.fromarray(np.kron(a, np.ones((k, k, 1))).astype(np.uint8)), Image.fromarray(h.astype(np.uint8))]
if len(sys.argv) > 7:
    src = [src[1], Image.open(sys.argv[7]).convert("RGB")]
w, hh = (x1 - x0) * z, (y1 - y0) * z
S = Image.new("RGB", (2 * w + 40, hh + 14), (60, 60, 70))
d = ImageDraw.Draw(S)
for i, s in enumerate(src):
    ox = 30 + i * (w + 6)
    S.paste(s.crop((x0, y0, x1, y1)).resize((w, hh), Image.NEAREST), (ox, 14))
    for x in range((x0 + 19) // 20 * 20, x1, 20):
        X = ox + (x - x0) * z
        d.line((X, 14, X, 20), fill=(255, 255, 0)); d.text((X - 8, 1), str(x), fill=(255, 255, 0))
        for y in range((y0 + 19) // 20 * 20, y1, 20):
            d.point((X, 14 + (y - y0) * z), fill=(0, 255, 0))
for y in range((y0 + 19) // 20 * 20, y1, 20):
    Y = 14 + (y - y0) * z
    d.line((24, Y, 30, Y), fill=(255, 255, 0)); d.text((2, Y - 5), str(y), fill=(255, 255, 0))
S.save(OUT / f"grid_{n}.png")
