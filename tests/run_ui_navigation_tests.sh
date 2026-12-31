#!/usr/bin/env bash
# UI tests that need the full SDL source set (real MiniAcidDisplay + engine):
# TEMPO panel and the MIDI IN Space mute, Alt+N new empty Melody and chords.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="$ROOT/build/host-tests/ui-navigation"
mkdir -p "$BUILD"
CXX="${CXX:-g++}"

# Melody chord focus and chord-tone helpers: pure, no SDL.
"${CXX:-g++}" -std=c++17 -Wall -Wextra -I"$ROOT" \
  "$ROOT/tests/test_phrase_chord_focus.cpp" -o "$BUILD/test_phrase_chord_focus"
"$BUILD/test_phrase_chord_focus"
echo "Melody chord focus PASS"

"$CXX" -std=c++17 -Wall -Wextra -Wno-c++20-extensions -I"$ROOT" \
  -I"$ROOT/platform_sdl" -include arduino_compat.h \
  "$ROOT/tests/test_develop_variations.cpp" -o "$BUILD/test_develop_variations"
"$BUILD/test_develop_variations"

# The Melody roll's playback strip uses the overview's mapping: pure, no SDL.
"${CXX:-g++}" -std=c++17 -Wall -Wextra -I"$ROOT" \
  "$ROOT/tests/test_melody_roll_playhead.cpp" -o "$BUILD/test_melody_roll_playhead"
"$BUILD/test_melody_roll_playhead"

# HUB MIDI per-bar strip cells: pure, no SDL.
"${CXX:-g++}" -std=c++17 -Wall -Wextra -I"$ROOT" \
  "$ROOT/tests/test_hub_midi_rows.cpp" -o "$BUILD/test_hub_midi_rows"
"$BUILD/test_hub_midi_rows"

# PROJECT page list wrap, name caret and duplicate-name check: pure, no SDL.
"${CXX:-g++}" -std=c++17 -Wall -Wextra -I"$ROOT" \
  "$ROOT/tests/test_project_page_ux.cpp" -o "$BUILD/test_project_page_ux"

# PROJECT MIDI IMPORT track list: targets, clash rule, masks, range: pure.
"${CXX:-g++}" -std=c++17 -Wall -Wextra -I"$ROOT" \
  "$ROOT/tests/test_import_screen.cpp" -o "$BUILD/test_import_screen"
"$BUILD/test_import_screen"
"$BUILD/test_project_page_ux"

cd "$ROOT/platform_sdl"
mapfile -t SRCS < <(
  awk '/^SOURCES :=/ { c = 1; next } c && /^[^[:space:]]/ { c = 0 }
       c { l = $0; sub(/^[[:space:]]+/, "", l); sub(/[[:space:]]*\\[[:space:]]*$/, "", l);
           n = split(l, p, /[[:space:]]+/);
           for (i = 1; i <= n; i++) if (p[i] != "" && p[i] != "sdl_main.cpp") print p[i] }' Makefile
)
if (( ${#SRCS[@]} == 0 )); then
  echo "UI NAVIGATION ERROR: failed to resolve SDL source set" >&2
  exit 3
fi

for test in test_g1_rhythms test_g1_answer test_project_new_dialog test_digit_jumps_player test_tempo_sync_ui test_melody_note_timing_ui test_melody_new_empty_ui test_melody_chord_playback test_melody_list_edit_target test_melody_bar_selection_and_note_settings test_melody_vary_bar test_local_melody_compare test_pattern_pair_view test_pair_play test_pair_navigation_playback test_tempo_ctrl_keys test_midi_import_audible test_drum_sound_groove; do
  "$CXX" -std=c++17 -Wall -Wextra -Wno-c++20-extensions \
    -I.. -I. -include arduino_compat.h \
    $(sdl2-config --cflags) $(pkg-config --cflags SDL2_gfx) -O1 \
    "${SRCS[@]}" "../tests/${test}.cpp" \
    $(sdl2-config --libs) $(pkg-config --libs SDL2_gfx) \
    -o "$BUILD/$test"
done

# The tests create project files in their working directory: keep that out
# of the repository.
WORK="$(mktemp -d "${TMPDIR:-/tmp}/gp-ui-navigation.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
cd "$WORK"
SDL_VIDEODRIVER=offscreen "$BUILD/test_g1_answer"
SDL_VIDEODRIVER=offscreen "$BUILD/test_g1_rhythms"
node --test "$ROOT/tests/test_my_drums.mjs"
node "$ROOT/examples/my-drums/export.mjs"
mkdir "$WORK/custom"
(
  cd "$WORK/custom"
  SDL_VIDEODRIVER=offscreen "$BUILD/test_g1_answer" "$ROOT/examples/my-drums"
)
"$CXX" -std=c++17 -Wall -Wextra -Wno-c++20-extensions -I"$ROOT" \
  -I"$ROOT/platform_sdl" -include arduino_compat.h \
  "$ROOT/tests/test_melody_answer.cpp" -o "$BUILD/test_melody_answer"
"$BUILD/test_melody_answer"
"$BUILD/test_tempo_sync_ui" > "$BUILD/test_tempo_sync_ui.out"
tail -1 "$BUILD/test_tempo_sync_ui.out"
"$BUILD/test_melody_new_empty_ui" > /dev/null
echo "UI navigation: Alt+N new empty Melody, chord edit and recording PASS"
"$BUILD/test_melody_chord_playback"
"$BUILD/test_melody_list_edit_target"
"$BUILD/test_melody_bar_selection_and_note_settings"
"$BUILD/test_melody_note_timing_ui"
"$BUILD/test_melody_vary_bar"
"$BUILD/test_local_melody_compare"
"$BUILD/test_pattern_pair_view"
"$BUILD/test_pair_play"
"$BUILD/test_pair_navigation_playback"
"$BUILD/test_tempo_ctrl_keys"
"$BUILD/test_midi_import_audible"
"$BUILD/test_project_new_dialog"
"$BUILD/test_digit_jumps_player"
"$BUILD/test_drum_sound_groove"
