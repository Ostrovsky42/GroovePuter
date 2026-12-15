#!/usr/bin/env python3
"""Source gate for genre-lab Chip recipe 39 ("Corpus+"): bass and Synth B from the cell
tables of genre_lab_recipe39_synths.h after the Corpus 33 drums; the checks live in
genre_lab_synths_source_gate.py."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from genre_lab_synths_source_gate import check_recipe  # noqa: E402

failures = []


def require(ok, what):
    if not ok:
        failures.append(what)


check_recipe(39, 8, 33, require)
if failures:
    print("\n".join("FAIL: " + f for f in failures))
    sys.exit(1)
print("genre-lab recipe 39 synths source gate: PASS")
