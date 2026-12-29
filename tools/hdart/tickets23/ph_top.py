# XP-000651, PURPLE_HEART («Лёгкая добыча»), круг 26: верх волос, небо и рукав с наплечником. В HD на их месте пустые пятна, кодом
# (aw6_fix.py) их не вернуть. Модель рисует ТОЛЬКО под маской: на каждом шаге латенты вне маски - прежний рисунок. Лицо,
# грудь, руки, оружие и низ кадра под маску не входят.
#   python tools/hdart/tickets23/ph_top.py --prep              черновик и маска -> art/tickets24/ph/{draft,mask,prep}2.png
#   py -3.13 tools/gpuq.py add --name ph-top --prio 2 --preemptible -- E:/train/.venv-train/Scripts/python.exe E:/OpenXCom/tools/hdart/tickets23/ph_top.py --paint
#   python tools/hdart/tickets23/ph_top.py --finish [--pick 2_s80_0]    вклейка по маске -> art/tickets24/ph/new_*.png и листы
import argparse
import os
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
W = ROOT / "art/tickets24/ph"
BASE = ROOT / "art/tickets24/src/b6/hd/UI/PURPLE_HEART_CPAL.png"
ORIG = ROOT / "Пиратки/Dioxine_XPiratez/user/mods/Piratez/Resources/Awards/PURPLE_HEART_CPAL.png"
X0, Y0, X1, Y1, K = 756, 12, 1268, 428, 2                                   # окно работы и увеличение для модели
FRAME = (766, 14, 1266)                                                      # левее, выше и правее - рамка экрана
TOP = [(766, 14), (1266, 14), (1266, 126), (1232, 126), (1190, 118), (1170, 128), (1160, 131), (1088, 104), (1082, 104), (1075, 92), (1071, 106),
       (1068, 128), (1064, 144), (1050, 142), (1044, 120), (1034, 104), (1018, 90), (1002, 78), (985, 64), (960, 56), (930, 54), (912, 74),
       (898, 100), (886, 126), (878, 142), (850, 166), (838, 172), (824, 164), (800, 134), (778, 108), (766, 104)]
ARM = [(800, 218), (822, 228), (836, 238), (846, 226), (862, 217), (884, 222), (902, 228), (924, 234), (940, 243), (958, 248), (974, 262),
       (984, 276), (998, 290), (1002, 310), (1010, 334), (1004, 352), (1000, 364), (975, 364), (944, 362), (942, 376), (948, 392), (944, 400),
       (920, 398), (904, 392), (906, 428), (884, 428), (878, 404), (866, 376), (878, 358), (862, 348), (848, 332), (838, 318), (820, 334),
       (808, 326), (806, 300), (812, 280), (806, 262), (796, 256), (792, 238)]
HAIR = [(878, 142), (889, 118), (902, 88), (918, 60), (940, 36), (966, 22), (996, 18), (1022, 25), (1048, 44), (1068, 72), (1082, 104),
        (1075, 130), (1064, 146), (1050, 144), (1020, 110), (960, 80), (910, 110)]
SLEEVE = [(842, 232), (852, 222), (866, 216), (886, 219), (910, 227), (940, 241), (975, 262), (1002, 292), (1012, 334), (1003, 364), (944, 362),
          (900, 356), (872, 350), (850, 338), (840, 318), (837, 280)]
GAP = [(826, 172), (846, 164), (866, 152), (882, 144), (880, 160), (872, 176), (868, 192), (866, 208), (858, 212), (849, 200), (838, 190), (828, 184)]
GLOVE = [(1176, 148), (1184, 138), (1192, 130), (1199, 129), (1201, 142), (1204, 152), (1190, 162), (1176, 172), (1160, 181), (1152, 180), (1162, 166), (1172, 154)]
SHARD = [(812, 322), (838, 312), (850, 334), (872, 350), (884, 402), (906, 428), (880, 428), (862, 402), (846, 386), (838, 392), (846, 366), (836, 340), (822, 338)]
SEAM = [(886, 122), (900, 90), (922, 52), (962, 48), (1006, 66), (1042, 98), (1060, 146), (1050, 150), (1036, 146), (1022, 128), (1000, 110), (964, 88),
        (930, 86), (910, 112), (896, 146), (882, 152)]                       # полоса на целых прядях: модель сводит шов
