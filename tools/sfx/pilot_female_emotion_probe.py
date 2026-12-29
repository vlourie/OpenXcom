"""Проба живых женских голосов пилотов (тикет XP-000500: «женские ровные, просят живее»; Vitali 04.12: «делай как
просят»). Только проба для прослушивания: в мод hd, в движок и в art/sfx/voicepack (voice.json, опорные) ничего не
пишется, мужские наборы не трогаются; решает слух Vitali, «живее» цифрами не утверждается (R-509: expr грубая).

Голоса: Ж V001, V009, V014, V019, V901; мужской контроль V903 и V006 (копии нынешних, вариант M). События - реплики
карточки V901 (docs/research/voice-script-pilots.md): 03 select, 10 order, 17 attack, 49 damaged, 58 noammo, ru и en.
Мужскому контролю - те же номера карточки V903.

Варианты:
  A  контроль: нынешний выбранный дубль (art/sfx/pilot_types/<V###>/state.json; у V901/V903 - voicepack/<V###>/voice.json),
     радио как в build_pilot_voices (RADIO)
  B  подача 1-3 английскими словами по событию (PITCH), прежний опорный, cfg 2.0, steps 10, 6 дублей, выбор по expr и воротам
  C  B + живой опорный: опорная фраза голоса заново с сильной подачей (REF_PITCH), самый живой дубль в воротах 5-9 с
     (иначе 3-12 с), распознан близко к тексту; пишется только в _work/ref пробы
  D  B с cfg 1.2, steps 16
  E  A через мягкое радио (acompressor ratio 1.5, loudnorm LRA 11)
  M  мужской контроль: V903 и V006, копии нынешних через обычное радио

Выбор дубля - как gen_pilot_types.choose_pass: из годных по полосе/воротам и длине (<= LINE_MAX_S) самый живой по expr,
распознанный близко к тексту (CLOSE_LIVE); у select, где вопрос, сперва те, у кого тон в конце фразы растёт
(RISE_MIN, R-878). Нет ни одного годного - ещё 6 дублей один раз. Ворота - gen_voicepack.judge: полоса высоты (Ж >= 180 Гц),
у V019 и V901 ещё F3 и yin (R-367); у V001/V009/V014 (ORIG) полоса не применяется, но F3, yin и f0 >= 180 всё равно
меряются и пишутся в probe.tsv (столбец «строго»).

Выход: art/sfx/pilot_emotion_probe/<A|B|C|D|E|M>/<голос>/<событие>_<ru|en>.ogg (радио, ровно один дубль на ячейку),
probe.tsv, _work/ (state.json - продолжение с места, дубли, выбранные wav, опорные C). Готовое не переделывается.
Карту уступает: после каждой реплики проверяется GPUQ_YIELD_FILE, код 75.

    py -3 tools/sfx/pilot_female_emotion_probe.py --list           тексты, подача, откуда берётся A; без видеокарты
Запись - только через очередь видеокарты, интерпретатор VoiceFactory абсолютным путём (R-097):
    py -3 tools/gpuq.py add --name pilot-f-emotion-500 --prio 2 --preemptible -- D:/VoiceFactory/runtime/venv/Scripts/python.exe E:/OpenXCom/tools/sfx/pilot_female_emotion_probe.py --variants B,C,D --voices V001,V009,V014,V019,V901
Копии и мягкое радио (A, E, M) - на процессоре, тем же интерпретатором:
    D:/VoiceFactory/runtime/venv/Scripts/python.exe tools/sfx/pilot_female_emotion_probe.py --variants A,E,M
"""
import argparse
import json
import logging
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import voice_script                                  # noqa: E402  (только стандартная библиотека)
import pilot_types_probe as P                        # noqa: E402
import gen_pilot_types as T                          # noqa: E402

