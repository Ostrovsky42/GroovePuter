"""Check the fixed-storage motif writer and the dispatch of recipes 40..43."""
from genre_lab_synths_source_gate import IDIOM_DIR, check_header, check_wiring


def require(ok, message):
    assert ok, message


check_header(IDIOM_DIR / "genre_lab_motif.h", "GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_MOTIF_H",
             require)
for recipe, mode, corpus in ((40, 15, 37), (41, 6, 31), (42, 11, 34), (43, 1, 29)):
    name = f"genre_lab_recipe{recipe}_synths.h"
    _, body = check_header(IDIOM_DIR / name,
                           f"GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE{recipe}_SYNTHS_H", require)
    check_wiring(recipe, mode, corpus, name, body, require)
    for table in ("kBass", "kPhrases", "kAnswers", "kCadences", "kContours"):
        require(any("inline constexpr" in line for line in body.splitlines()
                    if f" {table}[] = " in line), f"{name}: {table} lives in constexpr storage")
print("Genre-lab motif recipes 40..43 source gate: PASS")
