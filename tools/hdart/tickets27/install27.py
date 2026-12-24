# -*- coding: utf-8 -*-
# Круг 27 страницы «Решения по тикетам»: XP-000657 (UI/C_010_CPAL.png) и XP-000658 (UI/UPed_Govt_Pilot.png), в обе копии hd.
#   python tools/hdart/tickets27/install27.py pin=<метка|путь> pil=<метка|путь>          ужать и проверить, в пак ничего не пишет
#   ... --go --approval "Vitali 24.12, круг 27"                                          запас, установка, сверка
# метка -> art/tickets27/new_<метка>.png (fix27.py). Прозрачность берётся из нынешнего файла пака: под текстом статьи она нужна.
# Ужатие - squeeze(), как в tickets23/install26.py: 255 цветов по корню из числа точек, редкие яркие цвета не тонут.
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

W = ROOT / "art/tickets27"
KEEP = ROOT / "art/pedia_regen/_prev_r27"
WHAT = {"pin": ("UI/C_010_CPAL.png", "XP-000657"), "pil": ("UI/UPed_Govt_Pilot.png", "XP-000658")}
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
rgba = lambda p: np.asarray(Image.open(p).convert("RGBA"))


def squeeze(src, now, dst):
    rgb, al = np.asarray(Image.open(src).convert("RGB")), rgba(now)[..., 3]
    assert set(np.unique(al)) <= {0, 255} and al.shape == rgb.shape[:2]
    key, cnt = np.unique(rgb[al > 0] // 4, axis=0, return_counts=True)
    w = np.sqrt(cnt)
    pts = (key * 4 + 2)[np.random.default_rng(27).choice(len(key), 60000, p=w / w.sum())].astype(float)
    pal, _ = kmeans2(pts, 255, iter=25, minit="++", seed=27)
    pal = np.clip(np.rint(pal), 0, 255).astype(np.uint8)
    # ровный фон пилота обязан остаться тем же цветом, а не ближайшим из 255
    k, c = np.unique(rgb[al > 0].reshape(-1, 3), axis=0, return_counts=True)
    if c.max() > .2 * c.sum():
        bg = k[c.argmax()]
        pal[np.abs(pal.astype(int) - bg).sum(1).argmin()] = bg
    pi = Image.new("P", (1, 1))
    pi.putpalette(np.vstack([pal, pal[:1]]).tobytes())
    idx = np.array(Image.fromarray(rgb).quantize(palette=pi, dither=Image.Dither.FLOYDSTEINBERG))
    idx[idx == 255] = 0
    idx[al == 0] = 255
    out = Image.fromarray(idx)
    out.putpalette(np.vstack([pal, np.zeros((1, 3), np.uint8)]).tobytes())
    dst.parent.mkdir(parents=True, exist_ok=True)
    out.save(dst, optimize=True, **({"transparency": 255} if (al == 0).any() else {}))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sets", nargs="+")
    ap.add_argument("--go", action="store_true")
    ap.add_argument("--approval", default="")
    a = ap.parse_args()
    cop = {t: Path(r) for t, r in bp.TARGETS.items()}
    todo, bad = [], 0
    for s in a.sets:
        k, v = s.split("=", 1)
        rel, ticket = WHAT[k]
        raw = Path(v) if v.endswith(".png") else W / f"new_{v}.png"
        opt = W / "opt/hd" / rel
        if not a.go:
            squeeze(raw, cop["game"] / rel, opt)
        o, r, g = rgba(opt), rgba(raw), rgba(cop["game"] / rel)
        ok = o.shape == r.shape == g.shape and np.array_equal(o[..., 3], g[..., 3])
        d = np.abs(o[..., :3].astype(int) - r[..., :3])[o[..., 3] > 0]
        print(rel, raw.name, "| размер и прозрачность прежние:", ok, f"| ужатое против сделанного: среднее {d.mean():.2f}, наибольшее {d.max()} |",
              opt.stat().st_size, "байт, было", (cop["game"] / rel).stat().st_size)
        bad += not ok
        todo.append((rel, ticket, raw, opt))
    if bad or not a.go:
        return int(bad > 0)
    if not a.approval:
        sys.exit("нужен --approval")
    man = bp.load()
    for t, root in cop.items():
        for rel, *_ in todo:
            dst = KEEP / t / rel
            if not dst.exists():
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(root / rel, dst)
    for rel, ticket, raw, opt in todo:
        bp.stage(man, rel, str(opt), generator="tools/hdart/tickets27/fix27.py", source_path=str(raw), approved=True,
                 approval=f"{a.approval} ({ticket})", derived_from=str(raw))
    bp.save(man, why=f"{a.approval}: " + ", ".join(t for _, t, *_ in todo))
    rels = [r for r, *_ in todo]
    for t in cop:
        print(t, "записано", bp.install(man, t, only=rels))
    print("совпало:", sum(sha(root / rel) == sha(opt) for root in cop.values() for rel, _, _, opt in todo), "из", len(cop) * len(rels))
    return 0


if __name__ == "__main__":
    sys.exit(main())