ROOT = HERE.parents[1]
OUT = ROOT / "art/sfx/pilot_emotion_probe"
WORK = OUT / "_work"
STATE = WORK / "state.json"
VOICEPACK = ROOT / "art/sfx/voicepack"
FEMALE = ("V001", "V009", "V014", "V019", "V901")
MALE = ("V903", "V006")
ALL_VARIANTS = ("A", "B", "C", "D", "E", "M")
GPU_VARIANTS = ("B", "C", "D")
LANGS = ("ru", "en")
# событие -> номер реплики карточки V901 (и V903)
EVENTS = {"select": "03", "order": "10", "attack": "17", "damaged": "49", "noammo": "58"}
# подача по событию: 1-3 английских слова в стиле voice_emotion_pilot.PART_STRONG (VoxCPM2: слова без скобок)
PITCH = {"select": "eager, curious, smiling",          # вопрос «Куда летим?» - с подъёмом
         "order": "confident, energetic, grinning",
         "attack": "fierce, shouting, excited",
         "damaged": "alarmed, urgent, loud",           # по карточке: напряжённо, но без истерики
         "noammo": "exasperated, annoyed, loud"}
REF_PITCH = "excited, lively, energetic"
PARAMS = {"B": (2.0, 10), "C": (2.0, 10), "D": (1.2, 16)}   # (cfg_value, inference_timesteps)
TAKES, TAKES_FIX = 6, 6
REF_TAKES, REF_TAKES_MORE = 8, 16                    # нет ни одного в воротах - один раз ещё 16
REF_DUR, REF_DUR_WIDE = (5.0, 9.0), (3.0, 12.0)
SEED_BASE = 14000                                    # сид = SEED_BASE + 1000 * номер голоса + 100 * событие + дубль (B и D с общими сидами)
RISE_MIN = 1.0                                       # полутонов: конец вопроса выше предыдущего звучания
RADIO_SOFT_FROM, RADIO_SOFT_TO = "ratio=3", "ratio=1.5"
log = logging.getLogger("pilot_female_emotion_probe")


# ---------- тексты ----------

def texts():
    """{(голос, событие): {ru, en}} - Ж из карточки V901, мужской контроль из V903."""
    cards = P.pilot_cards()
    out = {}
    for vid in FEMALE + MALE:
        card = cards["V901" if vid in FEMALE else "V903"]
        by_n = {ln["n"]: ln for ln in card["lines"]}
        for ev, n in EVENTS.items():
            out[(vid, ev)] = {"n": n, "ru": by_n[n]["ru"], "en": by_n[n]["en"], "part": by_n[n]["part"]}
    return out


def judge_cards():
    """Карточки для ворот: V001.. из сценария, V901 и V903 из карточек пилотов."""
    cards = {v["id"]: v for v in voice_script.parse()}
    cards.update(P.pilot_cards())
    return cards


def seed_of(vid, ev, k):
    order = FEMALE + MALE
    return SEED_BASE + 1000 * order.index(vid) + 100 * list(EVENTS).index(ev) + k


# ---------- нынешние выбранные дубли (A, M) ----------

def current_wav(vid, ev, lang, tx):
    """Путь к wav нынешнего выбранного дубля реплики или None: V901/V903 - voicepack/<V###>/voice.json (chosen, номер
    реплики), остальные - pilot_types/<V###>/state.json (chosen, ключ язык/текст)."""
    if vid in ("V901", "V903"):
        st = json.loads((VOICEPACK / vid / "voice.json").read_text(encoding="utf-8-sig"))
        for it in st["lines"]:
            if it.get("chosen") and it["lang"] == lang and it["n"] == tx["n"]:
                return VOICEPACK / it["file"]
        return None
    st = json.loads((T.OUT / vid / "state.json").read_text(encoding="utf-8-sig"))
    it = st["items"].get(T.key_of(lang, tx[lang]))
    return T.OUT / it["chosen"]["file"] if it and "chosen" in it else None


# ---------- состояние ----------

def load_state():
    if STATE.exists():
        return json.loads(STATE.read_text(encoding="utf-8-sig"))
    return {"cells": {}, "refs": {}}


def save_state(st):
    WORK.mkdir(parents=True, exist_ok=True)
    tmp = STATE.with_suffix(".json.tmp")
    tmp.write_text(json.dumps(st, ensure_ascii=False, indent=1), encoding="utf-8-sig")
    tmp.replace(STATE)


