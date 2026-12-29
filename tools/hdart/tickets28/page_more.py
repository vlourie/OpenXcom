# -*- coding: utf-8 -*-
r"""Вторая страница круга 28: остальные лестницы, «оригинал | сейчас | А | Б» -> art/tickets28/page_more/

    py -3.13 tools\hdart\tickets28\page_more.py [поле_сейчас.png поле_a.png поле_b.png]     снимки боя, если переснимали
Вид, кнопки и сохранение выбора - из page28.html, здесь только разделы. До «Готово» Vitali в игру ничего не ставится.
"""
import base64
import json
import sys
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import page28 as p1
import stairs as st
import stairs_more as sm

P = st.ROOT / "art/tickets28/page_more"
HD = st.ROOT / "Пиратки/Dioxine_XPiratez/user/mods/hd/hd/TERRAIN"          # в копии репозитория нет CAVERED и CAVEPINK
p1.P, p1.HD = P, HD
FAM = json.loads((sm.OUT / "family.json").read_text(encoding="utf-8-sig"))


def frame(c, s, f):
    if c in "ab":
        return Image.open(sm.OUT / c / f"{s}_{f}.png").convert("RGBA")
    return p1_frame(c, s, f)


p1_frame, p1.frame = p1.frame, frame

# (блок, заголовок, текст, название для ответа, А, Б, что советую, [(набор, низ, верх, ось, подпись, пояснение)])
SECT = [
    ("brown", "Коричневые деревянные", "А — гладкие, как в оригинале. Б — доски, как ты выбрал у деревянных в прошлый раз.",
     "коричневые", "гладкие", "доски", "Б",
     [("A_FRN", 37, 38, "y", "Коричневая", "Такая же в CAVEBROWN."), ("A_FRN", 40, 39, "x", "Подъём в другую сторону", "")]),
    ("barn", "Амбары", "Бок дощатый и в оригинале, поэтому он из досок в обоих вариантах. А — ступени гладкие. Б — ступени тоже из досок.",
     "амбары", "гладкие ступени", "доски на ступенях", "Б",
     [("BARN", 15, 16, "y", "Обычный амбар", "Такая же в BOAT_XPZ, IDT_BARNFLOOR и IDT_SNOWBARN."),
      ("IDT_SNOWVILBAN", 21, 22, "x", "Подъём в другую сторону", ""),
      ("BARN_GROX", 15, 16, "y", "Розоватая", ""), ("BARN_PP", 15, 16, "y", "Чёрная", "")]),
    ("base", "Базы, корабли и пещеры", "Одна форма, разные цвета. А — гладкие, как бетон, который ты выбрал. Б — плиты на ступенях и кладка на боку.",
     "базы и пещеры", "гладкие", "плиты и кладка", "А",
     [("CAVEBONE", 28, 29, "y", "Бежевая", "Такая же в COMMERCE, IDT_HUMAN, SIBERIABASE, XBASE1_AMB и XBASE1_NTR."),
      ("XBASE1", 29, 28, "x", "База, светлая", ""), ("U_FRN", 37, 38, "y", "Фиолетовая", ""),
      ("CAVEAQUA", 28, 29, "y", "Бирюзовая", "Сейчас на ней каменная рябь, в оригинале поверхность ровная."),
      ("CAVEBLACK", 31, 30, "x", "Чёрная", ""), ("CAVEDOOM", 28, 29, "y", "Малиновая", ""),
      ("CAVEMARS", 28, 29, "y", "Оранжевая", "Сейчас у нижней и верхней половины разный рисунок и разное число ступеней."),
      ("CAVEPINK", 31, 30, "x", "Розовая", ""), ("CAVERED", 28, 29, "y", "Красная", "Такая же в CRYPTEK2.")]),
    ("mag", "Магазин", "Здесь ступеней больше, по пять на клетку, и слева у каждой клетки узкий зазор. Он есть и в оригинале. А — гладкие. Б — плиты и кладка.",
     "магазин", "гладкие", "плиты и кладка", "А",
     [("COMMERCE_MAG", 46, 47, "y", "Светлая", "Такая же в URBANLUX."), ("COMMERCE_MAG", 53, 54, "x", "Подъём в другую сторону", "")]),
    ("cult", "Культ и церковь: золото и красная кромка", "А — гладкий бок. Б — на боку кладка, камень пестрее.",
     "культ", "гладкий бок", "кладка", "А",
     [("CULTAN", 21, 22, "y", "Фиолетовая с золотом", "Такая же в ACHURCH3."),
      ("CULTAN", 48, 49, "y", "С красной кромкой", "Такая же в U_FRNCHURCH."), ("CULTAN", 55, 56, "x", "Она же в другую сторону", "")]),
    ("church", "Каменные с деревянными косяками", "А — швов столько же, сколько в оригинале. Б — кладка мельче, ступени из плит. У синей кирпич в обоих вариантах.",
     "каменные с косяками", "как в оригинале", "кладка мельче", "А",
     [("ACHURCH", 31, 32, "y", "Церковь", ""), ("WHITEBASES05", 32, 33, "x", "Белая база", "Под лестницей виден пол, как в оригинале."),
      ("THULBASES05", 30, 31, "y", "Синяя база", "")]),
    ("k40", "Тёмный город", "А — гладкий бетон. Б — плиты и блоки. Снег лежит там же, где в оригинале.",
     "тёмный город", "гладкий бетон", "плиты и блоки", "А",
     [("URBAN40K", 49, 50, "y", "Тёмная", "Такая же в URBAN40K2MOON и MUCONCRETE."), ("URBAN40KN1", 49, 50, "y", "В снегу", ""),
      ("URBAN40KN1", 55, 56, "x", "В снегу, в другую сторону", "")]),
    ("port", "Порт", "А — бордюр сплошной. Б — бордюр из камней, ступени из плит.",
     "порт", "сплошной бордюр", "камни и плиты", "А",
     [("PORTROADS", 20, 21, "y", "Портовая", ""), ("PORTROADS", 23, 22, "x", "Подъём в другую сторону", "")]),
    ("metal", "Металлические", "А — прорези в ступенях, как в оригинале. Б — сплошные светлые плиты с рядом мелких отверстий, ближе к тому, что сейчас.",
     "металлические", "прорези", "сплошные плиты", "А",
     [("LAM_FRN", 7, 8, "y", "Зелёная", "Такая же в USOINT1."), ("LAM_FRN", 10, 9, "x", "Она же в другую сторону", ""),
      ("XB1BR", 26, 27, "y", "Бурая", "Такая же в XBR1NEUTRAL."), ("XB1BR", 29, 28, "x", "Она же в другую сторону", "")]),
    ("neon", "Виртуальный амбар", "А — линии ровно того цвета, что в оригинале. Б — линии ярче, со слабым свечением.",
     "виртуальный амбар", "как в оригинале", "со свечением", "А", [("BARN_VR", 15, 16, "y", "Чёрная с золотыми линиями", "")]),
    ("strip", "С жёлтой полосой", "Лестница на одну клетку, верхней половины у неё нет. А — частые рёбра. Б — рёбра реже, ступени из плит.",
     "с жёлтой полосой", "частые рёбра", "редкие рёбра", "А", [("UAC_DECOR_V", 29, None, "y", "На одну клетку", ""), ("UAC_DECOR_V", 32, None, "x", "Подъём в другую сторону", "")]),
]
REST = [("ACHURCH", 33, 34, "Церковь, сгоревшая"), ("URBAN40K", 51, 52, "Тёмный город, разбитая"),
        ("CAVEMEAT", 27, 28, "Мясная пещера"), ("SEASUNK6", 13, 14, "Затонувшее судно")]


