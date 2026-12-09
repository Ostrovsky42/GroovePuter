#!/usr/bin/env python3
"""Source gate for genre-lab Trip-Hop recipe 31 drums: no heap, no mutable state, tables are
constexpr and not taken from the corpus header, ghosts are snare only, percussion skips the
snare, timing stays 0, and the file name and functions carry no genre name."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe31_drums.h"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe31_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe31_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "Trip-Hop tables are genre knowledge, not the corpus header")
require(code.startswith("#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE31_DRUMS_H\n"),
        "the file starts with its include guard")
require(code.rstrip().endswith("#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE31_DRUMS_H"),
        "the file ends with its include guard")
require("inline void applyRecipe31Drums(const Request& request, DrumPatternSet& drums)" in code,
        "applyRecipe31Drums keeps the genre-free signature")
for a in ("cell weights are percentages", "every kick cell keeps the one", "no kick on the backbeat",
          "every snare cell keeps 4/12", "closed and open hats never share a step", "odd deck"):
    require(a in code, f"static_assert '{a}' is missing")
require("hit(kSnare, s, t::kVelGhost, false);  // ghosts: snare only" in code,
        "ghosts are played by the snare only")
require("perc = static_cast<uint16_t>(perc & ~snareSteps);" in code,
        "percussion skips the snare steps")
require("s.timing = 0;" in body and "timing = " not in body.replace("s.timing = 0;", ""),
        "Trip-Hop drums are written on the grid (timing 0)")
require("half" not in body.lower(), "no half-time family (user decision 2026-12-09)")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require("if (request.generativeMode == 6 && request.recipe == 31) {" in idiom,
        "the Trip-Hop table drums run only for Trip-Hop recipe 31")
require("    if (drums != nullptr) genre_lab::applyRecipe31Drums(request, *drums);\n    return false;" in idiom,
        "Trip-Hop 31 writes drums only when G replaces drums and leaves bass/lead to the composition")
early = idiom.find("if (request.generativeMode == 6 && request.recipe == 31) {")
require(early != -1 and early < idiom.find("variantFor(request.generativeMode, request.recipe, mix(request.salt)"),
        "the Trip-Hop 31 branch runs before the idiom lookup")
require('#include "genre_lab_recipe31_drums.h"' in idiom, "genre_idiom.h includes the recipe 31 drums")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab Trip-Hop drums source gate: PASS")
