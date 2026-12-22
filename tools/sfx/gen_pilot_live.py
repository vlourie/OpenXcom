"""Живые женские голоса пилотов (тикет XP-000500, Vitali 04.12 на странице, круг 16: «вариант B»). Все реплики, уже
записанные gen_pilot_types.py для женских голосов (art/sfx/pilot_types/<V###>/state.json, 222 на голос), пишутся заново
как вариант B пробы pilot_female_emotion_probe.py: подача 1-3 английскими словами по событию (PITCH), прежний опорный
голос, cfg 2.0, steps 10, 6 дублей; из годных (полоса/ворота, длина <= LINE_MAX_S) самый живой по expr, распознанный
близко к тексту (CLOSE_LIVE); в вопросах сперва дубли с подъёмом тона в конце (RISE_MIN). Нет ни одного годного - ещё 6
дублей один раз.

Голоса и типы - из записи установленного (art/sfx/pilot_types/report.tsv), а не из рулсета: здесь меняется только подача
уже записанных наборов. С 22.12 таблица снова та же, что в рулсете (S, V, SLAVE - V158, V159, V173, Vitali 19.12).
Мужские и нелюди не трогаются, прежние записи art/sfx/pilot_types остаются (откат - собрать без --live).

Выход: art/sfx/pilot_types_live/<V###>/<ru|en>/<файл>.t<N>.wav, state.json (продолжение с места). В мод ставит
build_pilot_voices.py --types --live --approval "...".

    py -3 tools/sfx/gen_pilot_live.py --list              голоса и реплики, без видеокарты
Запись - только через очередь видеокарты, интерпретатор VoiceFactory абсолютным путём (R-097):
    py -3 tools/gpuq.py add --name pilot-live-500 --prio 2 --preemptible -- I:/VoiceFactory/runtime/venv/Scripts/python.exe E:/OpenXCom/tools/sfx/gen_pilot_live.py
"""
import argparse
import json
import logging
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import voice_script                                  # noqa: E402  (только стандартная библиотека)

ROOT = HERE.parents[1]
SRC = ROOT / "art/sfx/pilot_types"
OUT = ROOT / "art/sfx/pilot_types_live"
VOICEPACK = ROOT / "art/sfx/voicepack"
# подача по событию: 5 из пробы (pilot_female_emotion_probe.PITCH, услышаны Vitali), 5 - тем же складом
PITCH = {"select": "eager, curious, smiling",
         "order": "confident, energetic, grinning",
         "attack": "fierce, shouting, excited",
         "escort": "confident, alert, smiling",
         "return": "relieved, cheerful, warm",
         "rebase": "upbeat, playful, curious",
         "wing": "commanding, energetic, rousing",
         "cancel": "wry, sighing, mildly annoyed",
         "damaged": "alarmed, urgent, loud",
         "noammo": "exasperated, annoyed, loud"}
CFG, STEPS = 2.0, 10
TAKES, TAKES_FIX = 6, 6
SEED_BASE = 24000                                    # сид = SEED_BASE + 100 * номер голоса + дубль
RISE_MIN = 1.0
log = logging.getLogger("gen_pilot_live")


def rows_installed():
    """[{voice, type, name, reg}] женских голосов из записи установленного, по одному на голос."""
    cards = {v["id"]: v for v in voice_script.parse()}
    rows, seen = [], set()
    for ln in (SRC / "report.tsv").read_text(encoding="utf-8-sig").splitlines()[1:]:
        f = ln.split("\t")
        vid, typ, name = f[0], f[1], f[2]
        if cards[vid]["reg"] == "Ж" and vid not in seen:
            seen.add(vid)
            rows.append({"voice": vid, "type": typ, "name": name, "reg": "Ж"})
    return rows


def load_state(vid):
    p = OUT / vid / "state.json"
    if p.exists():
        return json.loads(p.read_text(encoding="utf-8-sig"))
    src = json.loads((SRC / vid / "state.json").read_text(encoding="utf-8-sig"))
    items = {k: {x: it[x] for x in ("lang", "text", "ru", "part", "n", "file")} | {"takes": []}
             for k, it in src["items"].items()}
    return {"id": vid, "items": items}


def save_state(st):
    d = OUT / st["id"]
    d.mkdir(parents=True, exist_ok=True)
    tmp = d / "state.json.tmp"
    tmp.write_text(json.dumps(st, ensure_ascii=False, indent=0), encoding="utf-8-sig")
    tmp.replace(d / "state.json")


def good(GV, t):
    return "file" in t and t.get("band") and t["dur"] <= GV.LINE_MAX_S


def gen_takes(GV, eng, prof, card, st, vi, it, k0, count):
    import soundfile as sf
    import pilot_types_probe as P
    import pilot_female_emotion_probe as E
    G = GV.G
    for k in range(k0, k0 + count):
        take = {"take": k + 1}
        try:
            p = GV.GenParams(instruction=PITCH[it["part"]], seed=SEED_BASE + 100 * vi + k, cfg_value=CFG,
                             inference_timesteps=STEPS, style="neutral", extra={"force_controllable": True})
            wav, sr, _ = eng.generate(it["text"], prof, p)
            wav = G.post(wav, sr)
            path = OUT / st["id"] / it["lang"] / f"{it['file']}.t{k + 1}.wav"
            path.parent.mkdir(parents=True, exist_ok=True)
            sf.write(str(path), wav, sr, subtype="PCM_16")
            take.update(file=str(path.relative_to(OUT)).replace("\\", "/"), dur=round(len(wav) / sr, 2),
                        **P.judge_take(GV, card, wav, sr))
            if "?" in it["text"]:
                take["rise"] = E.rise_st(wav, sr)
        except Exception as e:
            take["error"] = str(e)[:300]
            log.warning("%s %s: %s", st["id"], it["text"], e)
        it["takes"].append(take)


