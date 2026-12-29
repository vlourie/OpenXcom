# довесок семьи 649: MOUNTMUD 49/50, MOUNTWASTE2 47/51
import log3
from log3 import *

keep = dict(log3.FAM)
log3.FAM.clear()
log3.FAM.update({48: [("MOUNTWASTE2", 47)]})
log3.logs()
for (s, f), t in {("MOUNTMUD", 49): 51, ("MOUNTMUD", 50): 52, ("MOUNTWASTE2", 51): 52}.items():
    a = hd("MOUNTTROP", t)
    rgb, al = a[..., :3], a[..., 3]
    rgb = np.where((al > 60)[..., None], rgb, fill(rgb, al > 60))
    q = lab(rgb)
    green = cv2.GaussianBlur(np.clip((-q[..., 1] - 1) / 5, 0, 1).astype(np.float32), (0, 0), .8)
    w, sel = 1 - green, al > 200
    chip = np.clip((q[..., 1] + q[..., 2] - 58) / 14, 0, 1) * (np.arange(160)[:, None] > 128) if t == 51 else 0 * al
    c = cl(s, f)
    cw = curve(c[wood_mask_cl(c)[0]][:, :3])
    A = transfer(q, w * sel + 1e-6, (cw[0], cw[1], cw[2] + 5, cw[3], cw[4]), gain=.95)
    A = A * (1 - chip[..., None]) + q * chip[..., None]
    G = transfer(q, green * sel + 1e-6, (cw[0] * .8, cw[1] * .8, 30., 5., (8, 60)), gain=.8, keep=0)
    put(s, f, np.dstack([unlab(A * w[..., None] + G * (1 - w[..., None])), al]))
sheet([("MOUNTMUD", 49), ("MOUNTMUD", 50), ("MOUNTWASTE2", 47), ("MOUNTWASTE2", 51)], "log5.png", zoom=2, cols=4)