SIDE = [(872, 346), (946, 358), (950, 402), (908, 398), (908, 430), (882, 430), (878, 400), (866, 376)]
PROMPT = ("A finished digital painting of a fantasy warrior in black leather armour with a rifle under a stormy evening sky. "
          "The whole head is covered with thick glossy hair, smooth long strands combed from the parting at the crown, deep red and "
          "orange with violet strands near the parting. The shoulder and the upper arm on the left are fully covered by a black leather "
          "pauldron and a padded sleeve with seams, stitched straps, soft highlights and a few dark red scratches. The outline of the "
          "sleeve is clean and smooth. Behind the head there is an unbroken blue-grey cloudy sky with soft natural clouds.")
NEG = ("holes, flat patches, blotches, pixel blocks, jagged edges, torn edges, noise, banding, posterization, extra people, extra "
       "limbs, bare shoulder, helmet, hat, horns, text, watermark, frame")
PROMPT2 = ("Retouch this damaged digital painting and keep its style, lighting and composition. The top of the head: glossy combed hair, long thin "
           "strands running from the crown down to the left, deep red and orange, violet near the parting, one continuous hairstyle with the "
           "strands below, sharp detail. The dark blank shape at the left: a worn black leather shoulder pauldron and padded sleeve of the same "
           "armour as the other arm, with panel seams, rivets, straps, creases, glossy orange and blue rim highlights and a few red scratches, "
           "clean smooth outline. The background: a continuous stormy evening sky, blue-grey clouds above, orange clouds near the horizon.")
RUNS = {"1": [(.70, 0), (.80, 0), (.80, 1), (.90, 0), (.90, 1), (1.0, 0)], "2": [(.80, 0), (.90, 0), (.90, 1), (1.0, 0), (1.0, 1), (1.0, 2)]}


def poly(pts, s=0):
    import cv2
    m = np.zeros((800, 1280), np.uint8)
    cv2.fillPoly(m, [np.round(np.array(pts, np.float32) * 16).astype(np.int32)], 255, cv2.LINE_AA, 4)
    m = m.astype(np.float32) / 255
    return cv2.GaussianBlur(m, (0, 0), s) if s else m


def edges(v):
    """Полоски старого рваного неба у рамки экрана (маска модели их не берёт) - соседнее новое небо, зеркально."""
    v[12:106, 760:770] = v[12:106, 770:780][:, ::-1]
    v[12:126, 1261:1268] = v[12:126, 1254:1261][:, ::-1]
    v[12:17, 760:1268] = v[17:22, 760:1268][::-1]
    return v


def clean(v):
    """Обрывки прежнего рисунка вне маски: у затвора пистолета, шип у волос, крошки под спуском - затянуть соседним небом."""
    import cv2
    q = v.astype(np.int32)
    gun = poly([(798, 145), (806, 155), (814, 165), (821, 174), (829, 185), (838, 184), (837, 168), (826, 160), (812, 152), (804, 148)]) > .5
    thorn = (poly([(849, 166), (872, 122), (900, 80), (911, 82), (891, 124), (887, 138), (885, 152), (872, 156), (857, 168)]) > .5) & (q[..., 0] > q[..., 2] * .86)
    crumb = (poly([(811, 329), (816, 327), (834, 338), (840, 346), (828, 350), (813, 347)]) > .5) & ((q[..., 2] > q[..., 0] * .8) | (q.max(-1) < 62))
    k = np.ones((3, 3), np.uint8)
    bad = np.maximum(cv2.dilate(thorn.astype(np.uint8), k, iterations=2), np.maximum(gun.astype(np.uint8), cv2.dilate(crumb.astype(np.uint8), k)))
    u = cv2.inpaint(v, bad * 255, 5, cv2.INPAINT_TELEA).astype(np.float32)
    g = cv2.GaussianBlur(u, (0, 0), 1.6)
    m = cv2.GaussianBlur(cv2.erode(bad, k).astype(np.float32), (0, 0), 1)[..., None]
    u = u * (1 - m) + g * m                                                   # следы затягивания - сгладить внутри пятна
    return np.where(bad[..., None] > 0, np.clip(u + .5, 0, 255).astype(np.uint8), v)


