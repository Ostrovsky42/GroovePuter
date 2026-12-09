#!/usr/bin/env python3
"""Source gate for genre-lab UK garage recipe 36 drums: no heap, no mutable state, tables are
constexpr and not taken from the corpus header, timing stays 0 (the shuffle is the scene FEEL
swing), and once wired the call runs for UK garage recipe 36 only."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe36_drums.h"
GUARD = "GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE36_DRUMS_H"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
require(code.startswith(f"#ifndef {GUARD}\n#define {GUARD}\n"), "include guard opens the file")
require(code.rstrip().endswith(f"#endif  // {GUARD}"), "include guard closes the file")
body = re.sub(r"//[^\n]*", "", code)
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe36_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe36_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "UK garage tables are genre knowledge, not the corpus header")
require(re.search(r"\.timing\s*=(?!\s*0;)", body) is None,
        "timing stays 0: no fixed swing offsets in the tables")
for a in ("cell weights are percentages", "every kick cell keeps the 2-step 1/11",
          "no kick on UI 5, 9 or 13", "every snare cell keeps 5/13",
          "closed and open hats never share a step", "odd deck", "voice split"):
    require(a in code, f"static_assert '{a}' is missing")
require("kDeck[kHatKitCount] = {3, 1, 4, 2, 0}" in code, "the shared kit deck order")

# Wiring: one call, UK garage (mode 13) recipe 36 only, only when G replaces drums; the header is
# included after the House drums (it reuses genre_lab::draw).
idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require("if (request.generativeMode == 13 && request.recipe == 36 && drums != nullptr)\n"
        "    genre_lab::applyRecipe36Drums(request, *drums);" in idiom,
        "the UK garage table drums run only for mode 13 recipe 36 and only when G replaces drums")
require(idiom.count("applyRecipe36Drums(request, *drums)") == 1, "one call site")
inc22 = idiom.find('#include "genre_lab_recipe22_drums.h"')
inc36 = idiom.find('#include "genre_lab_recipe36_drums.h"')
require(inc22 >= 0 and inc36 > inc22, "recipe 36 header included at the end, after the House drums")
require("if (recipe != 0 && recipe != 36) return nullptr;" in idiom,
        "recipe 36 keeps the UK garage BASE idiom (same salt choice)")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab UK garage drums source gate: PASS")
