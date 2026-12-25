# -*- coding: utf-8 -*-
r"""Круг 28 (XP-000659): лестницы, выбранные на странице, - в обе копии мода hd через манифест.

    tools\hdart\.venv\Scripts\python.exe tools\hdart\tickets28\install28.py wood=b stone=a      ужать и проверить, в пак ничего не пишет
    tools\hdart\.venv\Scripts\python.exe tools\hdart\tickets28\install28.py wood=b stone=a --go --approval "Vitali 25.12"   запас, установка, сверка
    ... --from art/tickets28/more                                                               другая партия с тем же family.json

Нужен именно .venv: в нём oxipng и imagequant, без них файлы выходят больше исходных. Ужатие - best_png() из optimize_hd.py, кадр берётся ужатым только если прозрачность осталась до бита той же: по ней
сходятся стыки клеток. Запас прежних кадров - art/tickets28/_prev/<партия>/<копия>/; каких не было - в none.txt рядом.
"""
import argparse
import io
import json
import os
import shutil
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
os.chdir(ROOT)
sys.path.insert(0, str(ROOT / "tools/hdart"))
import build_hd_pack as bp      # noqa: E402
import optimize_hd as oh        # noqa: E402
import ticket_scene as ts       # noqa: E402


def small(src):
    """байты поменьше: палитра, если прозрачность цела, иначе без потерь"""
    im = Image.open(src).convert("RGBA")
    al = np.asarray(im)[..., 3]
    for mode in ("palette", "lossless"):
        data, how = oh.best_png(im, argparse.Namespace(mode=mode, min_psnr=40, level=3), shutil.which("pngquant"))
        got = Image.open(io.BytesIO(data)).convert("RGBA")
        if np.array_equal(np.asarray(got)[..., 3], al):
            return data, how, oh.visible_psnr(im, got)
    raise SystemExit("прозрачность не сохранилась даже без потерь: %s" % src)


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("pick", nargs="+", help="материал=вариант, например wood=b stone=a")
    ap.add_argument("--from", dest="src", default="art/tickets28/t659")
    ap.add_argument("--go", action="store_true")
    ap.add_argument("--approval", default="")
    a = ap.parse_args()
    if a.go and not a.approval:
        sys.exit("нужен --approval")
    src = Path(a.src)
    pick = dict(p.split("=") for p in a.pick)
    fam = json.loads((src / "family.json").read_text(encoding="utf-8-sig"))
    fam = [m for m in fam if m["mat"] in pick]
    files, was, now, worst, new = {}, 0, 0, 99., []
    for m in fam:
        s, f = m["set"], m["frame"]
        rel = f"TERRAIN/{s}.PCK/{f}.png"
        p = src / pick[m["mat"]] / f"{s}_{f}.png"
        data, how, db = small(p)
        dst = src / "opt" / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(data)
        files[rel] = str(dst)
        was, now, worst = was + p.stat().st_size, now + len(data), min(worst, db)
        for t, root in bp.TARGETS.items():
            cur = Path(root) / rel
            if not cur.parent.is_dir():
                sys.exit("нет папки набора %s в копии %s - ставить набор целиком (R-257)" % (s, t))
            if not cur.exists():
                new.append(f"{t} {rel}")
                continue
            with Image.open(cur) as im:             # R-567: не держать кадр пака открытым
                if im.size != Image.open(p).size:
                    sys.exit("размер другой: %s" % rel)
    print("кадров", len(files), {k: sum(m["mat"] == k for m in fam) for k in pick}, "| ужато", was, "->", now, "байт, худший кадр %.1f дБ" % worst)
    print("раньше HD не было:", ", ".join(new) or "нет таких")
    if not a.go:
        return
    keep = Path("art/tickets28/_prev") / src.name
    for t, root in bp.TARGETS.items():
        for rel in files:
            cur, b = Path(root) / rel, keep / t / rel
            if cur.exists() and not b.exists():
                b.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(cur, b)
    if new and not (keep / "none.txt").exists():
        (keep / "none.txt").write_text("\n".join(new), encoding="utf-8-sig")
    print("поставлено:", ts.install_files(files, "tools/hdart/tickets28/stairs.py", "круг 28, " + " ".join(a.pick), a.approval,
                                          "XP-000659: лестницы " + src.name))


if __name__ == "__main__":
    main()
