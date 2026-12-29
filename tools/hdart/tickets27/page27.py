# -*- coding: utf-8 -*-
# Круг 27: картинки страницы (оригинал | сейчас | варианты) -> art/tickets27/page/r27/*.jpg
#   python tools/hdart/tickets27/page27.py pin.a=<метка|путь> pin.b=... pil.a=... pil.b=...
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
W = ROOT / "art/tickets27"
P = W / "page/r27"
P.mkdir(parents=True, exist_ok=True)
MOD = ROOT / "Пиратки/Dioxine_XPiratez/user/mods"
SRC = {"pin": (MOD / "Piratez/Resources/Pedia/C_010_CPAL.png", MOD / "hd/hd/UI/C_010_CPAL.png"),
       "pil": (MOD / "Piratez/Resources/Pedia/UPed_Govt_Pilot.gif", MOD / "hd/hd/UI/UPed_Govt_Pilot.png")}
# вырезки: имя -> (картинка, окно 1280x800, увеличение)
CUT = {"pin_full": ("pin", (0, 0, 1280, 800), 1.), "pin_arm": ("pin", (500, 190, 830, 420), 3.), "pin_hand": ("pin", (880, 60, 1120, 350), 3.),
       "pil_full": ("pil", (820, 170, 1156, 620), 2.4), "pil_head": ("pil", (900, 180, 1080, 340), 5.)}
pics = {}
for k, (o, n) in SRC.items():
    pics[k, "o"] = Image.open(o).convert("RGB").resize((1280, 800), Image.NEAREST)
    now = Image.open(n).convert("RGBA")
    hole = now.getchannel("A").point(lambda v: 255 - v)      # прозрачное в игре лежит на чёрном, вариантам достаётся та же прозрачность
    pics[k, "n"] = now.convert("RGB")
    pics[k, "n"].paste((0, 0, 0), mask=hole)
    pics[k, "hole"] = hole
for a in sys.argv[1:]:
    k, v = a.split("=", 1)
    s, var = k.split(".")
    pics[s, var] = Image.open(v if v.endswith(".png") else W / f"new_{v}.png").convert("RGB")
    pics[s, var].paste((0, 0, 0), mask=pics[s, "hole"])
for name, (s, box, z) in CUT.items():
    for (k, var), im in pics.items():
        if k != s or var == "hole":
            continue
        c = im.crop(box)
        f = P / f"{name}_{var}.jpg"
        c.resize((round(c.width * z), round(c.height * z)), Image.NEAREST if var == "o" else Image.LANCZOS).save(f, quality=88)
        print(f.name, f.stat().st_size)
