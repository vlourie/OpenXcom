# 651: картинки круга 25: оригинал | сейчас | новое -> art/tickets24/page/r25/*.jpg
from aw6_mask import *
P = Path("art/tickets24/page/r25")
WIN = {"SHELLSHOCKED_CPAL": (760, 12, 1000, 788), "SPY_AWARD": (890, 12, 1100, 400), "THORNY": (1100, 620, 1268, 788),
       "AMAZON_CPAL": (760, 12, 1060, 240), "PURPLE_HEART_CPAL": (760, 430, 1268, 788)}
for n, b in WIN.items():
    a, im, h, al = load(n)
    k = al.shape[0] // a.shape[0]
    v = {"o": Image.fromarray(np.kron(a, np.ones((k, k, 1))).astype(np.uint8)), "n": Image.fromarray(h.astype(np.uint8)), "a": Image.open(D / f"b6/hd/UI/{n}.png").convert("RGB")}
    z = min(2.5, 620 / (b[2] - b[0]))
    for t, q in v.items():
        s = q.crop(b)
        s = s.resize((round(s.width * z), round(s.height * z)), Image.NEAREST if t == "o" else Image.LANCZOS)
        s.save(P / f"{n.replace('_CPAL', '').lower()}_{t}.jpg", quality=88)
        print(n, t, s.size)
