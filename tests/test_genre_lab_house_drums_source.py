#!/usr/bin/env python3
"""Source gate for genre-lab House recipe 22 drums (stage 4D): no heap, no mutable state,
the profile header is read only by the drum writer, provenance asserts are present."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DRUMS = ROOT / "src/generation/idiom/genre_lab_recipe22_drums.h"
failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


code = DRUMS.read_text(encoding="utf-8")
body = re.sub(r"//[^\n]*", "", code)
for banned in ("new ", "malloc", "std::vector", "std::string", "std::map"):
    require(banned not in body, f"genre_lab_recipe22_drums.h must not use {banned.strip()}")
require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
        "no mutable statics in genre_lab_recipe22_drums.h")
for role in ("kick must be measured", "snare must be a prior", "hat must be a prior",
             "ohat must be a prior"):
    require(role in code, f"static_assert '{role}' is missing")

users = [p for p in (ROOT / "src").rglob("*.[hc]*")
         if "genre_lab_profiles.generated.h" in p.read_text(encoding="utf-8", errors="ignore")
         and p.name != "genre_lab_profiles.generated.h"]
require([p.name for p in users] == ["genre_lab_recipe22_drums.h"],
        f"only genre_lab_recipe22_drums.h includes the profile header, found {[p.name for p in users]}")

idiom = (ROOT / "src/generation/idiom/genre_idiom.h").read_text(encoding="utf-8")
require("request.generativeMode == 9 && request.recipe == 22 && drums != nullptr" in idiom,
        "the corpus drums run only for House recipe 22 and only when G replaces drums")

if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab House drums source gate: PASS")
