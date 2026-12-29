# 651: лист «сейчас | новое» по окну: python aw6_view.py <имя> x0 y0 x1 y1 z -> aw6/view_<имя>.png; без окна печатает рамку картинки
import sys
from aw6_mask import *
n = sys.argv[1]
a, im, h, al = load(n)
ys, xs = np.where(al)
print(n, "рамка", xs.min(), ys.min(), xs.max() + 1, ys.max() + 1)
if len(sys.argv) > 5:
    b, z = tuple(map(int, sys.argv[2:6])), float(sys.argv[6])
    v = [Image.fromarray(h.astype(np.uint8)), Image.open(D / f"b6/hd/UI/{n}.png").convert("RGB")]
    c = (int((b[2] - b[0]) * z), int((b[3] - b[1]) * z))
    S = Image.new("RGB", (c[0] * 2 + 6, c[1]), (200, 60, 200))
    for i, q in enumerate(v):
        S.paste(q.crop(b).resize(c, Image.LANCZOS), (i * (c[0] + 6), 0))
    S.save(OUT / f"view_{n}.png")
