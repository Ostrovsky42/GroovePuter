#!/usr/bin/env python3
"""Source gate for genre-lab Broken recipe 32 drums: no heap, no mutable state, tables are
constexpr and not taken from the corpus header, straight timing, the call is Broken/32 only."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe32_drums.h"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe32_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe32_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "Broken tables are genre knowledge, not the corpus header")
require(code.startswith("#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE32_DRUMS_H"),
        "the header starts with its guard")
require(code.rstrip().endswith("#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE32_DRUMS_H"),
        "the header ends with its guard")
timings = re.findall(r"\.timing\s*=\s*([^;]*);", body)
require(timings and all(t.strip() == "0" for t in timings), "straight timing: timing is always 0")
for a in ("cell weights are percentages", "every kick cell keeps the one",
          "no kick on the backbeat or on beat 3", "every snare cell keeps 4/12",
          "closed and open hats never share a step", "odd deck"):
    require(a in code, f"static_assert '{a}' is missing")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require("request.generativeMode == 7 && request.recipe == 32 && drums != nullptr" in idiom,
        "the Broken table drums run only for Broken recipe 32 and only when G replaces drums")
require('#include "genre_lab_recipe32_drums.h"' in idiom,
        "genre_idiom.h includes genre_lab_recipe32_drums.h")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab Broken drums source gate: PASS")
