# Круг 26 страницы «Решения по тикетам» (XP-000651): перерисованный верх PURPLE_HEART, вариант A, в обе копии hd.
#   python tools/hdart/tickets23/install26.py                                  ужать и проверить, в пак ничего не пишет
#   ... --go --approval "Vitali 23.12, круг 26"                                запас, установка, сверка
# Источник: art/tickets24/ph/new_2_s100_0.png (ph_top.py) -> art/tickets24/ph_opt/hd/UI (squeeze, ставится оно).
# ph_top пишет без прозрачности, а слева под текстом статьи картинка прозрачна: маска берётся из нынешнего файла пака.
# Ужимает squeeze(), а не optimize_hd.py: его квантователь (Pillow) терял лиловый в волосах, редкие цвета тонули в сером.
# Награда лежит в паке с _CPAL и без него, тем же файлом: ставятся оба имени.
import argparse
import hashlib
import os
import shutil
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.cluster.vq import kmeans2

ROOT = Path(__file__).resolve().parents[3]
os.chdir(ROOT)
sys.path.insert(0, str(ROOT / "tools/hdart"))
import build_hd_pack as bp  # noqa: E402

RAW = ROOT / "art/tickets24/ph/new_2_s100_0.png"
OPT = ROOT / "art/tickets24/ph_opt/hd/UI/PURPLE_HEART_CPAL.png"
KEEP = ROOT / "art/pedia_regen/_prev_r26"
RELS = ("UI/PURPLE_HEART.png", "UI/PURPLE_HEART_CPAL.png")
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
rgba = lambda p: np.asarray(Image.open(p).convert("RGBA"))


def squeeze(src, now, dst):
    rgb, al = np.asarray(Image.open(src).convert("RGB")), rgba(now)[..., 3]
    assert set(np.unique(al)) <= {0, 255} and al.shape == rgb.shape[:2]
    # цвета сгруппированы по 4 ступени; вес - корень из числа точек, чтобы редкие яркие цвета получили своё место
    key, cnt = np.unique(rgb[al > 0] // 4, axis=0, return_counts=True)
    w = np.sqrt(cnt)
    pts = (key * 4 + 2)[np.random.default_rng(26).choice(len(key), 60000, p=w / w.sum())].astype(float)
    pal, _ = kmeans2(pts, 255, iter=25, minit="++", seed=26)
    pal = np.clip(np.rint(pal), 0, 255).astype(np.uint8)
    pi = Image.new("P", (1, 1))
    pi.putpalette(np.vstack([pal, pal[:1]]).tobytes())
    idx = np.array(Image.fromarray(rgb).quantize(palette=pi, dither=Image.Dither.FLOYDSTEINBERG))
    idx[idx == 255] = 0  # 255-й номер - прозрачный, цвет у него был тот же, что у нулевого
    idx[al == 0] = 255
    out = Image.fromarray(idx, "P")
    out.putpalette(np.vstack([pal, np.zeros((1, 3), np.uint8)]).tobytes())
    dst.parent.mkdir(parents=True, exist_ok=True)
    out.save(dst, transparency=255, optimize=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--go", action="store_true")
    ap.add_argument("--approval", default="")
    a = ap.parse_args()
    cop = {t: Path(r) for t, r in bp.TARGETS.items()}
    if not a.go:
        squeeze(RAW, cop["game"] / RELS[1], OPT)
    o, r, g = rgba(OPT), rgba(RAW), rgba(cop["game"] / RELS[1])
    ok = o.shape == r.shape == g.shape and np.array_equal(o[..., 3], g[..., 3])
    d = np.abs(o[..., :3].astype(int) - r[..., :3])[o[..., 3] > 0]
    print("размер", o.shape, "| размер и прозрачность прежние:", ok, f"| ужатое против сделанного: среднее {d.mean():.2f}, наибольшее {d.max()} |",
          OPT.stat().st_size, "байт")
    if not ok or not a.go:
        return int(not ok)
    if not a.approval:
        sys.exit("нужен --approval")
    man = bp.load()
    for t, root in cop.items():
        for rel in RELS:
            dst = KEEP / t / rel
            if not dst.exists():
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(root / rel, dst)
    for rel in RELS:
        bp.stage(man, rel, str(OPT), generator="tools/hdart/tickets23/ph_top.py", source_path=str(RAW), approved=True,
                 approval=f"{a.approval} (XP-000651)", derived_from=str(RAW))
    bp.save(man, why=f"{a.approval}: верх PURPLE_HEART, XP-000651")
    for t in cop:
        print(t, "записано", bp.install(man, t, only=list(RELS)))
    print("совпало:", sum(sha(root / rel) == sha(OPT) for root in cop.values() for rel in RELS), "из", len(cop) * len(RELS))
    return 0


if __name__ == "__main__":
    sys.exit(main())