def save_prep(h, m, ser):
    size = ((X1 - X0) * K, (Y1 - Y0) * K)
    crop = Image.fromarray(np.clip(h, 0, 255).astype(np.uint8)[Y0:Y1, X0:X1]).resize(size, Image.LANCZOS)
    mk = Image.fromarray((m[Y0:Y1, X0:X1] * 255).astype(np.uint8)).resize(size, Image.BILINEAR)
    crop.save(W / f"draft{ser}.png")
    mk.save(W / f"mask{ser}.png")
    a = np.asarray(mk)[..., None] / 255 * .45
    sheet = Image.new("RGB", (size[0] * 2 + 8, size[1]))
    sheet.paste(crop, (0, 0))
    sheet.paste(Image.fromarray((np.asarray(crop) * (1 - a) + np.array([255, 0, 0]) * a).astype(np.uint8)), (size[0] + 8, 0))
    sheet.save(W / f"prep{ser}.png")
    print("черновик", crop.size, "под маской", f"{(np.asarray(mk) > 127).mean():.1%}")


def paste_mask():
    """Маска вклейки: край мягкий, рамка экрана не задета."""
    m = np.clip(np.maximum(np.maximum(np.maximum(poly(TOP, 2.2), poly(SEAM, 3.5)), poly(ARM, 2.0)), np.maximum(poly(GAP, 1.6), np.maximum(poly(GLOVE, 1.6), poly(SHARD, 1.6)))) * 1.15 - .05, 0, 1)
    m[:, :FRAME[0]] = 0
    m[:FRAME[1]] = 0
    m[:, FRAME[2]:] = 0
    return m


