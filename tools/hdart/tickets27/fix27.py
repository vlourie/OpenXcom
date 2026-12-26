# Круг 27 страницы «Решения по тикетам»: XP-000657 (STR_PINUP_010, C_010_CPAL) и XP-000658 (STR_GOVT_PILOT, UPed_Govt_Pilot).
# Модель рисует ТОЛЬКО под маской (как tickets23/ph_top.py): на каждом шаге латенты вне маски - прежний рисунок.
#   arm    руки средней: зебра вместо кожи, локоть-конус, перчатка на колене слилась с бронёй
#   hand   кисть правой: руки скрещены, пальцы - её левой руки в чёрной перчатке, в HD перчатка ушла в чёрное
#   head   голова пилота: очки кривые, вершина шлема срезана остатком оригинала
#   body   пилот целиком (вариант Б): то же и кисти с лесенкой, ботинки, штанины; черновик - готовая голова (--from)
#   python tools/hdart/tickets27/fix27.py --prep arm hand head
#   py -3 tools/gpuq.py add --name tk27 --prio 2 --preemptible -- E:/train/.venv-train/Scripts/python.exe E:/OpenXCom/tools/hdart/tickets27/fix27.py --paint arm hand head
#   python tools/hdart/tickets27/fix27.py --finish arm hand head         листы art/tickets27/sheet_<имя>.png
import argparse
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
W = ROOT / "art/tickets27"
UI = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/UI"
PIN, PIL = UI / "C_010_CPAL.png", UI / "UPed_Govt_Pilot.png"

KEEP = " Keep the style, the light, the grain and the muted colours of the picture. Everything else stays as it is."
ARM = dict(
    base=PIN, box=(500, 200, 820, 416), k=4,
    mask=[[(556, 214), (566, 207), (584, 212), (598, 232), (600, 256), (592, 280), (580, 306), (578, 322), (592, 330), (612, 340), (628, 348),
           (646, 362), (650, 388), (642, 408), (622, 412), (606, 392), (594, 372), (566, 366), (540, 358), (520, 350), (514, 334), (522, 314), (532, 292),
           (540, 262), (546, 236)],
          [(722, 236), (740, 226), (758, 236), (764, 262), (766, 290), (760, 314), (746, 326), (732, 322), (720, 304), (714, 282), (716, 256)]],
    runs=[(.92, 0), (1.0, 0), (1.0, 1), (1.0, 2)],
    prompt="The two bare arms and the blue glove in this picture of an adult woman soldier are only a rough flat sketch. Repaint them as a finished picture with real anatomy, detail and light, matching the rest. Her bare arm at the left is a healthy, athletic adult arm: rounded shoulder, "
           "biceps, a strong elbow and a full forearm, natural smooth skin with soft shading and a few thin faded grey tattoo lines. The forearm ends with a "
           "hand in a blue-grey tactical glove with clearly drawn fingers resting on her armoured knee. Her other arm at the right is bent, the rounded "
           "elbow points down and the forearm goes up to the rifle on her shoulder, the same natural skin." + KEEP,
    neg="zebra stripes, black stripes on skin, flayed skin, exposed muscle, bones, thin arm, stump, cone, missing hand, extra fingers, extra arm, "
        "text, watermark, blur, noise")
HAND = dict(
    base=PIN, box=(888, 180, 1112, 340), k=5,
    mask=[[(974, 202), (990, 196), (1010, 202), (1030, 212), (1050, 214), (1062, 232), (1080, 252), (1100, 280), (1098, 306), (1084, 318), (1056, 314),
           (1030, 300), (1010, 286), (996, 280), (984, 282), (974, 272), (972, 252), (974, 230)]],
    runs=[(.92, 0), (1.0, 0), (1.0, 1), (1.0, 2)],
    prompt="The dark glove and the dark sleeve in this picture of an adult woman soldier with folded arms are only a rough flat sketch. Repaint them as a finished picture with real anatomy, detail and light, matching the rest. Her bare forearm comes from the left and is tucked under her other hand. "
           "That other hand wears a black leather fingerless glove: the back of the hand, the knuckles, the seams and the wrist strap are clearly visible "
           "with soft grey highlights, and four natural relaxed fingers lie side by side, pointing to the left. The gloved hand continues to the right "
           "into a forearm in a black padded sleeve with an elbow pad." + KEEP,
    neg="two left hands, broken wrist, fingers growing from the wrong side, extra fingers, sixth finger, fused fingers, claws, ball, black blob, "
        "flat black area, text, watermark, blur, noise")
