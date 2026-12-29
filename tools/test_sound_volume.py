"""Громкость звука после обрыва прежнего выстрела (R-561, тикеты XP-000430, XP-000662).

Собирает настоящий src/Engine/Sound.cpp с пробой tools/test_sound_volume.cpp и играет выстрелы без звуковой карты
(SDL_AUDIODRIVER=dummy). Каждый выстрел обязан начаться на громкости ползунка: SDL_mixer 1.2.12 оставляет каналу
после затухания максимум, и при тихом ползунке такой выстрел оглушает.
    py -3.13 tools/test_sound_volume.py
"""
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MINGW = r"C:\msys64\mingw64\bin"
# ползунок, выстрелов, остановка звука каждые N выстрелов, опция oxceHdShotCut
CASES = [(2, 120, 0, 1), (64, 60, 5, 1), (2, 60, 3, 1), (2, 40, 0, 0)]


def main():
    env = dict(os.environ, PATH=MINGW + os.pathsep + os.environ["PATH"], SDL_AUDIODRIVER="dummy")
    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "probe.exe"
        inc = ["src", "libs/rapidyaml", "deps/include/SDL", "deps/include", "build-release"]
        subprocess.run([MINGW + r"\g++.exe", "-std=gnu++17", "-O1", "-w", *("-I" + str(ROOT / i) for i in inc),
                        str(ROOT / "tools/test_sound_volume.cpp"), str(ROOT / "src/Engine/Sound.cpp"),
                        "-o", str(exe), "-lSDL_mixer", "-lSDL"], check=True, env=env, cwd=ROOT)
        for case in CASES:
            out = subprocess.run([str(exe), *map(str, case)], check=True, env=env, cwd=tmp,
                                 capture_output=True, text=True).stdout
            seen = {int(v): int(n) for v, n in re.findall(r"\[(\d+)\] x(\d+)", out)}
            ok = set(seen) == {case[0]}
            bad += not ok
            print("PASS" if ok else "FAIL", "ползунок %d, выстрелов %d, остановка %d, обрыв %d:" % case, seen)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
