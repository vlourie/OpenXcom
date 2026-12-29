# Круг 24 страницы «Решения по тикетам»: ставит выбранное Vitali в обе копии hd через манифест.
#   python tools/hdart/tickets23/install24.py --pick "649=A,649k=A,652=A,653=A,648=A,651=A"        проверка, ничего не пишет
#   ... --go --approval "Vitali 22.12, круг 24"                                                      запас, установка, сверка
# Ключи: 649 пень и брёвна, 649k коряги (A|B), 652 стены, 653 лёд, 648 Ламия (A|B), 651 награда. Не названо - не ставится.
# Источник: art/tickets24/{a,alt}/hd (как сделано) -> art/tickets24/{a,alt}_opt/hd (ужато optimize_hd.py, ставится оно).
import argparse
import hashlib
import os
import shutil
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
os.chdir(ROOT)
sys.path.insert(0, str(ROOT / "tools/hdart"))
import build_hd_pack as bp  # noqa: E402

W = ROOT / "art/tickets24"
COP = {"game": ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd", "repo": ROOT / "user/mods/hd/hd"}
KEEP = ROOT / "art/pedia_regen/_prev_r24"
SNAG = {"MOUNT": (51, 52), "MOUNTGRASS": (51, 52), "MOUNTROCK": (51, 52), "MOUNTMUD": (49, 50), "MOUNTWASTE2": (51,)}
LOGS = ("MOUNT", "MOUNTGRASS", "MOUNTROCK", "MOUNTTROP", "MOUNTMUD", "MOUNTWASTE2", "FORESTJUNGLESTYX")
WALLS = ("COMMERCE", "GOVT", "ISLANDURBAN1", "WHITEBITS", "XBITSUFO")


def group(rel):
    p = Path(rel)
    if p.parts[0] == "UI":
        return "651" if p.stem == "MISSION_KILLS_5" else "648"
    s, f = p.parts[1][:-4], int(p.stem)
    if s == "POLAR":
        return "653"
    if s in WALLS:
        return "652"
    assert s in LOGS, rel
    return "649k" if f in SNAG.get(s, ()) else "649"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pick", required=True)
    ap.add_argument("--go", action="store_true")
    ap.add_argument("--approval", default="")
    a = ap.parse_args()
    pick = dict(x.strip().split("=") for x in a.pick.split(","))
    rels = {p.relative_to(W / "a/hd").as_posix() for p in (W / "a/hd").rglob("*.png")}
    items, bad = [], 0
    for rel in sorted(rels):
        g = group(rel)
        v = pick.get(g)
        if not v:
            continue
        src = "a"
        if v == "B":
            if (W / "alt/hd" / rel).exists():
                src = "alt"
            elif g == "649k":
                continue                                 # Б нарисован не для всех наборов: остальные коряги не трогать
        opt = W / f"{src}_opt/hd" / rel
        now = COP["game"] / rel
        if not opt.exists() or Image.open(opt).size != Image.open(now).size:
            bad += 1
            print("НЕТ или РАЗМЕР", rel)
            continue
        items.append((rel, src, opt, g))
    print("файлов", len(items), "плохих", bad, {g: sum(i[3] == g for i in items) for g in sorted(set(pick))})
    man = bp.load()
    # R-257: в копии набор неполный - ставится целиком из манифеста
    extra = {}
    for t, root in COP.items():
        for d in sorted({str(Path(i[0]).parent.as_posix()) for i in items if i[0].startswith("TERRAIN")}):
            need = [r for r in man["files"] if r.startswith(d + "/")]
            have = [r for r in need if (root / r).exists()]
            if len(have) < len(need):
                print(f"{t}: {d} неполный, {len(have)} из {len(need)} - будет поставлен целиком")
                extra.setdefault(t, []).extend(need)
    if bad or not a.go:
        return bad
    if not a.approval:
        sys.exit("нужен --approval")
    for t, root in COP.items():
        for rel, *_ in items:
            if (root / rel).exists():
                dst = KEEP / t / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                if not dst.exists():
                    shutil.copy2(root / rel, dst)
    for rel, src, opt, g in items:
        raw = W / src / "hd" / rel
        bp.stage(man, rel, str(opt), generator="tools/hdart/tickets23", source_path=str(raw), approved=True,
                 approval=f"{a.approval} (XP-000{g[:3]})", derived_from=str(raw))
    bp.save(man, why=a.approval)
    names = [i[0] for i in items]
    for t in COP:
        print(t, "записано", bp.install(man, t, only=sorted(set(names + extra.get(t, [])))))
    h = lambda p: hashlib.sha256(p.read_bytes()).hexdigest() if p.exists() else None
    print("совпало в обеих копиях:", sum(h(COP["game"] / r) == h(COP["repo"] / r) == h(o) for r, _, o, _ in items), "из", len(items))
    return 0


if __name__ == "__main__":
    sys.exit(main())