def cell_key(var, vid, ev, lang):
    return f"{var}/{vid}/{ev}/{lang}"


def rel_work(p):
    return str(Path(p).relative_to(WORK)).replace("\\", "/")


def ffmpeg():
    return shutil.which("ffmpeg") or "ffmpeg"


# ---------- измерения ----------

def rise_st(wav, sr):
    """Подъём тона в конце фразы, полутонов: медиана f0 последних ~0,15 с озвученного против предыдущих ~0,4 с."""
    import librosa
    import numpy as np
    y = np.asarray(wav, dtype=np.float32)
    hop = 512
    f0, voiced, _ = librosa.pyin(y, fmin=60, fmax=700, sr=sr, frame_length=2048, hop_length=hop)
    ok = voiced & ~np.isnan(f0)
    idx = np.flatnonzero(ok)
    if len(idx) < 12:
        return 0.0
    fps = sr / hop
    end = idx[-1]
    tail = [i for i in idx if end - i <= int(0.15 * fps)]
    body = [i for i in idx if int(0.15 * fps) < end - i <= int(0.55 * fps)]
    if len(tail) < 3 or len(body) < 4:
        return 0.0
    return round(float(12 * np.log2(np.median(f0[tail]) / np.median(f0[body]))), 2)


def measure(GV, card, wav, sr, ev=None):
    """Ворота gen_voicepack (+ R-509 для мужских) и всё, что нужно таблице: f0, F3, yin, expr, строгое прохождение
    (f0 >= 180, F3 >= 2550, yin >= 175 независимо от ORIG)."""
    import librosa
    import numpy as np
    j = P.judge_take(GV, card, wav, sr)
    if "f3" not in j:
        j["f3"] = GV.formant3(wav, sr)
        j["yin"] = round(float(np.median(librosa.yin(np.asarray(wav, dtype=np.float32), fmin=60, fmax=500, sr=sr,
                                                     frame_length=2048))), 1)
    j["strict"] = bool(j["f0"] >= 180 and j["f3"] >= GV.F3_MIN_LINE and j["yin"] >= GV.YIN_MIN)
    if ev == "select":
        j["rise"] = rise_st(wav, sr)
    return j


# ---------- копии A, E, M ----------

def encode(src, dst, soft=False):
    import build_pilot_voices as B
    dst.parent.mkdir(parents=True, exist_ok=True)
    af = B.RADIO.replace(RADIO_SOFT_FROM, RADIO_SOFT_TO).replace("LRA=7", "LRA=11") if soft else B.RADIO
    # bitexact: те же входы - те же байты Ogg (R-494); как B.encode
    subprocess.run([ffmpeg(), "-v", "error", "-y", "-i", str(src), "-af", af, "-ac", "1", "-ar", "22050",
                    "-c:a", "libvorbis", "-q:a", "4", "-fflags", "+bitexact", "-flags:a", "+bitexact", str(dst)],
                   check=True)


def copies(GV, st, variants, voices, tx, cards):
    """A (и E, M): wav нынешнего дубля -> _work/<var>/..., радио -> ogg; измерения кладутся в состояние."""
    import soundfile as sf
    n = 0
    for var in variants:
        pool = MALE if var == "M" else FEMALE
        for vid in voices:
            if vid not in pool:
                continue
            for ev in EVENTS:
                for lang in LANGS:
                    key = cell_key(var, vid, ev, lang)
                    src = current_wav(vid, ev, lang, tx[(vid, ev)])
                    if src is None or not src.exists():
                        log.warning("%s: нет нынешнего дубля", key)
                        st["cells"][key] = {"var": var, "voice": vid, "ev": ev, "lang": lang,
                                            "text": tx[(vid, ev)][lang], "error": "нет нынешнего дубля"}
                        continue
                    wav_dst = WORK / ("A" if var in ("E",) else var) / vid / f"{ev}_{lang}.wav"
                    wav_dst.parent.mkdir(parents=True, exist_ok=True)
                    if not wav_dst.exists():
                        shutil.copyfile(src, wav_dst)
                    ogg = OUT / var / vid / f"{ev}_{lang}.ogg"
                    if not ogg.exists() or ogg.stat().st_mtime < wav_dst.stat().st_mtime:
                        encode(wav_dst, ogg, soft=var == "E")
                    old = st["cells"].get(key)
                    if not old or "metrics" not in old:
                        wav, sr = sf.read(str(wav_dst), dtype="float32")
                        m = measure(GV, cards[vid], wav, sr, ev)
                        m["dur"] = round(len(wav) / sr, 2)
                        st["cells"][key] = {"var": var, "voice": vid, "ev": ev, "lang": lang,
                                            "text": tx[(vid, ev)][lang], "src": str(src.relative_to(ROOT)).replace("\\", "/"),
                                            "metrics": m, "ogg": str(ogg.relative_to(OUT)).replace("\\", "/")}
                    n += 1
            save_state(st)
    log.info("копий A/E/M: %d", n)


