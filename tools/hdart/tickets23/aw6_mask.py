# 651, пять наград: дыры = чистый чёрный оригинала (блок 4x4), внутри HD гладкий. Лист: HD | дыры розовым
from aw6_look import *

REG = {"SHELLSHOCKED_CPAL": (780, 30, 1000, 410), "PURPLE_HEART_CPAL": (780, 400, 1000, 780), "THORNY": (1090, 600, 1260, 770),
       "SPY_AWARD": (890, 10, 1090, 390), "AMAZON_CPAL": (780, 14, 1000, 300)}


def load(n):
    a = np.asarray(Image.open(AW / f"{n}.png").convert("RGB")).astype(np.float32)
    b = Image.open(UI / f"{n}.png")
    return a, b, np.asarray(b.convert("RGB")).astype(np.float32), np.asarray(b.convert("RGBA"))[..., 3] > 0


def holes(a, al, t=9):
    k = al.shape[0] // a.shape[0]
    return np.kron(a.max(-1) < t, np.ones((k, k), bool)) & al


if __name__ == "__main__":
    W, X, S = [], 0, Image.new("RGB", (2300, 800), (60, 60, 70))
    for n, b in REG.items():
        a, im, h, al = load(n)
        m = holes(a, al)
        x0, y0, x1, y1 = b
        L = h @ np.array([.299, .587, .114], np.float32)
        g = np.abs(cv2.Laplacian(L, cv2.CV_32F))
        r = np.zeros_like(m)
        r[y0:y1, x0:x1] = True
        inn = ndi.binary_erosion(m, iterations=2)
        print(n, "дыр в окне %.0f%%" % (100 * m[r].mean()), "рябь внутри %.2f, снаружи %.2f" % (g[inn & r].mean(), g[~m & r & al].mean()), "яркость внутри %.0f" % L[inn & r].mean())
        q = h.copy()
        q[m] = q[m] * .5 + np.array([255, 40, 200]) * .5
        for i, p in enumerate((h, q)):
            S.paste(im_ := Image.fromarray(p.astype(np.uint8)).crop(b), (X, i * 400))
        X += x1 - x0 + 8
    S.crop((0, 0, X, 800)).save(OUT / "mask.png")
