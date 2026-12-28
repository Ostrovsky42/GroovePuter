#!/usr/bin/env python3
"""H9 source regression: the D refusal points to FORM; keys.md names the same key."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
page = (ROOT / "src/ui/pages/phrase_page.cpp").read_text(encoding="utf-8")
keys = (ROOT / "src/ui/docs/keys.md").read_text(encoding="utf-8")

buffer = re.search(r'std::snprintf\((\w+), sizeof\(\1\), "%s CAN.T GROW: SONG F FORM"', page)
assert buffer and f"char {buffer[1]}[48];" in page, "the refusal uses the 48-byte message buffer"
assert "\"%s CAN'T GROW: SONG F FORM\"" in page, "the refusal names the FORM route"
assert "ALT+V GENRE" not in page, "no stale key name in the refusal"
assert "CAN'T GROW: SONG F FORM" in keys, "keys.md shows the same text"
assert "FN+M GENRE" not in keys, "keys.md no longer names FN+M for the refusal"
assert "ALT+V GENRE" not in keys, "keys.md no longer names ALT+V for the refusal"
print("CAN'T GROW source regressions: OK")