# ---------- запись B, C, D ----------

def profile_of(GV, vid, ref=None):
    vs = json.loads((VOICEPACK / vid / "voice.json").read_text(encoding="utf-8-sig"))
    if not vs.get("ref") or not vs.get("ref_text"):
        raise SystemExit(f"{vid}: в voice.json нет ref/ref_text")
    if ref:                                           # живой опорный C: только из папки пробы, текст тот же
        return GV.VoiceProfile(vid, GV.LINE_ENGINE, {"neutral": [{"wav": str(WORK / ref), "text": vs["ref_text"]}]})
    return GV.line_profile({"id": vid}, vs)


def params_of(GV, var, ev, vid, k):
    cfg, steps = PARAMS[var]
    return GV.GenParams(instruction=PITCH[ev], seed=seed_of(vid, ev, k), cfg_value=cfg, inference_timesteps=steps,
                        style="neutral", extra={"force_controllable": True})


def gen_takes(GV, eng, st, cell, prof, card, var, vid, ev, lang, text, k0, count):
    import soundfile as sf
    G = GV.G
    d = WORK / "_takes" / var / vid
    d.mkdir(parents=True, exist_ok=True)
    for k in range(k0, k0 + count):
        take = {"take": k + 1}
        try:
            wav, sr, _ = eng.generate(text, prof, params_of(GV, var, ev, vid, k))
            wav = G.post(wav, sr)
            path = d / f"{ev}_{lang}.t{k + 1}.wav"
            sf.write(str(path), wav, sr, subtype="PCM_16")
            take.update(file=rel_work(path), dur=round(len(wav) / sr, 2), **measure(GV, card, wav, sr, ev))
        except Exception as e:
            take["error"] = str(e)[:300]
            log.warning("%s %s %s %s: %s", var, vid, ev, lang, e)
        cell["takes"].append(take)


def living_refs(GV, st, voices, cards):
    """C: кандидаты живой опорной фразы - опорный голоса, текст опорного, сильная подача. Выбор после распознавания."""
    import soundfile as sf
    G = GV.G
    todo = [(v, False) for v in voices if "cands" not in st["refs"].setdefault(v, {})]
    todo += [(v, True) for v in voices if "cands" in st["refs"][v] and "chosen" not in st["refs"][v]
             and not st["refs"][v].get("more_done") and not any(c.get("band") for c in st["refs"][v]["cands"])]
    if not todo:
        return
    eng = GV.line_engine(G.C.load(G.VF))
    for vid, more in todo:
        vs = json.loads((VOICEPACK / vid / "voice.json").read_text(encoding="utf-8-sig"))
        prof = profile_of(GV, vid)
        d = WORK / "ref" / vid
        d.mkdir(parents=True, exist_ok=True)
        cands = list(st["refs"][vid]["cands"]) if more else []
        for k in range(len(cands), len(cands) + (REF_TAKES_MORE if more else REF_TAKES)):
            c = {"take": k + 1}
            try:
                seed = SEED_BASE + 2000 + 100 * FEMALE.index(vid) + k if more else SEED_BASE + 900 + 10 * FEMALE.index(vid) + k
                p = GV.GenParams(instruction=REF_PITCH, seed=seed, cfg_value=2.0,
                                 inference_timesteps=10, style="neutral", extra={"force_controllable": True})
                wav, sr, _ = eng.generate(vs["ref_text"], prof, p)
                wav = G.post(wav, sr)
                path = d / f"live.t{k + 1}.wav"
                sf.write(str(path), wav, sr, subtype="PCM_16")
                c.update(file=rel_work(path), dur=round(len(wav) / sr, 2), **measure(GV, cards[vid], wav, sr))
            except Exception as e:
                c["error"] = str(e)[:300]
                log.warning("опорный C %s: %s", vid, e)
            cands.append(c)
        st["refs"][vid]["cands"] = cands
        st["refs"][vid]["more_done"] = more
        save_state(st)
        log.info("%s: кандидатов живого опорного %d", vid, len(cands))
        GV.yield_now()
    G.free(eng)


