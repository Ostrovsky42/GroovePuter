#!/usr/bin/env python3
"""Source gate for genre-lab HipHop recipe 34 drums: no heap, no mutable state, tables are
constexpr genre knowledge (not the corpus header), timing stays 0, the static_asserts that
hold the approved tables are present, the call is HipHop/34 only."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe34_drums.h"
GUARD = "GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE34_DRUMS_H"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
require(code.startswith(f"#ifndef {GUARD}\n#define {GUARD}\n"), "include guard opens the file")
require(code.rstrip().endswith(f"#endif  // {GUARD}"), "include guard closes the file")
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe34_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe34_drums.h")
require("genre_lab_profiles.generated.h" not in code,
        "HipHop tables are genre knowledge, not the corpus header")
require("inline void applyRecipe34Drums(const Request& request, DrumPatternSet& drums)" in code,
        "applyRecipe34Drums(const Request&, DrumPatternSet&) is the entry point")
require("s.timing = 0;" in body and set(re.findall(r"timing\s*=\s*([^;]+);", body)) == {"0"},
        "timing stays 0 (no laid-back in Corpus)")
for a in ("cell weights are percentages", "every kick cell keeps 1/11", "every snare cell keeps 5/13",
          "closed and open hats never share a step", "odd deck"):
    require(a in code, f"static_assert '{a}' is missing")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
_call34 = ("  if (request.generativeMode == 11 && request.recipe == 34 && drums != nullptr)\n"
           "    genre_lab::applyRecipe34Drums(request, *drums);\n")
_after_idiom = idiom.find("    genre_lab::applyRecipe28Drums(request, *drums);\n")
_call_at = idiom.find(_call34)
_return_at = idiom.find("  return true;\n}", _call_at) if _call_at >= 0 else -1
_tail = idiom[_call_at:_return_at] if _return_at >= 0 else ""
require(idiom.count(_call34) == 1 and _after_idiom >= 0 and _call_at > _after_idiom and _return_at >= 0
        and "return" not in _tail.replace(_call34, ""),
        "the HipHop table drums run only for HipHop recipe 34, after the idiom, when G replaces drums")
require('#include "genre_lab_recipe34_drums.h"' in idiom, "genre_idiom.h includes the recipe 34 drums")
require("recipe == 34) return &k_boombap_golden_era;" in idiom,
        "recipe 34 keeps the HipHop BASE idiom (bass and Synth B)")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab HipHop drums source gate: PASS")
