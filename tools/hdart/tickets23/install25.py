# Круг 25 страницы «Решения по тикетам» (XP-000651): пять почищенных наград в обе копии hd, VOIDKILL - вон из hd.
#   python tools/hdart/tickets23/install25.py                                  проверка, ничего не пишет
#   ... --go --approval "Vitali 23.12, круг 25"                                запас, установка, сверка
# Источник: art/tickets24/src/b6/hd/UI (aw6_fix.py) -> art/tickets24/b6_opt/hd/UI (ужато optimize_hd.py, ставится оно).
# Награды с _CPAL лежат в паке ещё и без него, тем же файлом: ставятся оба. Картинки VOIDKILL скрипт не открывает.
import argparse
import hashlib
import os
import shutil
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
os.chdir(ROOT)
sys.path.insert(0, str(ROOT / "tools/hdart"))
import build_hd_pack as bp  # noqa: E402

W = ROOT / "art/tickets24"
KEEP = ROOT / "art/pedia_regen/_prev_r25"
SRC = {"SHELLSHOCKED": "SHELLSHOCKED_CPAL", "SHELLSHOCKED_CPAL": "SHELLSHOCKED_CPAL",
       "PURPLE_HEART": "PURPLE_HEART_CPAL", "PURPLE_HEART_CPAL": "PURPLE_HEART_CPAL",
       "AMAZON": "AMAZON_CPAL", "AMAZON_CPAL": "AMAZON_CPAL", "THORNY": "THORNY", "SPY_AWARD": "SPY_AWARD"}
GONE = ("UI/VOIDKILL.png", "UI/VOIDKILL.pal.txt")
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest() if Path(p).exists() else None
rgba = lambda p: np.asarray(Image.open(p).convert("RGBA"))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--go", action="store_true")
    ap.add_argument("--approval", default="")
    a = ap.parse_args()
    cop = {t: Path(r) for t, r in bp.TARGETS.items()}
    items, bad = [], 0
    for n, s in SRC.items():
        rel, opt, raw = f"UI/{n}.png", W / f"b6_opt/hd/UI/{s}.png", W / f"src/b6/hd/UI/{s}.png"
        o, r, g = rgba(opt), rgba(raw), rgba(cop["game"] / rel)
        ok = o.shape == g.shape and np.array_equal(o[..., 3], g[..., 3])
        d = np.abs(o[..., :3].astype(int) - r[..., :3]).max(-1)[o[..., 3] > 0]
        same = (o[..., :3] == g[..., :3]).all(-1).mean()
        print(rel, "размер и прозрачность прежние:", ok, "| ужатое против сделанного, наибольшая разница", int(d.max()),
              f"| как в игре сейчас {same:.1%} точек |", opt.stat().st_size, "байт")
        bad += not ok
        items.append((rel, opt, raw))
    man = bp.load()
    print("убрать:", [(t, r) for t in cop for r in GONE if (cop[t] / r).exists()], "в манифесте", [r for r in GONE if r in man["files"]])
    if bad or not a.go:
        return bad
    if not a.approval:
        sys.exit("нужен --approval")
    for t, root in cop.items():
        for rel in [i[0] for i in items] + list(GONE):
            dst = KEEP / t / rel
            if (root / rel).exists() and not dst.exists():
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(root / rel, dst)
    for rel, opt, raw in items:
        bp.stage(man, rel, str(opt), generator="tools/hdart/tickets23/aw6_fix.py", source_path=str(raw), approved=True,
                 approval=f"{a.approval} (XP-000651)", derived_from=str(raw))
    for t, root in cop.items():
        for rel in GONE:
            if (root / rel).exists():
                assert sha(root / rel) == sha(KEEP / t / rel), rel
                (root / rel).unlink()
    for rel in GONE:
        man["files"].pop(rel, None)
    bp.save(man, why=f"{a.approval}: пять наград XP-000651, VOIDKILL убран")
    names = [i[0] for i in items] + [i[0][:-4] + ".pal.txt" for i in items]
    for t in cop:
        print(t, "записано", bp.install(man, t, only=[n for n in names if n in man["files"]]))
    print("совпало в обеих копиях:", sum(sha(cop["game"] / r) == sha(cop["repo"] / r) == sha(o) for r, o, _ in items), "из", len(items),
          "| VOIDKILL осталось:", sum((cop[t] / r).exists() for t in cop for r in GONE))
    return 0


if __name__ == "__main__":
    sys.exit(main())