def choose_refs(GV, st, voices):
    G = GV.G
    for vid in voices:
        r = st["refs"].get(vid)
        if not r or "chosen" in r or not r.get("cands"):
            continue
        vs = json.loads((VOICEPACK / vid / "voice.json").read_text(encoding="utf-8-sig"))
        cs = [c for c in r["cands"] if "file" in c]
        for c in sorted((c for c in cs if c["band"] and REF_DUR_WIDE[0] <= c["dur"] <= REF_DUR_WIDE[1]),
                        key=lambda c: (REF_DUR[0] <= c["dur"] <= REF_DUR[1], c["expr"]), reverse=True):
            if "close" not in c:
                c["heard"] = G.heard(WORK / c["file"], "ru" if any("а" <= ch <= "я" for ch in vs["ref_text"].lower())
                                     else "en")
                c["close"] = round(G.closeness(vs["ref_text"], c["heard"]), 3)
            if c["close"] >= GV.CLOSE_LIVE:
                r["chosen"] = c
                r.pop("error", None)
                break
        if "chosen" not in r:
            r["error"] = "нет живого опорного в воротах, распознанного близко к тексту"
            log.warning("%s: %s", vid, r["error"])
        else:
            log.info("%s: живой опорный дубль %d, %.1f с, f0 %.0f, expr %.2f (прежний опорный %.0f Гц)", vid,
                     r["chosen"]["take"], r["chosen"]["dur"], r["chosen"]["f0"], r["chosen"]["expr"], vs.get("ref_f0", 0))
        save_state(st)
    GV.Q.free_asr()


def record(GV, st, var, voices, tx, cards):
    G = GV.G
    todo = [(vid, ev, lang) for vid in voices for ev in EVENTS for lang in LANGS
            if not st["cells"].get(cell_key(var, vid, ev, lang), {}).get("takes_done")]
    if not todo:
        return
    eng = GV.line_engine(G.C.load(G.VF))
    profs = {}
    t0 = time.time()
    for i, (vid, ev, lang) in enumerate(todo, 1):
        if var == "C":
            ref = st["refs"].get(vid, {}).get("chosen")
            if not ref:
                continue                              # без живого опорного C голоса нет
            prof_key = (vid, ref["file"])
            if prof_key not in profs:
                profs[prof_key] = profile_of(GV, vid, ref["file"])
            prof = profs[prof_key]
        else:
            if vid not in profs:
                profs[vid] = profile_of(GV, vid)
            prof = profs[vid]
        key = cell_key(var, vid, ev, lang)
        text = tx[(vid, ev)][lang]
        cell = st["cells"][key] = {"var": var, "voice": vid, "ev": ev, "lang": lang, "text": text, "takes": []}
        gen_takes(GV, eng, st, cell, prof, cards[vid], var, vid, ev, lang, text, 0, TAKES)
        cell["takes_done"] = True
        save_state(st)
        log.info("%s %s %s %s: дублей %d, в воротах %d [%d/%d, %.0f мин]", var, vid, ev, lang, len(cell["takes"]),
                 sum(1 for t in cell["takes"] if t.get("band") and t["dur"] <= GV.LINE_MAX_S), i, len(todo),
                 (time.time() - t0) / 60)
        GV.yield_now()
    G.free(eng)


