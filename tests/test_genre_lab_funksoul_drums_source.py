#!/usr/bin/env python3
"""Source gate for genre-lab FunkSoul recipe 35 drums: no heap, no mutable state, tables are
constexpr and not taken from the corpus header, ghosts stay on the snare, timing stays 0,
the call is FunkSoul/35 only."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe35_drums.h"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
guard = "GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE35_DRUMS_H"
require(code.startswith(f"#ifndef {guard}\n#define {guard}\n"), "include guard opens the file")
require(code.rstrip().endswith(f"#endif  // {guard}"), "include guard closes the file")
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe35_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe35_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "FunkSoul tables are genre knowledge, not the corpus header")
for a in ("cell weights are percentages", "every kick cell keeps the One",
          "no kick on the backbeat", "every snare cell keeps the backbeat",
          "closed and open hats never share a step", "odd deck"):
    require(a in code, f"static_assert '{a}' is missing")
require("hit(kSnare, s, f::kVelGhost, false)" in body, "ghost notes go to the snare voice")
require("hit(kClap, s, f::kVelGhost" not in body, "the clap never plays a ghost")
require("s.timing = 0;" in body, "timing stays 0 (no feel offsets)")
require("~blocked" in body, "percussion skips snare and fill steps")
require("inline void applyRecipe35Drums(const Request& request, DrumPatternSet& drums)" in code,
        "applyRecipe35Drums signature")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require("request.generativeMode == 12 && request.recipe == 35 && drums != nullptr" in idiom,
        "the FunkSoul table drums run only for FunkSoul recipe 35 and only when G replaces drums")
require('#include "genre_lab_recipe35_drums.h"' in idiom, "genre_idiom.h includes the recipe 35 drums")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab FunkSoul drums source gate: PASS")
