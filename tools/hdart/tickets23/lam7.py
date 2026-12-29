# 648: довесок к lam3 - серые клочья подложки у наплечника и в наручах; затем просмотр
from lam6 import *
import cv2


def clean(a, zone):
    k = (a[..., 3] > 20) & (np.abs(a[..., :3] - key).max(-1) < 26) & (np.ptp(a[..., :3], axis=2) < 14) & zone
    seed = grey(a) & zone
    l, n = ndi.label(k, structure=np.ones((3, 3)))
    k = np.isin(l, np.unique(l[seed])[np.unique(l[seed]) > 0])
    k = ndi.binary_dilation(k, structure=np.ones((3, 3)), iterations=2)
    keep = cv2.GaussianBlur((~k).astype(np.float32), (0, 0), .8)
    a = a.copy()
    a[..., 3] *= np.clip(keep * 1.6 - .6, 0, 1)
    return a


Y, X = np.mgrid[0:800, 0:1280]
for d_, src in ((OA, OA), (OB, OB)):
    a = np.asarray(Image.open(src / "lamia__7__royal_armor.png")).astype(np.float32)
    im(clean(a, (X < 264) & (Y < 340))).save(d_ / "lamia__7__royal_armor.png")
v = np.asarray(Image.open(UI / "lamia__6__horr_vambr.png").convert("RGBA")).astype(np.float32)
w = clean(v, np.ones((800, 1280), bool))
print("наручи: убрано точек", int(((v[..., 3] > 60) & (w[..., 3] < 60)).sum()), "из", int((v[..., 3] > 60).sum()))
im(w).save(OA / "lamia__6__horr_vambr.png")
four(LAY, (180, 176, 520, 560), "s648", 1.4)
HX = (260, 172, 392, 300)
S = Image.new("RGB", (4 * 270, 3 * 260), (0, 0, 0))
for j, (b, h) in enumerate((("f6", "lamia__14__helm_hopl"), ("f1", "lamia__14__hsuit_helm"), ("f7", "lamia__7__chainm"), ("f2", "lamia__7__royal_armor"))):
    for r, f in enumerate((pk(UI), pk(OA, UI), pk(OB, OA, UI))):
        m = look(f, [f"lamia__2__{b}_nude", h]).crop((HX[0], HX[1], HX[2], 288)).resize((264, 232), Image.LANCZOS)
        S.paste(m, (j * 270, r * 260))
S.save(D / "s648_heads.png")
