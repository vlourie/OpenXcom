# Круг 23 (Vitali 21.12), готовое: 645 A style_05, 650 A style_02, SAVANNABEACH A (18 кадров).
# Ужатые копии лежат в a/hd, прежние файлы - в запас art/pedia_regen/_prev_r23, запись через манифест в game и repo.
import hashlib, os, shutil, sys
from pathlib import Path
from PIL import Image
ROOT = Path("E:/OpenXCom")
os.chdir(ROOT)
sys.path.insert(0, str(ROOT / "tools/hdart"))
import build_hd_pack as bp
D = Path(__file__).resolve().parents[3] / "art/tickets24/src"
OPT = D / "a/hd"
COP = {"game": ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd", "repo": ROOT / "user/mods/hd/hd"}
R = ROOT / "art/pedia_regen"
items = [
    ("UI/Ret_Bandito.png", R / "style_05/Ret_Bandito__style__v1.png", "XP-000645", "pedia style_05"),
    ("UI/Gnome_16B.png", R / "style_02/Gnome_16B__style__v1.png", "XP-000650", "pedia style_02"),
]
for p in sorted((OPT / "TERRAIN/SAVANNABEACH.PCK").glob("*.png")):
    items.append((f"TERRAIN/SAVANNABEACH.PCK/{p.name}", p, "XP-000640, полоса у травы", "sav_flat (ровный песок, без видеокарты)"))
bad = 0
for rel, *_ in items:
    a, b = Image.open(OPT / rel).size, Image.open(COP["game"] / rel).size
    if a != b:
        bad += 1
        print("РАЗМЕР", rel, a, b)
print("файлов", len(items), "плохих", bad)
if bad or "--go" not in sys.argv:
    sys.exit(bad)
keep = R / "_prev_r23"
for t, root in COP.items():
    for rel, *_ in items:
        if (root / rel).exists():
            dst = keep / t / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            if not dst.exists():
                shutil.copy2(root / rel, dst)
man = bp.load()
rels = []
for rel, src, why, gen in items:
    bp.stage(man, rel, str(OPT / rel), generator=gen, source_path=str(src), approved=True,
             approval=f"Vitali 21.12 круг 23 ({why})", derived_from=str(src))
    rels.append(rel)
bp.save(man, why="круг 23: 645, 650, SAVANNABEACH - Vitali 21.12")
for t in ("game", "repo"):
    print(t, "записано", bp.install(man, t, only=rels))
h = lambda p: hashlib.sha256(p.read_bytes()).hexdigest()
print("совпало в обеих копиях:", sum(h(COP["game"] / r) == h(COP["repo"] / r) == h(OPT / r) for r in rels), "из", len(rels))
