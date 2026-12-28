#!/usr/bin/env python3
"""Build the two A5 field manuals from the checked-in text and native UI captures."""

import argparse
import os
import re
import subprocess
from pathlib import Path

from reportlab.lib.colors import HexColor
from reportlab.lib.pagesizes import A5
from reportlab.lib.utils import ImageReader
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.pdfgen import canvas

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
VERSION = "0.9.75-polish.1"
SHOTS = ROOT / "docs/screenshots" / VERSION
REPO = "https://github.com/Ostrovsky42/GroovePuter"
W, H = A5
M = 23
BG, SURFACE, RULE = "#090e19", "#101c2b", "#263748"
INK, DIM, BLUE, ORANGE = "#f2f6fa", "#abbcd0", "#55def8", "#ff9a54"
FONT_TABLE = (ROOT / "fonts/Adafruit5x7.h").read_text().split("kFont5x7[96][5]")[1]
GLYPHS = [
    [int(b, 16) for b in re.findall("0x[0-9a-fA-F]+", line.split("}")[0])]
    for line in FONT_TABLE.splitlines()
    if line.strip().startswith("{0x")
]
CONTENTS = [
    (3, "Card, volume and first start", "Карта, громкость и первый запуск"),
    (4, "A new project in five minutes", "Новый проект за пять минут"),
    (7, "Save, reopen and export", "Сохранение и экспорт"),
    (9, "Navigation and shortcuts", "Навигация и быстрые клавиши"),
    (10, "Generation and feel", "Генерация и ритм"),
    (12, "Synths, Melody and A/B", "Синтезаторы, Melody и сравнение"),
    (16, "Drums, swing and rhythms", "Ударные, свинг и ритмы"),
    (19, "Develop a take and make room", "Развитие фразы и свободные слоты"),
    (22, "Arrange and launch a Song", "Аранжировка и запуск строк"),
    (25, "Live Control, keys and Looper", "Live Control, клавиши и лупер"),
    (29, "USB, DIN, profiles and clock", "USB, DIN, профили и синхронизация"),
    (34, "MIDI Player, GRAB and Learn", "MIDI Player, GRAB и Learn"),
    (37, "Yamaha SEQTRAK Studio", "Студия Yamaha SEQTRAK"),
    (41, "Record in REAPER", "Запись в REAPER"),
    (43, "Update and recover a project", "Обновление и восстановление"),
]
CHAPTERS = {
    "START": ("First session", "Первый сеанс"),
    "PLAY": ("Sound and rhythm", "Звук и ритм"),
    "SONG": ("Arrangement", "Аранжировка"),
    "LIVE": ("Performance", "Игра вживую"),
    "MIDI": ("MIDI", "MIDI"),
    "YAMAHA": ("Yamaha SEQTRAK", "Yamaha SEQTRAK"),
    "DAW": ("REAPER", "REAPER"),
    "CARE": ("Projects", "Проекты"),
}


def fonts():
    directory = Path(os.environ.get("GP_FONT_DIR", "/usr/share/fonts/truetype"))
    for k, p in (
        ("Body", "lato/Lato-Regular.ttf"),
        ("Bold", "lato/Lato-Bold.ttf"),
        ("Heavy", "lato/Lato-Heavy.ttf"),
        ("Mono", "dejavu/DejaVuSansMono-Bold.ttf"),
    ):
        pdfmetrics.registerFont(TTFont(k, str(directory / p)))


def read_pages():
    pages = {}
    for file in ("start", "song", "midi", "care"):
        for section in (HERE / (file + ".txt")).read_text(encoding="utf-8").strip().split("\n\n"):
            header, *rows = [s.split("|") for s in section.splitlines()]
            number, chapter, image, english, russian = header
            assert number.startswith("@") and chapter in CHAPTERS, header
            n = int(number[1:])
            assert n not in pages and len(rows) == 5 and rows[-1][0] == "!", header
            assert all(len(row) == 3 and all(row) for row in rows), header
            assert (SHOTS / (image + ".png")).is_file(), header
            pages[n] = chapter, image, (english, russian), rows
    assert sorted(pages) == list(range(3, 45)), "Chapter missing or out of order"
    return pages