def words(n, one, few, many):
    return f"{n} " + (many if n % 100 in range(11, 15) or n % 10 in (0, 5, 6, 7, 8, 9) else one if n % 10 == 1 else few)


def amount(fam):
    return words(len(fam), "картинка", "картинки", "картинок") + " в " + words(len({m["set"] for m in fam}), "наборе", "наборах", "наборах")


def single(s, f, title):
    """лестница на одну клетку"""
    out = [f"    <h3>{title} <span class=\"num\">{s} {f}</span></h3>", '    <div class="figs">']
    for c, cap in p1.COLS:
        im = Image.new("RGBA", (40 * p1.K, 44 * p1.K), p1.BG)
        im.alpha_composite(frame(c, s, f), (4 * p1.K, 2 * p1.K))
        out.append(p1.fig(p1.save(im, f"{s}_{f}_{c}".lower(), c == "o"), im.width * p1.Z, im.height * p1.Z, f"{title}, {cap}", cap))
    return "\n".join(out + ["    </div>"])


def section(block, head, text, key, a, b, rec, items):
    out = ['  <section class="t">', f"    <h2>{head}</h2>", f"    <p>{amount([m for m in FAM if m['mat'] == block])}. {text}</p>"]
    for s, lo, hi, ax, ttl, where in items:
        have = {(m["set"], m["frame"]): (m["mat"], m["kind"], m["ax"]) for m in FAM}
        assert have[s, lo] == (block, "low", ax) and (hi is None or have[s, hi] == (block, "high", ax)), (s, lo, hi)
        out.append(single(s, lo, ttl) if hi is None else p1.row(s, lo, hi, ax, ttl, where))
    out += [f'    <div class="q"><span class="qname">{key[0].upper() + key[1:]}</span><div class="opts" data-q="{key}">']
    for v, name in (("А", a), ("Б", b)):
        out.append(f'      <button class="opt" data-v="{v}"><b>{v} — {name}</b>' + ("<em>рекомендую</em>" if v == rec else "") + "</button>")
    out += ['      <button class="opt" data-v="не так"><b>Не так</b><span>Что поменять — в заметку.</span></button>',
            '      <button class="opt" data-v="как сейчас"><b>Оставить как сейчас</b></button>', "    </div></div>", "  </section>"]
    return "\n".join(out)