HEAD = dict(
    base=PIL, box=(910, 180, 1070, 340), k=6.4,
    mask=[[(948, 236), (956, 216), (972, 203), (990, 200), (1010, 204), (1024, 218), (1031, 240), (1029, 262), (1020, 284), (1018, 296), (1004, 301),
           (984, 300), (966, 292), (956, 282), (947, 262)]],
    runs=[(.80, 0), (.92, 0), (1.0, 0), (1.0, 1)],
    prompt="The head in this picture of a military pilot is only a rough flat sketch. Repaint it as a finished realistic painting with detail and light, the same size and place, on the same plain dark violet background. The pilot wears a smooth round grey flight helmet and aviator "
           "goggles: one straight dark frame with two equal lenses on the same level, symmetrical about the nose, calm bluish reflections. A straight nose, "
           "a closed mouth, a firm chin, orange-tanned skin, a thin headset microphone at the corner of the mouth." + KEEP,
    neg="crossed eyes, uneven lenses, tilted goggles, asymmetrical eyes, cartoon, flat top, pixels, jagged edges, visor, beard, text, watermark, blur, noise")
BODY = dict(
    base=PIL, box=(860, 190, 1116, 606), k=3,
    mask=[[(940, 200), (1036, 200), (1040, 286), (1078, 306), (1112, 380), (1112, 470), (1076, 470), (1080, 500), (1096, 600), (1010, 602), (1000, 480),
           (988, 440), (976, 480), (960, 602), (880, 602), (890, 520), (900, 470), (864, 470), (864, 380), (904, 306), (938, 286)]],
    runs=[(1.0, 0), (1.0, 1), (.92, 0), (1.0, 2)],
    prompt="The hips, the lower trouser legs and the boots in this full-length picture of a military pilot are only a rough flat sketch. Repaint the "
           "whole suit, the hands and the boots as one finished realistic painting with fabric folds, detail and light, the same pose, size and place, "
           "on the same plain dark violet background. Grey flight helmet, aviator goggles with two "
           "equal lenses on the same level, a microphone. A dark grey zipped flight suit with rolled sleeves, a red shoulder patch and a red chest badge, "
           "loose trousers with thigh pockets and natural folds, solid black leather boots with laces, clearly visible. Orange-tanned forearms, natural "
           "hands with five fingers, smooth clean outlines." + KEEP,
    neg="holes in the trousers, missing boots, transparent legs, pixels, jagged edges, stairs, extra fingers, crossed eyes, uneven lenses, text, "
        "watermark, shadow on the floor, scenery, blur, noise")
# вариант Б картинки 657 - рисованная манера оригинала (style_03): те же руки плюс изломанные лица
PINB = ROOT / "art/pedia_regen/style_03/C_010_CPAL__style__v1.png"
INK = " A hand-painted comic illustration with clean dark ink outlines and soft flat shading, not a photograph."
RB = [(.92, 0), (1.0, 0), (1.0, 1)]
FNEG = "photo, scar, crack, broken lines across the face, seam, mask, crooked mouth, extra mouth, teenager, child, text, watermark, blur, noise"
FACE1 = dict(
    base=PINB, box=(580, 80, 740, 240), k=6.4,
    mask=[[(612, 158), (630, 150), (656, 160), (676, 172), (688, 180), (684, 200), (672, 216), (656, 226), (640, 222), (624, 206), (614, 184)]],
    runs=[(.70, 0), (.85, 0), (1.0, 0)],
    prompt="Retouch the face in this comic illustration: an adult woman soldier of about thirty with blonde hair, a confident look from under the fringe, "
           "both eyes clean and level, a straight nose drawn with one short line, one neat closed mouth with a slight smirk, smooth skin." + INK + KEEP,
    neg=FNEG)
