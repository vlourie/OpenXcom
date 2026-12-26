# 651, ещё шесть наград: размеры, режим, карта пятен и вырезка только вокруг них (картинку целиком не показываем)
import sys
from lib23 import *
import cv2
from scipy import ndimage as ndi
UI = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI"
AW = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/Piratez/Resources/Awards"
SIX = ["VOIDKILL", "SHELLSHOCKED_CPAL", "PURPLE_HEART_CPAL", "THORNY", "SPY_AWARD", "AMAZON_CPAL"]
OUT = D / "aw6"
OUT.mkdir(exist_ok=True)


def specks(L, r=9, t=9):
    """Мелкие тёмные клочья с резким краем: замыкание минус картинка."""
    e = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (2 * r + 1, 2 * r + 1))
    g = cv2.GaussianBlur(L.astype(np.float32), (0, 0), .8)
    return cv2.morphologyEx(g, cv2.MORPH_CLOSE, e) - g > t


if __name__ == "__main__":
    for n in SIX:
        a, b = Image.open(AW / f"{n}.png"), Image.open(UI / f"{n}.png")
        h = np.asarray(b.convert("RGB")).astype(np.float32)
        al = np.asarray(b.convert("RGBA"))[..., 3]
        L = h @ np.array([.299, .587, .114], np.float32)
        s = specks(L) & (al > 0)
        lab, k = ndi.label(s)
        sz = ndi.sum(s, lab, range(1, k + 1))
        print(n, a.size, b.size, b.mode, "прозрачных", int((al == 0).sum()), "клочьев", k, "точек", int(s.sum()), "медиана", float(np.median(sz)) if k else 0,
              "цветов", len(np.unique(np.asarray(b))) if b.mode == "P" else "-")
