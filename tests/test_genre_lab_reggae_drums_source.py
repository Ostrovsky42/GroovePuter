#!/usr/bin/env python3
"""Source gate for genre-lab Reggae recipe 30 drums: no heap, no mutable state, tables are
constexpr and not taken from the corpus header, the call is Reggae/30 only and leaves bass and
Synth B to the route (Reggae has no bass/lead idiom, as Rave 24)."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe30_drums.h"
GUARD = "GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE30_DRUMS_H"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
require(code.startswith(f"#ifndef {GUARD}\n#define {GUARD}\n"), "include guard opens the file")
require(code.rstrip().endswith(f"#endif  // {GUARD}"), "include guard closes the file")
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe30_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe30_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "Reggae tables are genre knowledge, not the corpus header")
for a in ("cell weights are percentages", "every kick keeps the drop on UI 9",
          "every backbeat cell keeps the drop on UI 9", "percussion never lands on UI 9",
          "closed and open hats never share a step", "odd deck"):
    require(a in code, f"static_assert '{a}' is missing")
require("perc = static_cast<uint16_t>(perc & ~backbeat);" in code,
        "rim percussion is skipped on the backbeat steps")
require("s.timing = 0;" in code, "Corpus drums are straight (timing 0)")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require('#include "genre_lab_recipe30_drums.h"' in idiom, "genre_idiom.h includes the recipe 30 drums")
require("if (request.generativeMode == 5 && request.recipe == 30) {" in idiom,
        "the Reggae table drums run only for Reggae recipe 30")
require("    if (drums != nullptr) genre_lab::applyRecipe30Drums(request, *drums);\n    return false;" in idiom,
        "Reggae 30 writes drums only when G replaces drums and leaves bass/lead to the route")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab Reggae drums source gate: PASS")