FACE2 = dict(
    base=PINB, box=(900, 40, 1060, 200), k=6.4,
    mask=[[(962, 88), (984, 82), (1010, 84), (1026, 88), (1026, 108), (1018, 126), (1002, 140), (988, 140), (974, 128), (964, 110)]],
    runs=[(.70, 0), (.85, 0), (1.0, 0)],
    prompt="Retouch the face in this comic illustration: a calm adult woman soldier of about thirty with long dark blue hair and a straight fringe, looking "
           "down to the side, both eyes clean and matching, a straight nose drawn with one short line, one small neat closed mouth, smooth skin." + INK + KEEP,
    neg=FNEG)
FACE3 = dict(
    base=PINB, box=(240, 190, 400, 350), k=6.4,
    mask=[[(287, 250), (300, 246), (320, 252), (336, 246), (350, 252), (350, 272), (346, 288), (332, 303), (318, 311), (304, 301), (292, 287), (287, 268)]],
    runs=[(.85, 0), (1.0, 0), (1.0, 1)],
    prompt="Retouch the face in this comic illustration: an adult woman soldier of about thirty with short blonde hair and a fringe, a confident look straight "
           "ahead, both eyes clean, level and matching, a straight nose drawn with one short line, one neat closed mouth with a slight smile, smooth skin." + INK + KEEP,
    neg=FNEG)
JOBS = dict(arm=ARM, hand=HAND, head=HEAD, body=BODY, face1=FACE1, face2=FACE2, face3=FACE3,
            armb=dict(ARM, base=PINB, runs=RB, prompt=ARM["prompt"] + INK), handb=dict(HAND, base=PINB, runs=RB, prompt=HAND["prompt"] + INK))


def poly(pts, box, k, s=0.):
    """Многоугольник в координатах картинки 1280x800 -> маска окна в точках модели, край сглажен."""
    import cv2
    w, h = round((box[2] - box[0]) * k), round((box[3] - box[1]) * k)
    m = np.zeros((h, w), np.uint8)
    p = (np.array(pts, np.float32) - np.array(box[:2], np.float32)) * k
    cv2.fillPoly(m, [np.round(p * 16).astype(np.int32)], 255, cv2.LINE_AA, 4)
    m = m.astype(np.float32) / 255
    return cv2.GaussianBlur(m, (0, 0), s) if s else m


def limb(d, m, skin, dark, side=0.):
    """Округлая рука: светлее к середине, темнее к краям."""
    import cv2
    t = cv2.distanceTransform((m > .5).astype(np.uint8), cv2.DIST_L2, 5)
    t = np.clip(cv2.GaussianBlur(t / max(t.max() * .62, 1), (0, 0), 7), 0, 1)
    t = np.clip(t ** .7 + side, 0, 1)[..., None]
    a = m[..., None]
    return d * (1 - a) + (np.array(dark, np.float32) * (1 - t) + np.array(skin, np.float32) * t) * a


