#!/usr/bin/env python3
"""Source gate for genre-lab recipe 33 (Chip Corpus) drums: no heap, no mutable state, tables
are constexpr and not taken from the corpus header, timing stays 0, the noise channel rule and
the table invariants are static_asserts, and the file and function names are genre-blind."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe33_drums.h"
GUARD = "GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE33_DRUMS_H"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
require(code.startswith(f"#ifndef {GUARD}\n#define {GUARD}\n"), "include guard opens the file")
require(code.rstrip().endswith(f"#endif  // {GUARD}"), "include guard closes the file")
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe33_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe33_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "recipe 33 tables are genre knowledge, not the corpus header")
require("inline void applyRecipe33Drums(const Request& request, DrumPatternSet& drums)" in code,
        "applyRecipe33Drums(const Request&, DrumPatternSet&)")
timings = re.findall(r"\.timing\s*=\s*([^;]+);", body)
require(timings and all(t.strip() == "0" for t in timings), "timing stays 0 (straight grid)")
require(re.search(r"if \(noise >> s & 1u\) continue;", body) is not None,
        "hats skip the noise-channel steps (snare, clap, roll)")
for a in ("cell weights are percentages", "every kick keeps step 0",
          "ghost notes never replace the protected backbeat",
          "closed and open hats never share a step", "odd deck"):
    require(a in code, f"static_assert '{a}' is missing")
require(re.search(r"\b(chip|chiptune)\b", body, re.I) is None,
        "genre-blind code: no genre name in identifiers")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require("request.generativeMode == 8 && request.recipe == 33 && drums != nullptr" in idiom,
        "the recipe 33 table drums run only for mode 8 / recipe 33 and only when G replaces drums")
require('#include "genre_lab_recipe33_drums.h"' in idiom, "genre_idiom.h includes the recipe 33 drums")
require(re.search(r"case 8:.*?\(recipe == 0 \|\| recipe == 33\) \? &k_chip_arp", idiom, re.S) is not None,
        "recipe 33 keeps the BASE idiom of mode 8")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab recipe 33 drums source gate: PASS")