def prep(ser):
    import cv2
    W.mkdir(parents=True, exist_ok=True)
    h = np.asarray(Image.open(BASE).convert("RGB")).astype(np.float32)
    o = np.asarray(Image.open(ORIG).convert("RGB").resize((1280, 800), Image.BICUBIC)).astype(np.float32)
    o = cv2.GaussianBlur(o, (0, 0), 1.6)
    top, arm = poly(TOP), poly(ARM)
    top = np.maximum(top, poly(GAP))
    glove = poly(GLOVE)
    hole = np.maximum(np.maximum(top, arm), glove)
    # небо: взвешенное размытие целых точек неба, облака - из правой части кадра, отражённые
    ok = np.clip(1 - cv2.dilate(hole, np.ones((9, 9), np.uint8)), 0, 1)
    ok *= 1 - poly([(860, 215), (880, 130), (930, 40), (1090, 60), (1090, 220), (1010, 420), (850, 420)], 1)       # не волосы и не тело
    ok *= 1 - poly([(756, 100), (870, 215), (830, 340), (756, 370)], 1)
    ok *= 1 - poly([(1080, 100), (1180, 110), (1250, 120), (1250, 330), (1080, 330)], 1)
    ok[:, :FRAME[0] + 2] = 0                                                 # слева зелёный ключ прозрачности и рамка
    ok[:FRAME[1] + 2] = 0
    ok[:, FRAME[2] - 2:] = 0
    num = den = 0
    for s, w in ((14, 1), (40, .05), (110, .002)):
        num = num + w * cv2.GaussianBlur(h * ok[..., None], (0, 0), s)
        den = den + w * cv2.GaussianBlur(ok, (0, 0), s)
    sky = num / np.maximum(den, 1e-6)[..., None]
    Y, X = np.mgrid[0:800, 0:1280].astype(np.float32)
    t = np.clip((Y - 150) / 130, 0, 1)[..., None]
    up = np.array([44, 66, 84], np.float32) * (1 - np.clip(Y / 260, 0, 1)[..., None] * .25)
    sky = np.where(Y[..., None] < 200, sky * .35 + up * .65, sky * (.35 + .65 * t) + up * (.65 * (1 - t)))
    rng = np.random.default_rng(26)
    cloud = sum(cv2.resize(cv2.GaussianBlur(rng.standard_normal((800 // q, 1280 // q)).astype(np.float32), (0, 0), 2), (1280, 800), interpolation=cv2.INTER_CUBIC) * a
                for q, a in ((2, .5), (5, 1), (12, 1.5)))
    sky = sky * (1 + .16 * cloud / cloud.std())[..., None]
    d = h * (1 - hole[..., None]) + sky * hole[..., None]
    # волосы: рисунок прядей из оригинала, цвет - из целых прядей HD
    g = o @ np.array([.299, .587, .114], np.float32)
    v = np.clip(o.max(-1) / 150, 0, 1) ** .8
    q = np.clip((X - 985) / 60, 0, 1)[..., None]                               # у пробора пряди лиловые
    hot = np.array([205, 72, 28], np.float32) * (1 - q) + np.array([150, 74, 128], np.float32) * q
    hair = np.array([26, 12, 16], np.float32) + hot * v[..., None]
    if ser != "1":                                                             # пряди продолжены вверх сдвигом целых прядей HD вдоль их хода
        n = 26 + np.clip((X - 930) / 130, 0, 1) * 44
        cold = np.clip((h[..., 2] - h[..., 0] + 6) / 14, 0, 1) * poly([(880, 40), (1030, 40), (1030, 118), (1000, 130), (880, 130)], 2)      # синие обрывки у шва - в цвет прядей
        cold = cold[..., None]
        red = h @ np.array([.299, .587, .114], np.float32)
        h2 = h * (1 - cold) + np.clip(red[..., None] * np.array([1.5, .62, .42], np.float32), 0, 255) * cold
        d = d * (1 - (poly(SEAM, 1) * cold[..., 0])[..., None]) + h2 * (poly(SEAM, 1) * cold[..., 0])[..., None]
        far = cv2.remap(h2, X - n * .62, Y + n * .80, cv2.INTER_CUBIC, borderMode=cv2.BORDER_REFLECT)
        lit = np.clip((Y - 14) / 75, 0, 1)[..., None] * .55 + .45
        hair = np.clip(far, 0, 255) * lit
        top = np.clip(top + poly([(905, 88), (930, 50), (962, 50), (1006, 74), (1040, 104), (1054, 146), (1036, 118), (1004, 92), (964, 70), (932, 68), (912, 96)], 3), 0, 1)
    m = (poly(HAIR, 1.2) * top)[..., None]
    d = d * (1 - m) + hair * m
    # рукав: чёрная кожа, округлость поперёк руки, швы и складки - перепады оригинала
    ax = np.clip(((Y - 226) - (X - 850) * .22) / 122, 0, 1)
    body = 17 + 34 * np.exp(-((ax - .22) / .16) ** 2) + 9 * np.exp(-((ax - .85) / .1) ** 2)
    det = (g - cv2.GaussianBlur(g, (0, 0), 14)) * .9
    leather = np.clip(body + det, 4, 120)[..., None] * np.array([.90, 1.0, 1.12], np.float32)
    m = (poly(SIDE, 1.5) * arm)[..., None]
    d = d * (1 - m) + (leather * .45 + 4) * m
    m = (poly(SLEEVE, 1.2) * arm)[..., None]
    if ser != "1":                                                             # кожа с целого рукава справа, повёрнутая вдоль плеча
        A = cv2.getPerspectiveTransform(np.float32([(872, 214), (1004, 290), (1003, 366), (840, 338)]), np.float32([(1098, 212), (1030, 282), (1072, 338), (1136, 240)]))
        tex = cv2.warpPerspective(h, A, (1280, 800), flags=cv2.INTER_CUBIC | cv2.WARP_INVERSE_MAP, borderMode=cv2.BORDER_REFLECT)
        leather = np.clip(leather * .55 + tex * .5, 0, 255)
    d = d * (1 - m) + leather * m
    m = (poly(GLOVE, 1.2) * glove)[..., None]
    d = d * (1 - m) + np.array([24, 28, 33], np.float32) * m
    d = np.clip(d, 0, 255).astype(np.uint8)
    save_prep(d, np.maximum(np.maximum(np.maximum(poly(TOP, 1), poly(SEAM, 1)), poly(ARM, 1)), np.maximum(np.maximum(poly(GAP, 1), poly(GLOVE, 1)), poly(SHARD, 1))), ser)


def paint(ser, steps, cfg):
    sys.path.insert(0, str(HERE.parent))
    import torch
    import torch.nn.functional as F
    import gen_lora_test as glt
    img, mask = Image.open(W / f"draft{ser}.png").convert("RGB"), Image.open(W / f"mask{ser}.png").convert("L")
    todo = [(s, n) for s, n in RUNS[ser] if not (W / f"raw{ser}_s{s * 100:.0f}_{n}.png").exists()]
    print("осталось", len(todo), flush=True)
    if not todo:
        return 0
    pipe = glt.build_pipe(r"E:\train\model_paths.json", "", 26.0, offload=True)
    size = img.size
    for strength, n in todo:
        flag = os.environ.get("GPUQ_YIELD_FILE")
        if flag and os.path.exists(flag):
            return 75
        shared = {"cfg_scale": cfg, "edit_image": [img], "height": size[1], "width": size[0], "seed": 65100 + n, "rand_device": "cpu",
                  "tiled": False, "tile_size": 256, "tile_stride": 192, "use_kv_cache": True}
        posi, nega = {"prompt": PROMPT if ser == "1" else PROMPT2}, {"negative_prompt": NEG}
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
        out.convert("RGB").save(W / f"raw{ser}_s{strength * 100:.0f}_{n}.png")
        print("готово", strength, n, flush=True)
    return 0


def finish(ser, pick):
    h = np.asarray(Image.open(BASE).convert("RGB")).astype(np.float32)
    m = paste_mask()[..., None]
    tiles = [("черновик", None)]
    for p in sorted(W.glob(f"raw{ser}_s*.png")):
        name = p.stem[3:]
        if pick and name != pick:
            continue
        r = np.asarray(Image.open(p).convert("RGB").resize((X1 - X0, Y1 - Y0), Image.LANCZOS)).astype(np.float32)
        full = h.copy()
        full[Y0:Y1, X0:X1] = r
        out = np.clip(h * (1 - m) + full * m + .5, 0, 255).astype(np.uint8)
        assert (out[m[..., 0] == 0] == h.astype(np.uint8)[m[..., 0] == 0]).all()
        out = clean(edges(out))
        Image.fromarray(out).save(W / f"new_{name}.png")
        tiles.append((name, out))
    tiles = [t for t in tiles if t[1] is not None]
    cols = 3
    tw, th = 512, 416
    sheet = Image.new("RGB", (cols * (tw + 6), ((len(tiles) + cols - 1) // cols) * (th + 6)))
    for i, (name, out) in enumerate(tiles):
        sheet.paste(Image.fromarray(out[Y0:Y1, X0:X1]), ((i % cols) * (tw + 6), (i // cols) * (th + 6)))
    sheet.save(W / f"sheet{ser}.png")
    print([t[0] for t in tiles])


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--prep", action="store_true")
    ap.add_argument("--paint", action="store_true")
    ap.add_argument("--finish", action="store_true")
    ap.add_argument("--pick", default="")
    ap.add_argument("--ser", default="2", help="1 - грубый черновик, 2 - пряди и кожа взяты с целых мест HD")
    ap.add_argument("--steps", type=int, default=30)
    ap.add_argument("--cfg", type=float, default=4.0)
    a = ap.parse_args()
    if a.prep:
        prep(a.ser)
    if a.paint:
        sys.exit(paint(a.ser, a.steps, a.cfg))
    if a.finish:
        finish(a.ser, a.pick)
