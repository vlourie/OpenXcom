"""Хвост наборов пилотов: реплики прежней записи, которым в новой не нашлось номера.

В новой записи набора годных реплик события может быть меньше, чем в прежней. build_pilot_voices.py --types пишет номера
с 1 и лишние старые не трогает, а движок (HdPilotVoice) перебирает номера подряд до пропуска - старый голос звучал бы в
конце события. Скрипт сравнивает папки PILOT/<air|ground>_STR_* обеих копий с планом последней установки (одно слово
одобрения на все файлы плана).

    py -3.13 tools/sfx/pilot_types_tail.py --approval "<то же слово, что при установке>"         список и счёт по копиям
    ... --go        лишнее - в art/_backup/pilot_tail_<время>/ и вон из манифеста
"""
import argparse
import os
import re
import shutil
import sys
import time
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
os.chdir(ROOT)
sys.path.insert(0, str(ROOT / "tools/hdart"))
import build_hd_pack as bp  # noqa: E402

FOLDER = re.compile(r"^PILOT/(air|ground)_STR_")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--approval", required=True)
    ap.add_argument("--go", action="store_true")
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    man = bp.load()
    mine = {r for r, e in man["files"].items() if FOLDER.match(r)}
    plan = {r for r in mine if man["files"][r].get("approval") == a.approval}
    if not plan:
        sys.exit("в манифесте нет файлов с этим словом одобрения")
    stale = mine - plan
    print("в плане", len(plan), "лишних в манифесте", len(stale), dict(Counter(r.split("/")[1] for r in stale)))
    where = {}
    for t in ("game", "repo"):
        root = Path(bp.TARGETS[t])
        disk = {p.relative_to(root).as_posix() for d in (root / "PILOT").glob("*_STR_*") for p in d.rglob("*.ogg")}
        where[t] = (root, sorted(disk - plan))
        same = sum(bp.sha256_file(str(root / r)) == man["files"][r]["sha256"] for r in plan & disk)
        print(f"{t}: на диске {len(disk)}, нет из плана {len(plan - disk)}, хэш совпал {same}, лишних {len(where[t][1])}")
    # номера подряд с 1 в каждом событии плана
    groups = {}
    for r in plan:
        d, f = r.rsplit("/", 1)
        lang, n = f[:-4].split("_")
        groups.setdefault((d, lang), []).append(int(n))
    gaps = [k for k, v in groups.items() if sorted(v) != list(range(1, len(v) + 1))]
    print("событий", len(groups), "с пропуском номера", len(gaps), gaps[:3])
    if not a.go or not (stale or any(x[1] for x in where.values())):
        return
    keep = ROOT / "art/_backup" / time.strftime("pilot_tail_%Y%m%d_%H%M%S")
    for t, (root, extra) in where.items():
        for r in extra:
            dst = keep / t / r
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.move(str(root / r), dst)
    for r in stale:
        man["files"].pop(r)
    bp.save(man, why=f"pilot_types_tail: убраны {len(stale)} реплик прежней записи ({a.approval})")
    print("убрано в", keep)


if __name__ == "__main__":
    main()
