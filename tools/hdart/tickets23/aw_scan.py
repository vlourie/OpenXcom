# скан наград: где в оригинале чистый чёрный, а в HD светлая плоская заливка (как юбка MISSION_KILLS_5)
from lib23 import *
import cv2
from scipy import ndimage as ndi
UI = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI"
AW = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/Piratez/Resources/Awards"
W709 = np.array([.299, .587, .114], np.float32)
sm = lambda a, s: cv2.GaussianBlur(a.astype(np.float32), (0, 0), s)
rows, miss = [], []
for p in sorted(AW.glob("*.png")):
    q = UI / p.name
    if not q.exists():
        miss.append(p.stem)
        continue
    o = np.asarray(Image.open(p).convert("RGB")).astype(np.float32)
    hi = Image.open(q)
    h = np.asarray(hi.convert("RGB")).astype(np.float32)
    k = h.shape[1] // o.shape[1]
    if h.shape[0] != o.shape[0] * k:
        miss.append(p.stem + " размер")
        continue
    Lo, Lh = (o * W709).sum(-1), (h * W709).sum(-1)
    blk = np.kron(ndi.binary_erosion(Lo < 14), np.ones((k, k), bool))
    al = np.asarray(hi.convert("RGBA"))[..., 3] > 0
    lw, nw = ndi.label(np.asarray(Image.open(p).convert("RGB")).max(-1) < 6)          # окно текста: большой чёрный прямоугольник
    for i, sl in enumerate(ndi.find_objects(lw), 1):
        ar = (sl[0].stop - sl[0].start) * (sl[1].stop - sl[1].start)
        if ar > 4000 and (lw[sl] == i).mean() > .8:
            al[sl[0].start * k:sl[0].stop * k, sl[1].start * k:sl[1].stop * k] = False
    v = np.sqrt(np.maximum(sm(Lh ** 2, 2) - sm(Lh, 2) ** 2, 0))
    bad = blk & al & (Lh > 27) & (v < 5)
    bad = ndi.binary_opening(bad, iterations=3)
    l, n = ndi.label(bad)
    s = ndi.sum(bad, l, range(1, n + 1)) if n else np.zeros(1)
    big = int(s.max()) if n else 0
    y, x = (ndi.center_of_mass(l == 1 + int(np.argmax(s)))) if n else (0, 0)
    rows.append((int(bad.sum()), big, p.stem, f"{100 * bad.sum() / max(1, (blk & al).sum()):.0f}%", int(x), int(y), hi.mode))
rows.sort(reverse=True)
print("сверено", len(rows), "без HD", len(miss), miss[:8])
for i, r in enumerate(rows):
    if i < 24 or r[2] == "MISSION_KILLS_5":
        print(i, *r)
