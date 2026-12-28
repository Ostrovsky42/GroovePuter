# GroovePuter field manuals

Use a clean checkout of the exact firmware commit. The manuals include that commit in the PDF metadata, each footer and links to the full reference. The published [v0.9.24 English manual](https://github.com/Ostrovsky42/GroovePuter/releases/download/v0.9.24/GroovePuter_0.9.24_Manual_EN.pdf) supplied the A5 format and screen-led approach. The current guides follow one Song through recording, recovery and export. For the full command list see [MANUAL.md](../../MANUAL.md).

## Build and check

Use Python 3.12 with `reportlab==4.4.9` and `pypdf==6.13.2`. Install Lato (Regular, Bold, Heavy) and DejaVu Sans Mono Bold. The default font directory is `/usr/share/fonts/truetype`. To use another location set `GP_FONT_DIR` to a directory containing the same `lato/` and `dejavu/` files.

```sh
python3 scripts/manual/build.py
python3 -B scripts/manual/verify.py
```

Both commands accept `--out DIRECTORY` and default to `build/manual-pdf`. Run without Python optimization so that layout and content checks execute. The verifier checks all source text, screenshots, bookmarks, page sizes, navigation links, version and source revision in both PDFs. Render and review the PDFs before packaging. Add both PDFs to the assets before computing SHA256SUMS.

## Edit

Pages 3–44 come from `start.txt`, `song.txt`, `midi.txt` and `care.txt`. Each block has a page number, chapter, [screenshot](../../docs/screenshots/0.9.75-polish.1/README.md) stem and two titles, then four rows with a shared key and instructions in English and Russian. The final row begins with `!` and contains the safety or listening tip. Keep UI labels in English to match the device. Update the cover, contents and verification targets together if page numbers change.
