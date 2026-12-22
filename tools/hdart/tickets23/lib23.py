# Общее для круга 23: чтение кадров, лист, запись в черновик new/ (в мод не пишет)
import os, sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFont
ROOT = Path("E:/OpenXCom")
os.chdir(ROOT)
sys.path.insert(0, str(ROOT / "tools/hdart"))
import map_mockup as mm  # noqa: E402
D = Path(__file__).resolve().parents[3] / "art/tickets24/src"
HD = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/TERRAIN"
NEW = D / "b/hd/TERRAIN"
F = ImageFont.truetype("arial.ttf", 15)
world = mm.World()


def cl(s, f):
    """Классика 32x40 RGBA float."""
    return np.asarray(world.sprite(s, f, None).convert("RGBA")).astype(np.float32)


def hd(s, f):
    return np.asarray(Image.open(HD / f"{s}.PCK/{f}.png").convert("RGBA")).astype(np.float32)


def new(s, f):
    p = NEW / f"{s}.PCK/{f}.png"
    return np.asarray(Image.open(p).convert("RGBA")).astype(np.float32) if p.exists() else None


def put(s, f, a):
    p = NEW / f"{s}.PCK/{f}.png"
    p.parent.mkdir(parents=True, exist_ok=True)
    Image.fromarray(np.clip(np.round(a), 0, 255).astype(np.uint8), "RGBA").save(p)


def im(a):
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGBA")


def sheet(frames, out, zoom=2, bg=(84, 96, 74), cols=8):
    """Столбики: классика x4 / HD сейчас / новое."""
    rows = 3
    w, h = 128 * zoom + 8, 160 * zoom + 4
    n = (len(frames) + cols - 1) // cols
    S = Image.new("RGB", (w * min(cols, len(frames)), n * (rows * h + 22)), bg)
    d = ImageDraw.Draw(S)
    for i, (s, f) in enumerate(frames):
        x, y = (i % cols) * w, (i // cols) * (rows * h + 22)
        d.text((x + 4, y + 2), f"{s}:{f}", fill=(255, 255, 90), font=F)
        c = im(cl(s, f)).resize((128 * zoom, 160 * zoom), Image.NEAREST)
        S.paste(c, (x + 4, y + 20), c)
        for r, a in ((1, hd(s, f)), (2, new(s, f))):
            if a is None:
                continue
            q = im(a).resize((128 * zoom, 160 * zoom), Image.NEAREST)
            S.paste(q, (x + 4, y + 20 + r * h), q)
    S.save(D / out, quality=90)
    print(out, S.size)