def body():
    game = "\n".join(p1.fig(f"game_{c}.jpg", 1240, 740, f"Двенадцать лестниц рядом в бою, {cap}", cap) for c, cap in p1.COLS[1:])
    rest = "\n".join("<div>" + p1.row(s, lo, hi, "y", ttl, "", p1.COLS[:2]) + "</div>" for s, lo, hi, ttl in REST)
    return f"""<div class="wrap">
  <header>
    <h1>Остальные лестницы: ровные ступени</h1>
    <p class="lead">Продолжение тикета 659. Базы, пещеры, корабли, амбары, культ, порт: {amount(FAM)}. Ступени стоят по сетке карты, соседние клетки сходятся без перекоса и щелей. В игру ничего не поставлено, жду твоего выбора.</p>
    <button id="rec">Отметить всё, что рекомендую</button>
  </header>

  <section class="t">
    <h2>Двенадцать лестниц рядом, снято в игре</h2>
    <p>Сейв игрока из тикета, лестницы для снимка расставлены в огороде. На карте они так рядом не стоят. Картинка увеличивается нажатием.</p>
    <div class="figs game">
{game}
    </div>
  </section>

{chr(10).join(section(*s) for s in SECT)}

  <section class="t">
    <h2>Что не рисовал</h2>
    <p>Разбитые и сгоревшие лестницы (URBAN40K, URBAN40K2MOON, URBAN40KN1, ACHURCH), мясные (CAVEMEAT, U_WALL) и лестница затонувшего судна (SEASUNK6) неровные и в оригинале. Зубчатый край у них есть, но ровные ступени по сетке тут были бы ошибкой: их надо рисовать иначе, каждую отдельно. Ступени пирамид и склоны сделаны из четырёх крупных уступов и не косят, их не трогал.</p>
    <div class="like">
{rest}
    </div>
    <div class="q"><span class="qname">Разбитые, мясные и затонувшая</span><div class="opts" data-q="разбитые и мясные">
      <button class="opt" data-v="не трогать"><b>Не трогать</b><em>рекомендую</em></button>
      <button class="opt" data-v="рисовать"><b>Рисовать и показать</b></button>
    </div></div>
  </section>
</div>

"""


def publish(P, body, n, title, about, doc):
    """page28.html с другими разделами -> P/index.html и он же одним файлом P/one/index.html"""
    sys.stdout.reconfigure(encoding="utf-8")
    P.mkdir(parents=True, exist_ok=True)
    if len(sys.argv) == 4:
        for c, f in zip("nab", sys.argv[1:]):
            Image.open(f).convert("RGB").crop((505, 95, 1745, 835)).save(P / f"game_{c}.jpg", quality=90)
    t = Path(__file__).with_name("page28.html").read_text(encoding="utf-8")
    i, j = t.index('<div class="wrap">'), t.index('<div class="bar">')
    t = t[:i] + body() + t[j:]
    for a, b, k in (
            ("<title>Лестницы на выбор</title>", f"<title>{title}</title>", 1),
            ("Лист выбора новых картинок лестниц для OXCE-HD по тикету 659: оригинал, нынешний вид и два новых варианта, снимки из боя.",
             about, 1),
            ("choices/stairs659", "choices/" + doc, 2),
            ("Решено 0 из 3", f"Решено 0 из {n}", 1),
            ("#done, #copy {", "#done, #copy, #rec {", 1),
            ("#copy { color", "#rec { margin-top: 14px; }\n#copy, #rec { color", 1),
            ("#copy:focus-visible,", "#copy:focus-visible, #rec:focus-visible,", 1),
            ('$("copy").addEventListener("click"', '''$("rec").addEventListener("click", () => {
  for (const g of groups) {
    const b = g.querySelector(".opt em");
    if (b && !S[g.dataset.q]) S[g.dataset.q] = b.closest(".opt").dataset.v;
  }
  paint();
  save();
});

$("copy").addEventListener("click"''', 1)):
        assert t.count(a) == k, (a, t.count(a))
        t = t.replace(a, b)
    (P / "index.html").write_text(t, encoding="utf-8", newline="\n")
    fs = [f for f in P.iterdir() if f.is_file()]
    miss = [x.split('"')[0] for x in t.split('<img src="')[1:] if not (P / x.split('"')[0]).exists()]
    print(P, "вопросов", n, "файлов", len(fs), "КБ", sum(f.stat().st_size for f in fs) // 1024, "нет картинок:", miss or "все на месте")
    for f in fs:                                                # та же страница одним файлом: её и выкладывать
        if f.suffix in (".jpg", ".png"):
            kind = "png" if f.suffix == ".png" else "jpeg"
            t = t.replace(f'src="{f.name}"', f'src="data:image/{kind};base64,{base64.b64encode(f.read_bytes()).decode()}"')
    assert t.count('src="data:') == t.count("<img ")
    one = P / "one/index.html"
    one.parent.mkdir(exist_ok=True)
    one.write_text(t, encoding="utf-8", newline="\n")
    print(one, one.stat().st_size // 1024, "КБ")


def main():
    publish(P, body, len(SECT) + 1, "Остальные лестницы на выбор",
            "Второй лист выбора лестниц для OXCE-HD: базы, пещеры, корабли, амбары, культ, порт, металл. Оригинал, нынешний вид и два новых варианта, снимки из боя.",
            "stairs_more")


if __name__ == "__main__":
    main()