def good(GV, t):
    return "file" in t and t["band"] and t["dur"] <= GV.LINE_MAX_S


def fix_weak(GV, st, var, voices, tx, cards):
    """Ячейкам, где нет ни одного дубля в воротах и по длине, - ещё TAKES_FIX дублей, один раз."""
    G = GV.G
    weak = [c for c in st["cells"].values() if c["var"] == var and c["voice"] in voices and c.get("takes_done")
            and not c.get("fix_done") and not any(good(GV, t) for t in c["takes"])]
    if not weak:
        return
    log.info("%s: ячеек без годного дубля %d - ещё %d дублей", var, len(weak), TAKES_FIX)
    eng = GV.line_engine(G.C.load(G.VF))
    for c in weak:
        vid = c["voice"]
        ref = st["refs"].get(vid, {}).get("chosen") if var == "C" else None
        prof = profile_of(GV, vid, ref["file"] if ref else None)
        gen_takes(GV, eng, st, c, prof, cards[vid], var, vid, c["ev"], c["lang"], c["text"], len(c["takes"]), TAKES_FIX)
        c["fix_done"] = True
        save_state(st)
        GV.yield_now()
    G.free(eng)


def choose(GV, st, var, voices):
    """Один дубль на ячейку: по expr среди годных, распознанный близко к тексту; у select сперва с подъёмом в конце."""
    import shutil as sh
    G = GV.G
    n = 0
    for c in st["cells"].values():
        if c["var"] != var or c["voice"] not in voices or not c.get("takes_done") or "chosen" in c:
            continue
        tk = [t for t in c["takes"] if "file" in t]
        if not tk:
            c["error"] = "ни одного дубля"
            continue

        def hear(t):
            if "close" not in t:
                t["heard"] = G.heard(WORK / t["file"], c["lang"])
                t["close"] = round(G.closeness(c["text"], t["heard"]), 3)
        pick = None
        order = sorted((t for t in tk if good(GV, t)),
                       key=lambda t: ((t.get("rise", 0) >= RISE_MIN) if c["ev"] == "select" else 0, t["expr"]),
                       reverse=True)
        for t in order:
            hear(t)
            if t["close"] >= GV.CLOSE_LIVE:
                pick = t
                break
        if pick is None:
            for t in tk:
                hear(t)
            pick = max(tk, key=lambda t: (t["band"], t["dur"] <= GV.LINE_MAX_S, t["close"], -t["dur"]))
        dst = WORK / var / c["voice"] / f"{c['ev']}_{c['lang']}.wav"
        dst.parent.mkdir(parents=True, exist_ok=True)
        sh.copyfile(WORK / pick["file"], dst)
        c["chosen"] = {k: pick[k] for k in pick if k not in ("file",)}
        c["chosen"]["file"] = rel_work(dst)
        n += 1
        save_state(st)
        GV.yield_now()
    GV.Q.free_asr()
    log.info("%s: выбрано реплик %d", var, n)


# ---------- радио и таблица (без видеокарты) ----------

def encode_chosen(st, variants):
    n = 0
    for c in st["cells"].values():
        if c["var"] not in variants or "chosen" not in c:
            continue
        wav = WORK / c["chosen"]["file"]
        ogg = OUT / c["var"] / c["voice"] / f"{c['ev']}_{c['lang']}.ogg"
        if not ogg.exists() or ogg.stat().st_mtime < wav.stat().st_mtime:
            encode(wav, ogg)
        c["ogg"] = str(ogg.relative_to(OUT)).replace("\\", "/")
        n += 1
    return n


def radio_expr(st):
    """expr готового ogg (после радио): у E и A одинаковый сырой дубль, разница только в сжатии динамики."""
    import soundfile as sf
    import gen_voicepack as GV
    for c in st["cells"].values():
        if "ogg" in c and "radio_expr" not in c:
            wav, sr = sf.read(str(OUT / c["ogg"]), dtype="float32")
            c["radio_expr"] = GV.expr(wav, sr)["expr"]


