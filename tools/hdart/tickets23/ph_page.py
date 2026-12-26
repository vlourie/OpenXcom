# XP-000651, PURPLE_HEART: картинки круга 26 (верхняя половина): оригинал | сейчас | варианты -> art/tickets24/page/r26/*.jpg
#   python tools/hdart/tickets23/ph_page.py a=2_s90_0 b=2_s100_1
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
W = ROOT / "art/tickets24"
P = W / "page/r26"
P.mkdir(parents=True, exist_ok=True)
B = (760, 12, 1268, 428)
pics = {"o": Image.open(ROOT / "Пиратки/Dioxine_XPiratez/user/mods/Piratez/Resources/Awards/PURPLE_HEART_CPAL.png").convert("RGB").resize((1280, 800), Image.NEAREST),
        "n": Image.open(ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI/PURPLE_HEART_CPAL.png").convert("RGB")}
for a in sys.argv[1:]:
    k, v = a.split("=")
    pics[k] = Image.open(W / f"ph/new_{v}.png").convert("RGB")
for k, im in pics.items():
    c = im.crop(B)
    c.resize((c.width * 2, c.height * 2), Image.NEAREST if k == "o" else Image.LANCZOS).save(P / f"purple_heart_{k}.jpg", quality=88)
    print(k, (P / f"purple_heart_{k}.jpg").stat().st_size)
