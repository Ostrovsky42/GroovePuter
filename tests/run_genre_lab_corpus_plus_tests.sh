#!/usr/bin/env bash
# Genre-lab "Corpus+" (recipes 38..43) inside the rhythm migration: step chords and what the
# idiom is handed when drums or a voice are kept.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build/host-tests"
mkdir -p "${BUILD_DIR}"

SOURCES=(
  "${ROOT_DIR}/src/generation/generation_context.cpp"
  "${ROOT_DIR}/src/generation/composition/rhythm_selection.cpp"
  "${ROOT_DIR}/src/generation/composition/generation_profile.cpp"
  "${ROOT_DIR}/src/generation/composition/phrase_length_request.cpp"
  "${ROOT_DIR}/src/generation/composition/tonal_profile.cpp"
  "${ROOT_DIR}/src/generation/feel/feel_interpreter.cpp"
  "${ROOT_DIR}/src/generation/feel/feel_pattern_adapter.cpp"
  "${ROOT_DIR}/src/generation/rhythm/rhythm_catalog.cpp"
  "${ROOT_DIR}/src/generation/rhythm/relationship_resolver.cpp"
  "${ROOT_DIR}/src/generation/rhythm/rhythm_realizer.cpp"
  "${ROOT_DIR}/src/generation/rhythm/rhythm_realizer_evolution.cpp"
  "${ROOT_DIR}/src/generation/rhythm/reference_vocabulary.cpp"
  "${ROOT_DIR}/src/generation/materialization/pattern_materializer.cpp"
  "${ROOT_DIR}/src/generation/roles/semantic_pattern_projector.cpp"
  "${ROOT_DIR}/src/generation/roles/bass_rhythm.cpp"
  "${ROOT_DIR}/src/generation/roles/bass_pitch_behavior.cpp"
  "${ROOT_DIR}/src/generation/roles/chord_rhythm.cpp"
  "${ROOT_DIR}/src/generation/roles/chord_progression.cpp"
  "${ROOT_DIR}/src/generation/roles/melodic_motif.cpp"
  "${ROOT_DIR}/src/generation/roles/melodic_pitch_intent.cpp"
  "${ROOT_DIR}/src/generation/tonal/tonal_projector.cpp"
  "${ROOT_DIR}/src/generation/tonal/tonal_materializer.cpp"
  "${ROOT_DIR}/src/generation/harmony/harmonic_source.cpp"
  "${ROOT_DIR}/src/generation/migration/tonal_pattern_adapter.cpp"
  "${ROOT_DIR}/src/generation/migration/strong_rhythm_migration.cpp"
)

"${CXX:-g++}" -std=c++17 -Wall -Wextra -Werror \
  -Wno-c++20-extensions -Wno-unused-but-set-variable \
  -I"${ROOT_DIR}" \
  "${SOURCES[@]}" \
  "${ROOT_DIR}/tests/test_genre_lab_corpus_plus_migration.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_corpus_plus_migration"
"${BUILD_DIR}/test_genre_lab_corpus_plus_migration"
