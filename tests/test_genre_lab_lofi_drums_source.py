#!/usr/bin/env python3
"""Source gate for genre-lab Lo-Fi recipe 37 drums: no heap, no mutable state, tables are
constexpr and not taken from the corpus header, the static_asserts guard the tables, timing
stays 0 like recipes 22-28, no genre name appears in the identifiers, and the call in
genre_idiom.h is Lo-Fi/37 only."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe37_drums.h"
GUARD = "GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE37_DRUMS_H"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map", "rand("):
    require(banned not in body, f"genre_lab_recipe37_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe37_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "Lo-Fi tables are genre knowledge, not the corpus header")
require(code.startswith(f"#ifndef {GUARD}\n#define {GUARD}\n"), "include guard opens the file")
require(code.rstrip().endswith(f"#endif  // {GUARD}"), "include guard closes the file")
for a in ("cell weights are percentages", "every kick cell keeps 1/11", "every snare cell keeps 5/13",
          "closed and open hats never share a step", "odd deck",
          "ghosts, backbeat and fill never land on a kick step"):
    require(a in code, f"static_assert '{a}' is missing")
require("inline void applyRecipe37Drums(const Request& request, DrumPatternSet& drums)" in code,
        "applyRecipe37Drums(const Request&, DrumPatternSet&) is the entry point")
require(set(re.findall(r"\btiming\s*=\s*([^;]+);", body)) == {"0"},
        "timing stays 0 (LAID BACK for every genre is a later task)")
for name in re.findall(r"\b(?:namespace|struct|inline\s+\w+|constexpr\s+\w+)\s+(\w+)", body):
    require("lofi" not in name.lower().replace("_", ""), f"genre name in identifier {name}")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require("if (request.generativeMode == 15 && request.recipe == 37 && drums != nullptr)\n"
        "    genre_lab::applyRecipe37Drums(request, *drums);" in idiom,
        "the table drums run only for Lo-Fi recipe 37 and only when G replaces drums")
require(idiom.count("applyRecipe37Drums(request, *drums)") == 1, "one call site")
require('#include "genre_lab_recipe37_drums.h"' in idiom.split("#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_IDIOM_H")[0]
        .rsplit("namespace GenreIdiom", 1)[-1], "included at the end of genre_idiom.h")
require("recipe == 37) return &k_lofi_classic_chill" in idiom,
        "recipe 37 keeps the Lo-Fi BASE idiom (bass and Synth B)")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab Lo-Fi drums source gate: PASS")