def gen_pass(GV, states, cards, vis, jobs, more):
    if not jobs:
        return
    G = GV.G
    eng = GV.line_engine(G.C.load(G.VF))
    profs = {}
    t0 = last = time.time()
    for i, (vid, it) in enumerate(jobs, 1):
        if vid not in profs:
            vs = json.loads((VOICEPACK / vid / "voice.json").read_text(encoding="utf-8-sig"))
            if not vs.get("ref") or not vs.get("ref_text"):
                raise SystemExit(f"{vid}: в voice.json нет ref/ref_text")
            profs[vid] = GV.line_profile({"id": vid}, vs)
        st = states[vid]
        if more:
            gen_takes(GV, eng, profs[vid], cards[vid], st, vis[vid], it, len(it["takes"]), TAKES_FIX)
            it["fix_done"] = True
            it.pop("chosen", None)
        else:
            it["takes"] = []
            gen_takes(GV, eng, profs[vid], cards[vid], st, vis[vid], it, 0, TAKES)
            it["takes_done"] = True
        save_state(st)
        GV.yield_now()                                   # состояние уже сохранено
        if time.time() - last > 300:
            log.info("%s: %d/%d, %.0f мин", "ещё дубли" if more else "запись", i, len(jobs), (time.time() - t0) / 60)
            last = time.time()
    G.free(eng)
    log.info("%s: %d реплик за %.0f мин", "ещё дубли" if more else "запись", len(jobs), (time.time() - t0) / 60)


def choose_pass(GV, states, jobs):
    G = GV.G

    def hear(t, it):
        if "close" not in t:
            t["heard"] = G.heard(OUT / t["file"], it["lang"])
            t["close"] = round(G.closeness(it["text"], t["heard"]), 3)

    for vid, it in jobs:
        tk = [t for t in it["takes"] if "file" in t]
        if not tk:
            it["error"] = "ни одного дубля"
            continue
        q = "?" in it["text"]
        pick = None
        for t in sorted((t for t in tk if good(GV, t)),
                        key=lambda t: ((t.get("rise", 0) >= RISE_MIN) if q else 0, t["expr"]), reverse=True):
            hear(t, it)
            if t["close"] >= GV.CLOSE_LIVE:
                pick = t
                break
        if pick is None:
            for t in tk:
                hear(t, it)
            pick = max(tk, key=lambda t: (bool(t.get("band")), t["dur"] <= GV.LINE_MAX_S, t["close"], -t["dur"]))
        it["chosen"] = {k: pick[k] for k in ("take", "file", "dur", "band", "heard", "close", "expr") if k in pick}
        save_state(states[vid])
        GV.yield_now()
    GV.Q.free_asr()
    log.info("выбрано реплик: %d", len(jobs))


def write_report(rows, states):
    lines = ["\t".join(("голос", "тип", "имя", "реплик", "выбрано", "без годного дубля", "распознано ниже 0.85"))]
    for r in rows:
        items = list(states[r["voice"]]["items"].values())
        ch = [it["chosen"] for it in items if "chosen" in it]
        lines.append("\t".join(str(x) for x in (r["voice"], r["type"], r["name"], len(items), len(ch),
                                                 sum(not c.get("band") for c in ch),
                                                 sum(c["close"] < 0.85 for c in ch))))
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "report.tsv").write_text("\n".join(lines) + "\n", encoding="utf-8-sig")
    log.info("-> %s", OUT / "report.tsv")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true", help="голоса и реплики; без видеокарты")
    ap.add_argument("--voices", default="", help="через запятую: только эти голоса")
    ap.add_argument("--limit", type=int, default=0, help="проба: только первые N реплик каждого голоса")
    a = ap.parse_args()
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    rows = rows_installed()
    if a.voices:
        want = {v.strip() for v in a.voices.split(",") if v.strip()}
        rows = [r for r in rows if r["voice"] in want]
    states = {r["voice"]: load_state(r["voice"]) for r in rows}
    vis = {r["voice"]: i for i, r in enumerate(rows_installed()) if r["voice"] in states}
    jobs = [(vid, it) for vid, st in states.items() for it in st["items"].values()]
    if a.limit:
        jobs = [(vid, it) for vid in states for it in list(states[vid]["items"].values())[:a.limit]]
    bad = sorted({it["part"] for _v, it in jobs} - set(PITCH))
    if bad:
        raise SystemExit(f"нет подачи для событий {bad}")
    log.info("голосов %d (%s), реплик %d, записано %d, выбрано %d", len(states), " ".join(states), len(jobs),
             sum(bool(it.get("takes_done")) for _v, it in jobs), sum("chosen" in it for _v, it in jobs))
    if a.list:
        return
    import gen_voicepack as GV                           # окружение VoiceFactory
    cards = {v["id"]: v for v in voice_script.parse()}
    gen_pass(GV, states, cards, vis, [(v, it) for v, it in jobs if not it.get("takes_done")], False)
    choose_pass(GV, states, [(v, it) for v, it in jobs if "chosen" not in it and it["takes"]])
    fix = [(v, it) for v, it in jobs if not it.get("fix_done") and not any(good(GV, t) for t in it["takes"])]
    log.info("реплик без годного дубля: %d - ещё по %d", len(fix), TAKES_FIX)
    gen_pass(GV, states, cards, vis, fix, True)
    choose_pass(GV, states, [(v, it) for v, it in jobs if "chosen" not in it and it["takes"]])
    for st in states.values():
        save_state(st)
    write_report(rows, states)


if __name__ == "__main__":
    main()
