# коряги 51/52: чёткий рисунок MOUNTTROP с цветом классики каждого набора (вариант А), прежний с ровным краем (Б)
import shutil
from log3 import *

ALT = D / "alt/hd/TERRAIN"
for s in ("MOUNT", "MOUNTGRASS", "MOUNTROCK"):
    for f in (51, 52):
        p = NEW / f"{s}.PCK/{f}.png"
        (ALT / f"{s}.PCK").mkdir(parents=True, exist_ok=True)
        if not (ALT / f"{s}.PCK/{f}.png").exists():
            shutil.copy2(p, ALT / f"{s}.PCK/{f}.png")
for f in (51, 52):
    p = NEW / f"MOUNTTROP.PCK/{f}.png"
    if p.exists():
        p.unlink()                                          # у MOUNTTROP край и так ровный - не трогаем

for f in (51, 52):
    a = hd("MOUNTTROP", f)
    rgb, al = a[..., :3], a[..., 3]
    rgb = np.where((al > 60)[..., None], rgb, fill(rgb, al > 60))
    q = lab(rgb)
    green = cv2.GaussianBlur(np.clip((-q[..., 1] - 1) / 5, 0, 1).astype(np.float32), (0, 0), .8)   # трава под корягой
    w = 1 - green
    sel = al > 200
    ct = cl("MOUNTTROP", f)
    for s in ("MOUNT", "MOUNTGRASS", "MOUNTROCK"):
        c = cl(s, f)
        ww, gg = wood_mask_cl(c)
        # оранжевая щепа под корягой в классике одинакова во всех наборах - её цвет не трогаем
        chip = np.clip((q[..., 1] + q[..., 2] - 58) / 14, 0, 1) * (np.arange(160)[:, None] > 128) if f == 51 else 0 * al
        cw, cg = curve(c[ww][:, :3]), curve(c[gg][:, :3])
        ctw = curve(ct[wood_mask_cl(ct)[0]][:, :3])
        A = transfer(q, w * sel + 1e-6, (cw[0], cw[1], cw[2] + 5 + 0 * ctw[2], cw[3], cw[4]), gain=.95)
        A = A * (1 - chip[..., None]) + q * chip[..., None]
        G = transfer(q, green * sel + 1e-6, (cg[0], cg[1], np.clip(cg[2], 18, 30), cg[3], cg[4]), gain=.8, keep=0)
        put(s, f, np.dstack([unlab(A * w[..., None] + G * (1 - w[..., None])), al]))

if __name__ == "__main__":
    sheet([(s, f) for s in ("MOUNT", "MOUNTGRASS", "MOUNTROCK", "MOUNTTROP") for f in (51, 52)], "log4.png", zoom=2, cols=8)
    for s in ("MOUNTMUD", "MOUNTWASTE2"):
        r = world.records(s)
        for m in (71, 72, 73, 74, 75, 76):
            print(s, m, "кадр", r[m]["frame"], "гибель", r[m]["die"])
    sheet([("MOUNTMUD", 48), ("MOUNTMUD", 49), ("MOUNTMUD", 50), ("MOUNTWASTE2", 46), ("MOUNTWASTE2", 47), ("MOUNTWASTE2", 49), ("MOUNTWASTE2", 50), ("MOUNTWASTE2", 51)], "log4b.png", zoom=2, cols=8)
