# -*- coding: utf-8 -*-
r"""Страница выбора лестниц XP-000659: картинки «оригинал | сейчас | А | Б» и index.html -> art/tickets28/page/

    py -3.13 tools\hdart\tickets28\page28.py [g_n.png g_a.png g_b.png]     снимки боя (сейчас, А, Б), если переснимали
Лестница собирается 2x2 клетки, как в игре; оригинал увеличен по пикселям. До «Готово» Vitali в игру ничего не ставится.
"""
import html
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import stairs as st

ROOT = Path(__file__).resolve().parents[3]
P = ROOT / "art/tickets28/page"
HD = ROOT / "user/mods/hd/hd/TERRAIN"
K, Z = 4, 2
BG = (78, 72, 84, 255)

# (набор, низ, верх, ось, подпись, где ещё та же лестница)
WOOD = [("VILBAN", 21, 22, "y", "Та, что в тикете", "Такая же в URBANLUX и URBAN_GOODS."),
        ("VILFRNITURE", 67, 68, "x", "Подъём в другую сторону", "Такая же в CULTDECOR, DECORLUX, MADDECOR, MADDECOR_WASTE и SEAMADDECOR."),
        ("URBANWAR", 21, 22, "y", "Потёртая, с войны", "Светлые потёртости оставлены там же, где в оригинале. Такая же без потёртостей — в URBAN.")]
STONE = [("CYBERWAREAN", 21, 22, "y", "Обычная бетонная", "Такая же в CORP, DAWNURBAN, DUSKURBAN, METRO1, URBAN и URBAN_GOODS."),
         ("DAWNURBAN", 55, 56, "x", "Подъём в другую сторону", "Такая же в CORP, CYBERWAREAN, DUSKURBAN, METRO1, URBAN и URBAN_GOODS."),
         ("SEAURBANDIO", 21, 22, "y", "Подводный город, тёмная", "Синие точки у пола в оригинале похожи на сбой цвета, их я не повторял."),
         ("SEAURBANDIO", 48, 49, "y", "Подводный город, голубая", "Есть и с подъёмом в другую сторону."),
         ("URBANWAR", 55, 56, "x", "Закопчённая, с войны", "Есть и с подъёмом в другую сторону. Копоть там же, где в оригинале."),
         ("URBAN_WASTE", 55, 56, "x", "Развалины, грязный бок", "Такая же в URBAN_WASTE_WALLS, в обе стороны.")]
LIKE = [("XBASE1", 26, 27, "База"), ("SIBERIABASE", 26, 27, "Сибирская база"), ("U_FRN", 37, 38, "Корабли"), ("BARN", 15, 16, "Амбар")]
COLS = (("o", "Оригинал"), ("n", "Сейчас"), ("a", "Вариант А"), ("b", "Вариант Б"))


def frame(c, s, f):
    if c == "o":
        return Image.fromarray(st.classic(s, f).astype("uint8"), "RGBA").resize((32 * K, 40 * K), Image.NEAREST)
    if c == "n":
        return Image.open(HD / f"{s}.PCK" / f"{f}.png").convert("RGBA")
    return Image.open(st.OUT / c / f"{s}_{f}.png").convert("RGBA")


def stairs(c, s, lo, hi, ax):
    im = Image.new("RGBA", (72 * K, 64 * K), BG)
    for x, y in ((0, 0), (0, 1), (1, 0), (1, 1)):
        im.alpha_composite(frame(c, s, lo if (y if ax == "y" else x) else hi), ((20 + (x - y) * 16) * K, (4 + (x + y) * 8) * K))
    return im


def save(im, name, near):
    im.convert("RGB").resize((im.width * Z, im.height * Z), Image.NEAREST if near else Image.LANCZOS).save(P / f"{name}.png" if near else P / f"{name}.jpg", quality=90)
    return f"{name}.png" if near else f"{name}.jpg"


def fig(src, w, h, alt, cap):
    return (f'      <figure><img src="{src}" width="{w}" height="{h}" alt="{html.escape(alt)}" loading="lazy">'
            f"<figcaption><b>{cap}</b></figcaption></figure>")


def row(s, lo, hi, ax, title, where, cols=COLS):
    out = [f"    <h3>{title} <span class=\"num\">{s} {lo}/{hi}</span></h3>", f'    <p class="said">{where}</p>' if where else "", '    <div class="figs">']
    for c, cap in cols:
        im = stairs(c, s, lo, hi, ax)
        out.append(fig(save(im, f"{s}_{lo}_{c}".lower(), c == "o"), im.width * Z, im.height * Z, f"{title}, {cap}", cap))
    return "\n".join(x for x in out + ["    </div>"] if x)


def gate(s, f, title):
    """верхняя половина без нижней: проход под лестницей"""
    out = [f"    <h3>{title} <span class=\"num\">{s} {f}</span></h3>", '    <div class="figs">']
    for c, cap in COLS:
        im = Image.new("RGBA", (40 * K, 44 * K), BG)
        im.alpha_composite(frame(c, s, f), (4 * K, 2 * K))
        out.append(fig(save(im, f"{s}_{f}_{c}_gate".lower(), c == "o"), im.width * Z, im.height * Z, f"{title}, {cap}", cap))
    return "\n".join(out + ["    </div>"])


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    P.mkdir(parents=True, exist_ok=True)
    if len(sys.argv) == 4:
        for c, f in zip("nab", sys.argv[1:]):
            Image.open(f).convert("RGB").crop((600, 130, 1000, 430)).resize((800, 600), Image.LANCZOS).save(P / f"game_{c}.jpg", quality=90)
    game = "\n".join(fig(f"game_{c}.jpg", 800, 600, f"Лестница из тикета в бою, {cap}", cap) for c, cap in COLS[1:])
    t = (Path(__file__).with_name("page28.html")).read_text(encoding="utf-8")
    parts = {"GAME": game,
             "WOOD": "\n".join(row(*r) for r in WOOD), "WOODGATE": gate("VILBAN", 22, "Проход под лестницей"),
             "STONE": "\n".join(row(*r) for r in STONE), "STONEGATE": gate("CYBERWAREAN", 22, "Проход под лестницей"),
             "LIKE": "\n".join("<div>" + row(s, lo, hi, "y", ttl, "", COLS[:2]) + "</div>" for s, lo, hi, ttl in LIKE)}
    for k, v in parts.items():
        assert t.count(f"<!--{k}-->") == 1, k
        t = t.replace(f"<!--{k}-->", v)
    (P / "index.html").write_text(t, encoding="utf-8", newline="\n")
    fs = [f for f in P.iterdir() if f.is_file()]
    print(P, "файлов", len(fs), "КБ", sum(f.stat().st_size for f in fs) // 1024)


if __name__ == "__main__":
    main()