def draft(name, d, box, k):
    import cv2
    P = lambda pts, s=1.5: poly(pts, box, k, s)
    if name in ("arm", "armb"):
        old = d.copy()
        skin, dark = ((214, 182, 158), (112, 80, 66)) if name == "arm" else ((240, 214, 172), (168, 126, 92))
        up = P([(560, 214), (572, 211), (584, 218), (594, 236), (594, 258), (586, 284), (576, 308), (570, 326), (548, 336), (528, 326), (532, 304), (540, 276), (546, 248), (550, 228)])
        fore = P([(526, 318), (546, 312), (566, 320), (590, 334), (614, 346), (622, 354), (614, 372), (590, 368), (560, 362), (536, 356), (520, 344), (518, 330)])
        elbow = P([(724, 240), (740, 230), (754, 240), (759, 262), (761, 288), (755, 308), (744, 318), (732, 314), (722, 296), (718, 272)])
        d = limb(d, up, skin, dark)
        d = limb(d, fore, skin, dark, .05)
        d = limb(d, elbow, skin, dark)
        t = np.clip((120 - cv2.GaussianBlur(old, (0, 0), 3).mean(-1)) / 120, 0, 1) * np.maximum(np.maximum(up, fore), elbow)      # след татуировки
        d = d * (1 - .22 * t[..., None])
        glove = P([(608, 348), (626, 346), (642, 360), (646, 382), (640, 400), (626, 408), (614, 398), (606, 378), (604, 362)])
        d = limb(d, glove, (92, 112, 142), (30, 38, 54))
        for x in (0, 9, 18):                                                   # щели между пальцами
            d = d * (1 - .6 * P([(614 + x, 382), (617 + x, 381), (622 + x, 402), (619 + x, 404)], 2)[..., None])
    if name in ("hand", "handb"):
        ball = P([(980, 248), (994, 247), (1006, 258), (1004, 272), (992, 274), (984, 264)])
        d = limb(d, ball, (150, 124, 104), (70, 54, 44))                       # запястье уходит под перчатку
        back = P([(1024, 214), (1038, 222), (1034, 244), (1022, 262), (1008, 268), (1000, 258), (1006, 250), (1016, 244), (1022, 232)])
        d = limb(d, back, (74, 76, 78), (22, 23, 25))
        arm = P([(1046, 226), (1062, 240), (1084, 262), (1096, 284), (1088, 308), (1062, 306), (1036, 288), (1022, 268), (1034, 244)], 2.5)
        d = limb(d, arm, (58, 60, 64), (16, 17, 19))
    if name == "head":
        bg = np.array([26, 11, 34], np.float32)
        d = d * (1 - P([(972, 200), (1012, 200), (1012, 211), (972, 211)], 1)[..., None]) + bg * P([(972, 200), (1012, 200), (1012, 211), (972, 211)], 1)[..., None]
        yy, xx = np.mgrid[0:d.shape[0], 0:d.shape[1]].astype(np.float32)
        X, Y = xx / k + box[0], yy / k + box[1]
        sm = lambda v, w: np.clip(v / w + .5, 0, 1)
        r = np.hypot((X - 990.5) / 33, (Y - 243) / 37)
        cap = sm(1 - r, .03) * sm(252 - Y, 3)                                  # купол шлема
        q = np.clip(1 - np.hypot((X - 982) / 40, (Y - 226) / 40), 0, 1)[..., None]
        d = d * (1 - cap[..., None]) + (np.array([44, 48, 54], np.float32) * (1 - q) + np.array([104, 112, 116], np.float32) * q) * cap[..., None]
        face = P([(973, 246), (1012, 246), (1014, 262), (1010, 280), (1000, 291), (988, 291), (977, 281), (972, 264)], 2)
        d = limb(d, face, (222, 124, 52), (120, 44, 14))
        rr = lambda cx, cy, hw, hh, c: np.hypot(np.maximum(np.abs(X - cx) - hw + c, 0), np.maximum(np.abs(Y - cy) - hh + c, 0)) - c     # скруглённый прямоугольник
        band = sm(-rr(992, 256, 22, 8.5, 5), .6)
        d = d * (1 - band[..., None]) + np.array([30, 28, 32], np.float32) * band[..., None]
        for cx in (982, 1002):
            g = sm(-rr(cx, 256.5, 8.2, 5.8, 4), .6)[..., None]
            q = np.clip((Y - 250) / 13, 0, 1)[..., None]
            d = d * (1 - g) + (np.array([128, 148, 170], np.float32) * (1 - q) + np.array([34, 44, 66], np.float32) * q) * g
        d = d * (1 - .45 * P([(989, 262), (995, 262), (997, 273), (992, 275), (987, 273)], 6)[..., None])
        d = d * (1 - .55 * P([(984, 279), (1001, 279), (999, 282), (986, 282)], 3)[..., None])
    if name == "body":
        def cloth(d, pts, lit=(82, 86, 94), dark=(30, 31, 39), s=2.5):         # ткань видна только там, где в файле дыра: светлое остаётся
            m = P(pts, s)
            f = limb(np.zeros_like(d), np.clip(m, 0, 1), lit, dark)
            return d * (1 - m[..., None]) + np.maximum(d, f) * m[..., None]
        d = cloth(d, [(952, 384), (966, 372), (1014, 372), (1030, 384), (1010, 404), (992, 412), (976, 404)], (62, 65, 72), (26, 26, 33))
        d = cloth(d, [(926, 470), (968, 470), (965, 496), (961, 520), (956, 536), (944, 546), (926, 544), (911, 534), (909, 520), (918, 500), (922, 482)])
        d = cloth(d, [(1013, 470), (1044, 464), (1052, 488), (1062, 506), (1066, 524), (1056, 536), (1038, 541), (1024, 533), (1018, 508), (1014, 486)])
        boot, bd = (58, 58, 62), (17, 17, 20)
        for pts in ([(918, 541), (942, 541), (943, 560), (944, 580), (900, 580), (904, 573), (916, 563)],
                    [(1036, 538), (1058, 538), (1062, 562), (1074, 571), (1080, 580), (1036, 580)]):
            d = cloth(d, pts, boot, bd, 1.5)
        for pts in ([(897, 580), (944, 580), (944, 588), (896, 588)], [(1036, 580), (1082, 580), (1084, 588), (1036, 588)]):
            m = P(pts, 1)[..., None]
            d = d * (1 - m) + np.array([44, 44, 48], np.float32) * m
    return d


