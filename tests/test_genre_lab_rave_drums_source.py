#!/usr/bin/env python3
"""Source gate for genre-lab Rave recipe 24 drums: no heap, no mutable state, tables are
constexpr and not taken from the corpus header, the call is Techno/23 only."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe24_drums.h"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe24_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe24_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "Rave tables are genre knowledge, not the corpus header")
for a in ("cell weights are percentages", "every kick cell keeps 0/4/8/12", "every snare cell keeps 4/12",
          "closed and open hats never share a step", "odd deck"):
    require(a in code, f"static_assert '{a}' is missing")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require("if (request.generativeMode == 4 && request.recipe == 24) {" in idiom,
        "the Rave table drums run only for Rave recipe 24")
require("    if (drums != nullptr) genre_lab::applyRecipe24Drums(request, *drums);\n    return false;" in idiom,
        "Rave 24 writes drums only when G replaces drums and leaves bass/lead to the route")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab Rave drums source gate: PASS")
