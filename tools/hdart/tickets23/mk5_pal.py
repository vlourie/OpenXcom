# mk5_rgb.png -> прежняя палитра файла: нетронутые точки сохраняют свой индекс, изменённые берут ближайший цвет палитры
from pathlib import Path
import numpy as np
from PIL import Image
from scipy.spatial import cKDTree
D = Path(__file__).resolve().parents[3] / "art/tickets24/src"
OLD = Path("E:/OpenXCom/Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI/MISSION_KILLS_5.png")
o = Image.open(OLD)
idx = np.asarray(o).copy()
t = o.info["transparency"]
pal = np.asarray(o.getpalette()[:768]).reshape(-1, 3).astype(np.float32)
rgb = np.asarray(Image.open(D / "mk5_rgb.png").convert("RGB")).astype(np.float32)
was = pal[idx]
ch = (np.abs(rgb - was).max(-1) > 1.5) & (idx != t)
use = np.array([i for i in range(256) if i != t])
W = np.array([.55, .77, .34], np.float32)                        # вес каналов: корень из яркостных
tree = cKDTree(pal[use] * W)
d2, k2 = tree.query(rgb[ch] * W, k=2)
# растр между двумя ближайшими цветами: доля по расстоянию, порог - матрица Байера 4x4
B = (np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]) + .5) / 16
ys, xs = np.where(ch)
second = d2[:, 0] / np.maximum(d2.sum(1), 1e-6) > B[ys % 4, xs % 4]
near = np.abs(pal[use][k2[:, 0]] - pal[use][k2[:, 1]]).max(-1) < 14   # далёкий второй цвет в растр не брать
idx[ch] = use[np.where(second & near, k2[:, 1], k2[:, 0])]
r = Image.fromarray(idx, "P")
r.putpalette(o.getpalette())
out = D / "b/hd/UI/MISSION_KILLS_5.png"
r.save(out, transparency=t, optimize=True)
n = np.asarray(Image.open(out).convert("RGBA")).astype(np.float32)
oo = np.asarray(o.convert("RGBA")).astype(np.float32)
e = np.abs(n[..., :3] - rgb).max(-1)[ch]
print("изменённых точек", int(ch.sum()), "ошибка палитры средняя %.2f, 99%% %.0f, макс %d" % (e.mean(), np.percentile(e, 99), e.max()))
print("вне правки совпало с прежним файлом:", bool((n[~ch] == oo[~ch]).all()), "размер", out.stat().st_size, "было", OLD.stat().st_size)
