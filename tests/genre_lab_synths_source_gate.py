"""Shared source gate for the genre-lab "Corpus+" synth headers (recipes 38..43): no heap, no
mutable statics, tables constexpr and not from the corpus header, no genre names in identifiers,
one wiring point in genre_idiom.h and the step chords built only for these recipes."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IDIOM_DIR = ROOT / "src/generation/idiom"


def body_of(code):
    return re.sub(r"//[^\n]*", "", code)


def check_header(path, guard, require):
    code = path.read_text(encoding="utf-8")
    require(code.startswith(f"#ifndef {guard}\n#define {guard}\n"), f"{path.name}: include guard opens")
    require(code.rstrip().endswith(f"#endif  // {guard}"), f"{path.name}: include guard closes")
    body = body_of(code)
    for banned in ("new ", "malloc", "std::vector", "std::string", "std::map", "getenv", "printf"):
        require(banned not in body, f"{path.name} must not use {banned.strip()}")
    require(re.search(r"^\s*static\s+(?!_assert|constexpr|inline)", body, re.M) is None,
            f"no mutable statics in {path.name}")
    require("genre_lab_profiles.generated.h" not in code,
            f"{path.name}: tables are genre knowledge, not the corpus header")
    require(re.search(r"\b(garage|ukg|chip|chiptune|rave)\w*", body, re.I) is None,
            f"{path.name}: genre-blind code, no genre name in identifiers")
    require("press & 1" not in body and "press % 2" not in body,
            f"{path.name}: no hidden parity alternation")
    return code, body


def check_recipe(recipe, mode, corpus, require):
    check_header(IDIOM_DIR / "genre_lab_cell_synths.h",
                 "GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_CELL_SYNTHS_H", require)
    name = f"genre_lab_recipe{recipe}_synths.h"
    code, body = check_header(IDIOM_DIR / name,
                              f"GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE{recipe}_SYNTHS_H", require)
    require("cell weights are percentages" in code, f"{name}: weight static_assert")
    for table in ("kBassCells", "kBassLively", "kLeadCells", "kLeadLively"):
        require(re.search(rf"inline constexpr (cells::)?Cell {table}\[\]", code) is not None,
                f"{name}: {table} is an inline constexpr table (flash)")
    check_wiring(recipe, mode, corpus, name, body, require)


def check_wiring(recipe, mode, corpus, name, body, require):
    require(f"applyRecipe{corpus}Drums(request, *drums);" in body,
            f"{name}: the drums are those of Corpus {corpus}, written first")
    idiom = (IDIOM_DIR / "genre_idiom.h").read_text(encoding="utf-8")
    require(f"if (request.generativeMode == {mode} && request.recipe == {recipe}) {{\n"
            f"    genre_lab::applyRecipe{recipe}Synths(request, bass, lead, drums);\n"
            "    return true;" in idiom, f"recipe {recipe} wired for mode {mode} only")
    require(idiom.count(f"applyRecipe{recipe}Synths(request, bass, lead, drums)") == 1,
            f"one call site of applyRecipe{recipe}Synths")
    require(f"(generativeMode == {mode} && recipe == {recipe})" in idiom,
            f"writesStepChordSynths names mode {mode} recipe {recipe}")
    inc_corpus = idiom.find(f'#include "genre_lab_recipe{corpus}_drums.h"')
    inc = idiom.find(f'#include "{name}"')
    require(inc_corpus >= 0 and inc > inc_corpus, f"{name} included after the Corpus {corpus} drums")
    mig = (ROOT / "src/generation/migration/strong_rhythm_migration.cpp").read_text(encoding="utf-8")
    require("GenreIdiom::writesStepChordSynths(idiom.generativeMode, idiom.recipe)" in mig,
            "the step chords are built only for the Corpus+ recipes")
    require("idiom.keptKickMask = " in mig, "DRUMS: KEEP hands the kept kick to the bass")