def prep(name, src):
    j = JOBS[name]
    box, k = j["box"], j["k"]
    im = Image.open(src or j["base"]).convert("RGB").crop(box)
    size = (round((box[2] - box[0]) * k), round((box[3] - box[1]) * k))
    assert not (size[0] % 32 or size[1] % 32) or True, size
    d = np.asarray(im.resize(size, Image.LANCZOS)).astype(np.float32)
    d = np.clip(draft(name, d, box, k), 0, 255).astype(np.uint8)
    m = np.clip(sum(poly(p, box, k) for p in j["mask"]), 0, 1)
    Image.fromarray(d).save(W / f"draft_{name}.png")
    Image.fromarray((m * 255).astype(np.uint8)).save(W / f"mask_{name}.png")
    a = m[..., None] * .4
    s = Image.new("RGB", (size[0] * 2 + 8, size[1]))
    s.paste(Image.fromarray(d), (0, 0))
    s.paste(Image.fromarray((d * (1 - a) + np.array([255, 0, 0]) * a).astype(np.uint8)), (size[0] + 8, 0))
    s.save(W / f"prep_{name}.png")
    print(name, size, f"под маской {m.mean():.1%}")


def paint(names, steps, cfg):
    sys.path.insert(0, str(HERE.parent))
    import torch
    import torch.nn.functional as F
    import gen_lora_test as glt
    todo = [(n, s, i) for n in names for s, i in JOBS[n]["runs"] if not (W / f"raw_{n}_s{s * 100:.0f}_{i}.png").exists()]
    print("осталось", len(todo), flush=True)
    if not todo:
        return 0
    pipe = glt.build_pipe(r"E:\train\model_paths.json", "", 26.0, offload=True)
    for name, strength, n in todo:
        flag = os.environ.get("GPUQ_YIELD_FILE")
        if flag and os.path.exists(flag):
            return 75
        img, mask = Image.open(W / f"draft_{name}.png").convert("RGB"), Image.open(W / f"mask_{name}.png").convert("L")
        full = img.size
        size = (full[0] // 32 * 32, full[1] // 32 * 32)
        img, mask = img.resize(size, Image.LANCZOS), mask.resize(size, Image.BILINEAR)
        shared = {"cfg_scale": cfg, "edit_image": [img], "height": size[1], "width": size[0], "seed": 65700 + n, "rand_device": "cpu",
                  "tiled": False, "tile_size": 256, "tile_stride": 192, "use_kv_cache": True}
        posi, nega = {"prompt": JOBS[name]["prompt"]}, {"negative_prompt": JOBS[name]["neg"]}
        with torch.no_grad():
            for unit in pipe.units:
                shared, posi, nega = pipe.unit_runner(unit, pipe, shared, posi, nega)
            lat = shared["latents"]
            pipe.scheduler.set_timesteps(steps, denoising_strength=strength, dynamic_shift_len=lat.shape[2] * lat.shape[3])
            pipe.load_models_to_device(["vae"])
            x0 = pipe.vae.encode(pipe.preprocess_image(img.convert("RGBA"))).to(lat.dtype)
            m = torch.from_numpy(np.asarray(mask).astype(np.float32) / 255)[None, None].to(x0.device)
            m = (F.adaptive_max_pool2d(m, x0.shape[-2:]) > .3).to(lat.dtype)
            ts = pipe.scheduler.timesteps
            shared["latents"] = pipe.scheduler.add_noise(x0, shared["noise"], ts[0])
            pipe.load_models_to_device(pipe.in_iteration_models)
            models = {k: getattr(pipe, k) for k in pipe.in_iteration_models}
            for pid, t in enumerate(ts):
                tt = t.reshape(1).to(dtype=pipe.torch_dtype, device=pipe.device)
                pred = pipe.cfg_guided_model_fn(pipe.model_fn, cfg, shared, posi, nega, **models, timestep=tt, progress_id=pid)
                shared["latents"] = pipe.step(pipe.scheduler, progress_id=pid, noise_pred=pred, **shared)
                keep = pipe.scheduler.add_noise(x0, shared["noise"], ts[pid + 1]) if pid + 1 < len(ts) else x0
                shared["latents"] = shared["latents"] * m + keep.to(shared["latents"].dtype) * (1 - m)
            pipe.load_models_to_device(["vae"])
            out = pipe.vae_output_to_image(pipe.vae.decode(shared["latents"]))
            pipe.load_models_to_device([])
        out.convert("RGB").resize(full, Image.LANCZOS).save(W / f"raw_{name}_s{strength * 100:.0f}_{n}.png")
        print("готово", name, strength, n, flush=True)
    return 0


def finish(name, src, picks):
    """Вклейка по маске в картинку 1280x800: край мягкий, вне маски - ни точки."""
    import cv2
    j = JOBS[name]
    box, k = j["box"], j["k"]
    h = np.asarray(Image.open(src or j["base"]).convert("RGB")).astype(np.float32)
    m = np.zeros(h.shape[:2], np.float32)
    m[box[1]:box[3], box[0]:box[2]] = np.clip(sum(poly(p, box, 1) for p in j["mask"]), 0, 1)
    m = np.clip(cv2.GaussianBlur(m, (0, 0), 1.4) * 1.15 - .05, 0, 1)[..., None]
    tiles = []
    for p in [W / f"draft_{name}.png"] + sorted(W.glob(f"raw_{name}_s*.png")):
        tag = p.stem.replace("raw_", "")
        if picks and tag not in picks:
            continue
        f = h.copy()
        f[box[1]:box[3], box[0]:box[2]] = np.asarray(Image.open(p).convert("RGB").resize((box[2] - box[0], box[3] - box[1]), Image.LANCZOS))
        out = np.clip(h * (1 - m) + f * m + .5, 0, 255).astype(np.uint8)
        Image.fromarray(out).save(W / f"new_{tag}.png")
        tiles.append(out)
        print(len(tiles), tag)
    z = min(4., 640 / (box[2] - box[0]))
    tw, th = round((box[2] - box[0]) * z), round((box[3] - box[1]) * z)
    cols = 3 if tw <= 640 and th < 700 else 6
    s = Image.new("RGB", (cols * (tw + 6), -(-(len(tiles) + 1) // cols) * (th + 6)))
    for i, t in enumerate([h.astype(np.uint8)] + tiles):
        s.paste(Image.fromarray(t).crop(box).resize((tw, th), Image.LANCZOS), ((i % cols) * (tw + 6), i // cols * (th + 6)))
    s.save(W / f"sheet_{name}.png")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    for a in ("prep", "paint", "finish"):
        ap.add_argument("--" + a, nargs="+", default=[], choices=JOBS)
    ap.add_argument("--from", dest="src", default="", help="картинка-основа вместо файла пака (следующий слой поверх готового)")
    ap.add_argument("--pick", nargs="+", default=[])
    ap.add_argument("--steps", type=int, default=30)
    ap.add_argument("--cfg", type=float, default=4.0)
    a = ap.parse_args()
    W.mkdir(parents=True, exist_ok=True)
    for n in a.prep:
        prep(n, a.src)
    if a.paint:
        sys.exit(paint(a.paint, a.steps, a.cfg))
    for n in a.finish:
        finish(n, a.src, a.pick)