def measure(text, font, size):
    return pdfmetrics.stringWidth(text, font, size)


def wrap(text, font, size, width):
    lines = []
    for word in text.split():
        if not lines or measure(lines[-1] + " " + word, font, size) > width:
            lines.append(word)
        else:
            lines[-1] += " " + word
    if len(lines) > 1 and len(lines[-1]) < 6:
        head, _, tail = lines[-2].rpartition(" ")
        if head and measure(tail + " " + lines[-1], font, size) < width:
            lines[-2], lines[-1] = head, tail + " " + lines[-1]
    return lines


class Guide:
    def __init__(self, path, lang, sha):
        self.lang, self.ru, self.sha = lang, lang == "RU", sha
        self.c = canvas.Canvas(
            str(path),
            pagesize=A5,
            invariant=True,
            pageCompression=1,
            lang="ru-RU" if self.ru else "en-GB",
        )
        self.c.setTitle(
            "GroovePuter " + VERSION + " | " + self.tr("User manual", "Руководство пользователя")
        )
        self.c.setAuthor("GroovePuter")
        self.c.setSubject("Cardputer ADV / " + sha)
        self.c.setCreator("GroovePuter / Instrument Polish")
        self.c.setKeywords("GroovePuter, Cardputer ADV, MIDI, SEQTRAK, REAPER")
        self.c.showOutline()

    def tr(self, en, ru):
        return ru if self.ru else en

    def rect(self, x, y, w, h, color):
        self.c.setFillColor(HexColor(color))
        self.c.rect(x, y, w, h, fill=1, stroke=0)

    def text(self, x, y, s, face="Body", size=11, color=INK, limit=None, right=False):
        width = measure(s, face, size)
        if limit and width > limit:
            size *= limit / width
            width = limit
        assert x - width >= 0 if right else x + width <= W, (self.n, s)
        self.c.setFont(face, size)
        self.c.setFillColor(HexColor(color))
        (self.c.drawRightString if right else self.c.drawString)(x, y, s)

    def logo(self, x, y, s, step, color):
        self.c.setFillColor(HexColor(color))
        path = self.c.beginPath()
        for char in s:
            for col, bits in enumerate(GLYPHS[ord(char) - 32]):
                for bit in range(7):
                    if bits & (1 << bit):
                        path.rect(x + col * step, y + (6 - bit) * step, step + 0.03, step + 0.03)
            x += 6 * step
        self.c.drawPath(path, fill=1, stroke=0)

    def jump(self, page, rect):
        self.c.linkRect("", f"p{page}", rect, relative=0, thickness=0)

    def begin(self, number, title):
        self.n = number
        self.c.bookmarkPage(f"p{number}")
        self.c.addOutlineEntry(f"{number:02d}   {title}", f"p{number}", level=0)
        self.rect(0, 0, W, H, BG)
        if number > 1:
            self.logo(M, H - 25, "GROOVEPUTER", 1.20, INK)
            self.text(W - M, H - 25, VERSION, "Mono", 8.7, DIM, right=True)
            self.rect(M, H - 35, W - 2 * M, 0.8, RULE)
            self.jump(1, (M, H - 35, M + 86, H - 8))

    def end(self):
        n = self.n
        self.rect(M, 34, W - 2 * M, 0.7, RULE)
        self.text(M, 16, self.tr("CONTENTS", "СОДЕРЖАНИЕ"), "Mono", 8.8, BLUE)
        self.jump(2, (M, 8, M + 78, 32))
        self.text(133, 16, "CARDPUTER ADV  /  " + self.sha[:8], "Mono", 8.3, DIM)
        self.c.linkURL(REPO + "/tree/" + self.sha, (130, 9, 273, 31), relative=0, thickness=0)
        self.text(W - M - 78, 16, "<", "Mono", 10, DIM)
        self.text(W - M - 59, 16, f"{n:02d}", "Mono", 11, ORANGE)
        self.text(W - M - 43, 16, "/ 44", "Mono", 9, DIM)
        self.text(W - M, 16, ">", "Mono", 10, DIM, right=True)
        self.jump(n - 1 if n > 1 else 44, (W - M - 84, 9, W - M - 60, 31))
        self.jump(n + 1 if n < 44 else 1, (W - M - 19, 9, W - M + 4, 31))
        self.c.showPage()

    def photo(self, token, cx, cy, mw, mh):
        image = ImageReader(str(SHOTS / (token + ".png")))
        w, h = image.getSize()
        scale = min(mw / w, mh / h)
        w, h = w * scale, h * scale
        self.c.drawImage(image, cx - w / 2, cy - h / 2, w, h)

    def cover(self):
        self.begin(1, self.tr("User manual", "Руководство пользователя"))
        self.logo(M, 520, "GROOVEPUTER", (W - 2 * M) / 65, ORANGE)
        self.text(M, 496, self.tr("USER MANUAL", "РУКОВОДСТВО ПОЛЬЗОВАТЕЛЯ"), "Heavy", 13, INK)
        self.text(W - M, 496, VERSION, "Mono", 10.7, BLUE, right=True)
        self.text(M, 472, "M5STACK CARDPUTER ADV", "Mono", 9.4, DIM)
        # A keyboard silhouette surrounds an unmodified frame from the actual sequencer.
        self.rect(M, 211, W - 2 * M, 235, "#243647")
        self.rect(M + 1, 212, W - 2 * M - 2, 233, "#121f30")
        self.rect(M + 13, 273, 272, 160, "#03080f")
        self.photo("overview", M + 149, 353, 262, 148)
        for i in range(6):
            for j in range(6):
                self.rect(330 + i * 8, 347 + j * 8, 4.8, 4.8, "#040a13")
        self.logo(328, 292, "ADV", 2.55, BLUE)
        for row in range(4):
            for col in range(14):
                accent = (row, col) in [(0, 0), (0, 13), (3, 13)]
                self.rect(
                    M + 13 + col * 24.9, 260 - row * 11.7, 22.4, 9.5, ORANGE if accent else "#314660"
                )
                self.rect(M + 14 + col * 24.9, 261 - row * 11.7, 20.4, 7.5, "#17263a")
        self.text(
            M,
            178,
            self.tr("From four bars to a finished take", "От четырёх тактов до записи"),
            "Heavy",
            21,
            INK,
            W - 2 * M,
        )
        for i, (page, en, ru) in enumerate(
            (
                (4, "Make a Song on the Cardputer", "Создать композицию на Cardputer"),
                (37, "Work with Yamaha SEQTRAK", "Работать с Yamaha SEQTRAK"),
                (41, "Record MIDI in REAPER", "Записать MIDI в REAPER"),
            )
        ):
            y = 146 - i * 27
            self.text(M, y, chr(ord("A") + i), "Mono", 11, ORANGE)
            self.text(M + 24, y, self.tr(en, ru), "Bold", 12.2)
            self.text(W - M, y, f"{page:02d}  >", "Mono", 10.5, BLUE, right=True)
            self.jump(page, (M, y - 7, W - M, y + 15))
        self.text(
            M,
            54,
            self.tr("PRE-RELEASE   /   ENGLISH", "ПРЕДВАРИТЕЛЬНАЯ ВЕРСИЯ   /   РУССКИЙ"),
            "Mono",
            8.6,
            DIM,
        )
        self.end()

    def contents(self):
        title = self.tr("Contents", "Содержание")
        self.begin(2, title)
        self.text(M, 513, title, "Heavy", 27)
        self.text(
            M,
            490,
            self.tr(
                "Select a chapter or use the page arrows below.",
                "Выбери раздел или листай стрелками внизу страницы.",
            ),
            "Body",
            11.5,
            DIM,
        )
        for i, (page, en, ru) in enumerate(CONTENTS):
            y = 459 - i * 25.3
            self.rect(M, y - 7, W - 2 * M, 0.5, RULE)
            self.text(M, y, f"{i + 1:02d}", "Mono", 9, ORANGE)
            self.text(M + 29, y, self.tr(en, ru), "Bold", 12.0)
            self.text(W - M, y, f"{page:02d}", "Mono", 10.5, BLUE, right=True)
            self.jump(page, (M, y - 7, W - M, y + 16))
        for i, (label, target) in enumerate(
            (
                (self.tr("FULL REFERENCE", "СПРАВОЧНИК"), f"/blob/{self.sha}/MANUAL.md"),
                (self.tr("KEY MAP", "КЛАВИШИ"), f"/blob/{self.sha}/src/ui/docs/keys.md"),
                (self.tr("RELEASES", "ВЕРСИИ"), "/releases"),
            )
        ):
            x = M + i * 134
            self.text(x, 53, label + " >", "Mono", 9.4, BLUE)
            self.c.linkURL(REPO + target, (x, 44, x + 108, 69), relative=0, thickness=0)
        self.end()

    def page(self, n, chapter, image, titles, rows):
        title = titles[self.ru]
        self.begin(n, title)
        self.text(M, 537, CHAPTERS[chapter][self.ru].upper(), "Mono", 9.5, ORANGE)
        self.text(M, 505, title, "Heavy", 23.8, INK, W - 2 * M)
        self.rect(M, 298, W - 2 * M, 190, SURFACE)
        self.rect(M, 298, 2, 190, BLUE)
        self.photo(image, W / 2, 393, W - 2 * M - 10, 180)
        if chapter == "YAMAHA" or n in (34, 35, 41, 42):
            legend = self.tr("SIMULATED MIDI INPUT", "ИМИТАЦИЯ MIDI-ВХОДА")
            if chapter == "YAMAHA":
                legend = self.tr("SIMULATED SEQTRAK", "ИМИТАТОР SEQTRAK")
            if n in (41, 42):
                legend = self.tr(
                    "VIRTUAL PORT" if n == 41 else "MIDI FILE IMPORT",
                    "ВИРТУАЛЬНЫЙ ПОРТ" if n == 41 else "ИМПОРТ MIDI-ФАЙЛА",
                )
            self.text(W - M, 537, legend, "Mono", 8.4, DIM, right=True)
        for i, (key, en, ru) in enumerate(rows[:-1]):
            top = 289 - 46 * i
            words = self.tr(en, ru)
            size = 11.6
            width = W - 2 * M - 110
            lines = wrap(words, "Body", size, width)
            while len(lines) > 3 and size > 10.1:
                size -= 0.2
                lines = wrap(words, "Body", size, width)
            assert len(lines) <= 3, (self.lang, n, key, lines)
            center = top - 22.5
            self.text(M, center - 3.5, key, "Mono", 10.2, BLUE, 101)
            for j, line in enumerate(lines):
                self.text(
                    M + 110, center - 3.5 + ((len(lines) - 1) / 2 - j) * (size + 1.6), line, "Body", size
                )
            if i < 3:
                self.rect(M, top - 46, W - 2 * M, 0.5, RULE)
        self.rect(M, 46, W - 2 * M, 55, "#142234")
        self.rect(M, 46, 2.4, 55, ORANGE)
        tip = rows[-1][1 + int(self.ru)]
        lines = wrap(tip, "Bold", 10.8, W - 2 * M - 23)
        assert len(lines) <= 3, (self.lang, n, lines)
        for j, line in enumerate(lines):
            self.text(M + 12, 70 + (len(lines) - 1) * 6.6 - j * 13.2, line, "Bold", 10.8, INK)
        self.end()

    def render(self, pages):
        self.cover()
        self.contents()
        for n, page in sorted(pages.items()):
            self.page(n, *page)
        self.c.save()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build" / "manual-pdf")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    sha = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    fonts()
    content = read_pages()
    for language in ("EN", "RU"):
        file = args.out / f"GroovePuter_{VERSION}_Manual_{language}.pdf"
        Guide(file, language, sha).render(content)
        print(file)