def write_tsv(st):
    radio_expr(st)
    head = ("вариант", "голос", "событие", "язык", "файл", "f0", "F3", "yin", "expr", "ворота", "строго", "длительность, с",
            "подъём в конце, пт", "близость", "услышано", "дублей", "текст", "expr радио")
    rows = []
    for c in st["cells"].values():
        m = c.get("chosen") or c.get("metrics")
        if not m or "ogg" not in c:
            continue
        gate = "да" if m.get("band") and (m.get("dur", 0) <= 3.0) else "нет"
        if c["var"] in ("A", "E", "M"):
            gate = "да" if m.get("band") else "нет"          # нынешние дубли: ворота по полосе и тембру, длина не судится
        rows.append((c["var"], c["voice"], c["ev"], c["lang"], c["ogg"], m.get("f0", ""), m.get("f3", ""), m.get("yin", ""),
                     m.get("expr", ""), gate, "да" if m.get("strict") else "нет", m.get("dur", ""), m.get("rise", ""),
                     m.get("close", ""), str(m.get("heard", "")).replace("\t", " "), len(c.get("takes", [])), c["text"],
                     c.get("radio_expr", "")))
    order = {v: i for i, v in enumerate(ALL_VARIANTS)}
    rows.sort(key=lambda r: (order[r[0]], (FEMALE + MALE).index(r[1]), list(EVENTS).index(r[2]), r[3]))
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "probe.tsv").write_text("\n".join("\t".join(str(x) for x in r) for r in [head] + rows) + "\n",
                                   encoding="utf-8-sig")
    log.info("probe.tsv: %d строк -> %s", len(rows), OUT / "probe.tsv")
    return rows


def print_list(tx):
    for (vid, ev), t in tx.items():
        if vid in ("V001", "V903"):
            print(f"{ev:8} карточка #{t['n']}  [{PITCH[ev]}]  ru: {t['ru']}  | en: {t['en']}   (Ж V901 / М V903)")
    for vid in FEMALE + MALE:
        for ev in EVENTS:
            for lang in LANGS:
                src = current_wav(vid, ev, lang, tx[(vid, ev)])
                print(f"A {vid} {ev:8} {lang}: {src and src.relative_to(ROOT)}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true", help="тексты, подача и откуда берётся A; без видеокарты")
    ap.add_argument("--variants", default="A,B,C,D,E,M", help="через запятую; B,C,D - видеокарта (только через gpuq)")
    ap.add_argument("--voices", default="", help="через запятую; по умолчанию Ж и М, каждому варианту свои")
    ap.add_argument("--encode", action="store_true", help="только радио и probe.tsv из уже выбранного")
    a = ap.parse_args()
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8")
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    tx = texts()
    if a.list:
        print_list(tx)
        return
    variants = [v.strip() for v in a.variants.split(",") if v.strip()]
    bad = set(variants) - set(ALL_VARIANTS)
    if bad:
        raise SystemExit(f"--variants: неизвестно {sorted(bad)}")
    voices = [v.strip() for v in a.voices.split(",") if v.strip()] or list(FEMALE + MALE)
    bad = set(voices) - set(FEMALE + MALE)
    if bad:
        raise SystemExit(f"--voices: неизвестно {sorted(bad)}")
    st = load_state()
    if a.encode:
        encode_chosen(st, variants)
        write_tsv(st)
        save_state(st)
        return
    import gen_voicepack as GV                           # окружение VoiceFactory
    cards = judge_cards()
    cpu = [v for v in variants if v in ("A", "E", "M")]
    if cpu:
        copies(GV, st, cpu, voices, tx, cards)
    gpu = [v for v in variants if v in GPU_VARIANTS]
    fem = [v for v in voices if v in FEMALE]
    for var in gpu:
        if var == "C":
            living_refs(GV, st, fem, cards)
            choose_refs(GV, st, fem)
        record(GV, st, var, fem, tx, cards)
        fix_weak(GV, st, var, fem, tx, cards)
        choose(GV, st, var, fem)
        encode_chosen(st, [var])
        save_state(st)
    write_tsv(st)
    save_state(st)


if __name__ == "__main__":
    main()
