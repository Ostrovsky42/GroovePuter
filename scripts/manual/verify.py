#!/usr/bin/env python3
"""Check every page, navigation target, screenshot and line of the two release PDFs."""

import argparse
import subprocess
from pathlib import Path

from PIL import Image
from pypdf import PdfReader

from build import CONTENTS, REPO, ROOT, SHOTS, VERSION, H, W, read_pages


def compact(s):
    return " ".join(s.split())


def verify(file, ru, sha):
    reader = PdfReader(file, strict=True)
    body = read_pages()
    assert sha in reader.metadata.subject and VERSION in reader.metadata.title
    assert len(reader.pages) == len(reader.outline) == 44
    page_ids = {p.indirect_reference.idnum: i for i, p in enumerate(reader.pages, 1)}
    links = 0
    for n, (page, bookmark) in enumerate(zip(reader.pages, reader.outline), 1):
        assert reader.get_destination_page_number(bookmark) + 1 == n, n
        assert abs(float(page.mediabox.width) - W) < 0.01, n
        assert abs(float(page.mediabox.height) - H) < 0.01, n
        text = compact(page.extract_text())
        assert VERSION in text and sha[:8] in text and "\ufffd" not in text, n
        assert text.endswith(f"< {n:02d} / 44 >"), (n, text[-32:])
        if n != 2:
            image_name = "overview" if n == 1 else body[n][1]
            assert len(page.images.keys()) == 1, (n, image_name)
            actual = page.images[0].image.convert("RGB")
            with Image.open(SHOTS / (image_name + ".png")) as source:
                assert (
                    actual.size == source.size and actual.tobytes() == source.convert("RGB").tobytes()
                ), n
        if n in body:
            _, _, titles, rows = body[n]
            assert titles[ru] in text and titles[ru] in bookmark.title, n
            for key, en, russian in rows:
                assert (key == "!" or key in text) and compact(russian if ru else en) in text, (n, key)
        targets, urls = [], []
        for ref in page["/Annots"]:
            link = ref.get_object()
            assert link["/Subtype"] == "/Link"
            if "/Dest" in link:
                targets.append(page_ids[link["/Dest"][0].idnum])
            else:
                urls.append(link["/A"]["/URI"])
        links += len(targets) + len(urls)
        nav = [2, n - 1 if n > 1 else 44, n + 1 if n < 44 else 1]
        extra = [4, 37, 41] if n == 1 else [1]
        expected_urls = [f"{REPO}/tree/{sha}"]
        if n == 2:
            extra.extend(number for number, _, _ in CONTENTS)
            expected_urls.extend(
                [
                    f"{REPO}/blob/{sha}/MANUAL.md",
                    f"{REPO}/blob/{sha}/src/ui/docs/keys.md",
                    f"{REPO}/releases",
                ]
            )
        assert targets == extra + nav and sorted(urls) == sorted(expected_urls), (n, targets, urls)
    print(f"{file.name} OK · 44 A5 pages · {links} links · {sha[:8]}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build" / "manual-pdf")
    args = parser.parse_args()
    sha = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    for language in ("EN", "RU"):
        verify(args.out / f"GroovePuter_{VERSION}_Manual_{language}.pdf", language == "RU", sha)
