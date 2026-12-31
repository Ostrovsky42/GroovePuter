#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build/host-tests"
CXX="${CXX:-g++}"

mkdir -p "${BUILD_DIR}"
python3 "${ROOT_DIR}/tests/test_m3_motifs.py"
python3 "${ROOT_DIR}/tests/test_m36_recipes.py"
bash "${ROOT_DIR}/tests/run_genre_development_tests.sh"

python3 "${ROOT_DIR}/tests/test_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_preflash_build_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_generation_rng_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_song_generation_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_axis_hardware_feedback_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_smf_player_registry_forwarding_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_global_help_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_manual_help.py"
bash "${ROOT_DIR}/tests/test_generation_device_headers.sh"
bash "${ROOT_DIR}/tests/run_atlas4_contract.sh"
python3 "${ROOT_DIR}/tests/test_song_form_genre_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_genre_cant_grow_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_synth_a_bass_profile_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_cardputer_input_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_scene_revision_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_sampler_page_navigation_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_ui_session_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_midi_file_manager_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_midi_song_export_ui_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_parse_smf_export_file_parser.py"
python3 "${ROOT_DIR}/tests/test_hardware_candidate_packaging.py"
python3 "${ROOT_DIR}/tests/test_build_identity.py"
python3 "${ROOT_DIR}/tests/test_release_version_resolution.py"
python3 "${ROOT_DIR}/tests/test_performance_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_perform_t13_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_wavemorph_performance_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_theme_selection_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_usb_midi_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_pattern_midi_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_midi_static_init_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_midi_transport_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_song_playhead_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_midi_companion_foundation_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_seqtrak_master_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_smf_midi_wave_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_smf_route_persistence_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_atlas_sound_profile.py"
python3 "${ROOT_DIR}/tests/test_synth_persistence_source_regressions.py"
python3 "${ROOT_DIR}/tests/test_midi_probe.py"
bash "${ROOT_DIR}/tests/run_gp_breadcrumb_tests.sh"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_genre_defaults.cpp" \
  -o "${BUILD_DIR}/test_genre_defaults"

"${BUILD_DIR}/test_genre_defaults"

# Genre-lab stage 4: generated House profile header (data only, flash).
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_genre_lab_profiles_header.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_profiles_header"

"${BUILD_DIR}/test_genre_lab_profiles_header"

# Genre-lab stage 4D: House recipe 22 drums from the profile header.
python3 "${ROOT_DIR}/tests/test_genre_lab_house_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_house_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_house_drums"

"${BUILD_DIR}/test_genre_lab_house_drums"

# Genre-lab Techno recipe 23: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_techno_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_techno_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_techno_drums"

"${BUILD_DIR}/test_genre_lab_techno_drums"

# Genre-lab Rave recipe 24: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_rave_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_rave_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_rave_drums"

"${BUILD_DIR}/test_genre_lab_rave_drums"

# Genre-lab Acid recipe 25: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_acid_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_acid_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_acid_drums"

"${BUILD_DIR}/test_genre_lab_acid_drums"

# Genre-lab Electro recipe 26: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_electro_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_electro_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_electro_drums"

"${BUILD_DIR}/test_genre_lab_electro_drums"

# Genre-lab DnB recipe 27: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_dnb_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_dnb_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_dnb_drums"

"${BUILD_DIR}/test_genre_lab_dnb_drums"

# Genre-lab Darksynth recipe 28: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_darksynth_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_darksynth_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_darksynth_drums"

"${BUILD_DIR}/test_genre_lab_darksynth_drums"

# Genre-lab Synthwave recipe 29: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_outrun_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_outrun_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_outrun_drums"

"${BUILD_DIR}/test_genre_lab_outrun_drums"

# Genre-lab Reggae recipe 30: drums from genre-knowledge tables (bass and Synth B as BASE).
python3 "${ROOT_DIR}/tests/test_genre_lab_reggae_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_reggae_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_reggae_drums"

"${BUILD_DIR}/test_genre_lab_reggae_drums"

# Genre-lab Trip-Hop recipe 31: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_triphop_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_triphop_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_triphop_drums"

"${BUILD_DIR}/test_genre_lab_triphop_drums"

# Genre-lab Broken recipe 32: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_broken_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_broken_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_broken_drums"

"${BUILD_DIR}/test_genre_lab_broken_drums"

# Genre-lab Chip recipe 33: drums from genre-knowledge tables (one noise channel).
python3 "${ROOT_DIR}/tests/test_genre_lab_chip_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_chip_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_chip_drums"

"${BUILD_DIR}/test_genre_lab_chip_drums"

# Genre-lab HipHop recipe 34: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_hiphop_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_hiphop_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_hiphop_drums"

"${BUILD_DIR}/test_genre_lab_hiphop_drums"

# Genre-lab FunkSoul recipe 35: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_funksoul_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_funksoul_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_funksoul_drums"

"${BUILD_DIR}/test_genre_lab_funksoul_drums"

# Genre-lab UK garage recipe 36: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_ukgarage_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_ukgarage_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_ukgarage_drums"

"${BUILD_DIR}/test_genre_lab_ukgarage_drums"

# Genre-lab Lo-Fi recipe 37: drums from genre-knowledge tables.
python3 "${ROOT_DIR}/tests/test_genre_lab_lofi_drums_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_lofi_drums.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_lofi_drums"

"${BUILD_DIR}/test_genre_lab_lofi_drums"

# Genre-lab UK garage recipe 38 ("Corpus+"): Corpus drums, bass and Synth B from cell tables.
python3 -B "${ROOT_DIR}/tests/test_genre_lab_ukgarage_synths_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_ukgarage_synths.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_ukgarage_synths"

"${BUILD_DIR}/test_genre_lab_ukgarage_synths"

# Genre-lab Chip recipe 39 ("Corpus+"): Corpus drums, bass and Synth B from cell tables.
python3 -B "${ROOT_DIR}/tests/test_genre_lab_chip_synths_source.py"
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_lab_chip_synths.cpp" \
  -o "${BUILD_DIR}/test_genre_lab_chip_synths"

"${BUILD_DIR}/test_genre_lab_chip_synths"

# Genre-lab Corpus+ 40..43: phrase, answer, return, cadence and space.
bash "${ROOT_DIR}/tests/run_genre_lab_motif_synths_tests.sh"

# Genre-lab Corpus+ in the rhythm migration: step chords, kept drums and kept bass.
bash "${ROOT_DIR}/tests/run_genre_lab_corpus_plus_tests.sh"

# H2: Acid and Techno variants alternate with the G press; UK garage stays salt-selected.
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -Wno-unused-parameter \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/src/generation/generation_context.cpp" \
  "${ROOT_DIR}/src/phrase/runtime_synth_events.cpp" \
  "${ROOT_DIR}/src/generation/composition/tonal_profile.cpp" \
  "${ROOT_DIR}/src/generation/roles/melodic_pitch_intent.cpp" \
  "${ROOT_DIR}/src/generation/roles/bass_rhythm.cpp" \
  "${ROOT_DIR}/src/generation/roles/bass_pitch_behavior.cpp" \
  "${ROOT_DIR}/src/generation/roles/chord_progression.cpp" \
  "${ROOT_DIR}/src/generation/tonal/tonal_projector.cpp" \
  "${ROOT_DIR}/src/generation/tonal/tonal_materializer.cpp" \
  "${ROOT_DIR}/src/generation/migration/tonal_pattern_adapter.cpp" \
  "${ROOT_DIR}/tests/test_genre_press_alternation.cpp" \
  -o "${BUILD_DIR}/test_genre_press_alternation"

"${BUILD_DIR}/test_genre_press_alternation"


"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_global_help_content.cpp" \
  -o "${BUILD_DIR}/test_global_help_content"

"${BUILD_DIR}/test_global_help_content"

python3 "${ROOT_DIR}/tests/test_melody_navigation_source_regressions.py"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_atlas_runtime.cpp" \
  "${ROOT_DIR}/src/dsp/atlas_runtime.cpp" \
  -o "${BUILD_DIR}/test_atlas_runtime"

"${BUILD_DIR}/test_atlas_runtime"

bash "${ROOT_DIR}/tests/run_rhythm_browser_catalog_tests.sh"
bash "${ROOT_DIR}/tests/run_rhythm_browser_engine_tests.sh"
bash "${ROOT_DIR}/tests/run_drum_ctrl_backspace_tests.sh"
bash "${ROOT_DIR}/tests/run_drum_wave_rom_tables.sh"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_keyboard.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_keyboard"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_keyboard_external.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_keyboard_external"

"${BUILD_DIR}/test_performance_keyboard_external"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_keyboard_config_migration.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard_config.cpp" \
  -o "${BUILD_DIR}/test_performance_keyboard_config_migration"

"${BUILD_DIR}/test_performance_keyboard_config_migration"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_voice_leading_drift.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_voice_leading_drift"

"${BUILD_DIR}/test_performance_voice_leading_drift"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_project_key_sync.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_project_key_sync"

"${BUILD_DIR}/test_performance_project_key_sync"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_chord_cycle_order.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_chord_cycle_order"

"${BUILD_DIR}/test_performance_chord_cycle_order"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_external_note_queue.cpp" \
  -o "${BUILD_DIR}/test_external_note_queue"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_latency_histogram.cpp" \
  -o "${BUILD_DIR}/test_latency_histogram"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_mod_hold_tracker.cpp" \
  -o "${BUILD_DIR}/test_mod_hold_tracker"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_nudge_repeater.cpp" \
  -o "${BUILD_DIR}/test_nudge_repeater"

"${BUILD_DIR}/test_nudge_repeater"

"${BUILD_DIR}/test_mod_hold_tracker"

"${BUILD_DIR}/test_latency_histogram"

"${BUILD_DIR}/test_external_note_queue"

"${BUILD_DIR}/test_performance_keyboard"

"${CXX}" \
  -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_smart_play.cpp" \
  -o "${BUILD_DIR}/test_performance_smart_play"
"${BUILD_DIR}/test_performance_smart_play"

"${CXX}" \
  -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_smart_arp.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_smart_arp"
"${BUILD_DIR}/test_performance_smart_arp"

"${CXX}" \
  -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_chord_quality.cpp" \
  -o "${BUILD_DIR}/test_performance_chord_quality"
"${BUILD_DIR}/test_performance_chord_quality"

"${CXX}" \
  -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_harmony_context.cpp" \
  "${ROOT_DIR}/src/generation/roles/chord_progression.cpp" \
  "${ROOT_DIR}/src/generation/generation_context.cpp" \
  -o "${BUILD_DIR}/test_performance_harmony_context"
"${BUILD_DIR}/test_performance_harmony_context"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_midi_targets.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_midi_targets"

"${BUILD_DIR}/test_performance_midi_targets"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_song_cycle_boundary.cpp" \
  -o "${BUILD_DIR}/test_song_cycle_boundary"

"${BUILD_DIR}/test_song_cycle_boundary"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_scheduled_musical_event.cpp" \
  -o "${BUILD_DIR}/test_scheduled_musical_event"

"${BUILD_DIR}/test_scheduled_musical_event"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_scheduled_musical_event_queue.cpp" \
  -o "${BUILD_DIR}/test_scheduled_musical_event_queue"

"${BUILD_DIR}/test_scheduled_musical_event_queue"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_musical_event_queue.cpp" \
  -o "${BUILD_DIR}/test_musical_event_queue"

"${BUILD_DIR}/test_musical_event_queue"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_transport_sync.cpp" \
  -o "${BUILD_DIR}/test_midi_transport_sync"

"${BUILD_DIR}/test_midi_transport_sync"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_project_transport_timeline.cpp" \
  -o "${BUILD_DIR}/test_project_transport_timeline"

"${BUILD_DIR}/test_project_transport_timeline"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_project_transport_safety.cpp" \
  -o "${BUILD_DIR}/test_project_transport_safety"

"${BUILD_DIR}/test_project_transport_safety"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_document.cpp" \
  "${ROOT_DIR}/src/midi/smf_document.cpp" \
  -o "${BUILD_DIR}/test_smf_document"

"${BUILD_DIR}/test_smf_document"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_timing.cpp" \
  "${ROOT_DIR}/src/midi/smf_timing.cpp" \
  -o "${BUILD_DIR}/test_smf_timing"

"${BUILD_DIR}/test_smf_timing"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_scheduler.cpp" \
  "${ROOT_DIR}/src/midi/smf_scheduler.cpp" \
  "${ROOT_DIR}/src/midi/smf_timing.cpp" \
  -o "${BUILD_DIR}/test_smf_scheduler"

"${BUILD_DIR}/test_smf_scheduler"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_stream.cpp" \
  "${ROOT_DIR}/src/midi/smf_stream.cpp" \
  -o "${BUILD_DIR}/test_smf_stream"

"${BUILD_DIR}/test_smf_stream"



"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_channel_inspector.cpp" \
  -o "${BUILD_DIR}/test_smf_channel_inspector"

"${BUILD_DIR}/test_smf_channel_inspector"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_midi_visual.cpp" \
  -o "${BUILD_DIR}/test_smf_midi_visual"

"${BUILD_DIR}/test_smf_midi_visual"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_scheduled_smf_midi_event_queue.cpp" \
  -o "${BUILD_DIR}/test_scheduled_smf_midi_event_queue"

"${BUILD_DIR}/test_scheduled_smf_midi_event_queue"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_late_policy.cpp" \
  -o "${BUILD_DIR}/test_smf_late_policy"

"${BUILD_DIR}/test_smf_late_policy"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_dispatch_policy.cpp" \
  -o "${BUILD_DIR}/test_smf_dispatch_policy"

"${BUILD_DIR}/test_smf_dispatch_policy"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_project_gate_policy.cpp" \
  -o "${BUILD_DIR}/test_smf_project_gate_policy"

"${BUILD_DIR}/test_smf_project_gate_policy"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_snapshot_miss_contract.cpp" \
  -o "${BUILD_DIR}/test_snapshot_miss_contract"

# T3 reads GroovePuter.ino relative to the repo root.
(cd "${ROOT_DIR}" && "${BUILD_DIR}/test_snapshot_miss_contract")

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_routing.cpp" \
  -o "${BUILD_DIR}/test_smf_routing"

"${BUILD_DIR}/test_smf_routing"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_effective_route.cpp" \
  -o "${BUILD_DIR}/test_smf_effective_route"
"${BUILD_DIR}/test_smf_effective_route"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_loop.cpp" \
  -o "${BUILD_DIR}/test_smf_loop"
"${BUILD_DIR}/test_smf_loop"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_import_projection.cpp" \
  -o "${BUILD_DIR}/test_midi_import_projection"
"${BUILD_DIR}/test_midi_import_projection"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_energy_curve.cpp" \
  -o "${BUILD_DIR}/test_energy_curve"
"${BUILD_DIR}/test_energy_curve"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_genre_sound_preset.cpp" \
  -o "${BUILD_DIR}/test_genre_sound_preset"
"${BUILD_DIR}/test_genre_sound_preset"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_genre_sound_send.cpp" \
  -o "${BUILD_DIR}/test_genre_sound_send"
"${BUILD_DIR}/test_genre_sound_send"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_genre_sound_hint.cpp" \
  -o "${BUILD_DIR}/test_genre_sound_hint"
"${BUILD_DIR}/test_genre_sound_hint"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_genre_action_text.cpp" -o "${BUILD_DIR}/test_genre_action_text"
"${BUILD_DIR}/test_genre_action_text"

"${CXX}"   -std=c++17   -Wall   -Wextra   -Werror   -I"${ROOT_DIR}"   "${ROOT_DIR}/tests/test_smf_track_route_profile.cpp"   "${ROOT_DIR}/src/midi/smf_track_route_profile.cpp"   -o "${BUILD_DIR}/test_smf_track_route_profile"

"${BUILD_DIR}/test_smf_track_route_profile"

"${CXX}"   -std=c++17   -Wall   -Wextra   -Werror   -I"${ROOT_DIR}"   "${ROOT_DIR}/tests/test_smf_track_route_profile_runtime.cpp"   -o "${BUILD_DIR}/test_smf_track_route_profile_runtime"

"${BUILD_DIR}/test_smf_track_route_profile_runtime"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -I"${ROOT_DIR}" "${ROOT_DIR}/tests/test_smf_pending_start.cpp" -o "${BUILD_DIR}/test_smf_pending_start"

"${BUILD_DIR}/test_smf_pending_start"

# The real player service and its task on host threads: Load + Play has to start.
"${CXX}" -std=c++20 -I"${ROOT_DIR}/tests/freertos_host" -I"${ROOT_DIR}" -I"${ROOT_DIR}/platform_sdl" \
  "${ROOT_DIR}/tests/test_smf_player_start_service.cpp" \
  "${ROOT_DIR}/src/platform/cardputer_smf_player.cpp" \
  "${ROOT_DIR}"/src/midi/smf_{document,scheduler,stream,timing,track_route_profile}.cpp \
  -pthread -o "${BUILD_DIR}/test_smf_player_start_service"

"${BUILD_DIR}/test_smf_player_start_service"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_usb_midi_packet_pacer.cpp" \
  -o "${BUILD_DIR}/test_usb_midi_packet_pacer"

"${BUILD_DIR}/test_usb_midi_packet_pacer"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_control_event_queue.cpp" \
  -o "${BUILD_DIR}/test_midi_control_event_queue"

"${BUILD_DIR}/test_midi_control_event_queue"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_companion_settings.cpp" \
  "${ROOT_DIR}/src/midi/midi_companion_settings.cpp" \
  "${ROOT_DIR}/src/midi/midi_companion_settings_codec.cpp" \
  -o "${BUILD_DIR}/test_midi_companion_settings"

"${BUILD_DIR}/test_midi_companion_settings"

bash "${ROOT_DIR}/tests/run_midi_output_destination_tests.sh"
bash "${ROOT_DIR}/tests/run_midi_device_profile_ui_0_9_7_tests.sh"
bash "${ROOT_DIR}/tests/run_performance_macro_engine_tests.sh"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_usb_midi_output.cpp" \
  "${ROOT_DIR}/src/midi/usb_midi_output.cpp" \
  -o "${BUILD_DIR}/test_usb_midi_output"

"${BUILD_DIR}/test_usb_midi_output"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_usb_midi_disconnect_cleanup.cpp" \
  "${ROOT_DIR}/src/midi/usb_midi_output.cpp" \
  "${ROOT_DIR}/src/midi/midi_companion_settings.cpp" \
  -o "${BUILD_DIR}/test_usb_midi_disconnect_cleanup"

"${BUILD_DIR}/test_usb_midi_disconnect_cleanup"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_usb_midi_pending_release.cpp" \
  "${ROOT_DIR}/src/midi/usb_midi_output.cpp" \
  -o "${BUILD_DIR}/test_usb_midi_pending_release"

"${BUILD_DIR}/test_usb_midi_pending_release"

"${CXX}" \
  -std=c++17 \
  -O1 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_out_switch_din_gap.cpp" \
  "${ROOT_DIR}/src/midi/usb_midi_output.cpp" \
  -o "${BUILD_DIR}/test_midi_out_switch_din_gap"

"${BUILD_DIR}/test_midi_out_switch_din_gap"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_out_destination.cpp" \
  -o "${BUILD_DIR}/test_midi_out_destination"

"${BUILD_DIR}/test_midi_out_destination"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_cutoff_sweep.cpp" \
  -o "${BUILD_DIR}/test_cutoff_sweep"

"${BUILD_DIR}/test_cutoff_sweep"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wno-c++20-extensions \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_usb_midi_cutoff.cpp" \
  "${ROOT_DIR}/src/midi/usb_midi_output.cpp" \
  -o "${BUILD_DIR}/test_usb_midi_cutoff"

"${BUILD_DIR}/test_usb_midi_cutoff"

g++ -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_effect_layers.cpp" \
  -o "${BUILD_DIR}/test_effect_layers"

"${BUILD_DIR}/test_effect_layers"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_pattern_midi_articulation.cpp" \
  "${ROOT_DIR}/src/midi/usb_midi_output.cpp" \
  "${ROOT_DIR}/src/midi/midi_companion_settings.cpp" \
  -o "${BUILD_DIR}/test_pattern_midi_articulation"

"${BUILD_DIR}/test_pattern_midi_articulation"

# Dual-endpoint foundation: sparse note ownership and the DIN/UART transport.
"${CXX}" \
  -std=c++17 -Wall -Wextra -Werror -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_note_ownership_table.cpp" \
  -o "${BUILD_DIR}/test_midi_note_ownership_table"

"${BUILD_DIR}/test_midi_note_ownership_table"
echo "MIDI note ownership table: OK"

"${CXX}" \
  -std=c++17 -Wall -Wextra -Werror -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_uart_midi_transport_core.cpp" \
  -o "${BUILD_DIR}/test_uart_midi_transport_core"

"${BUILD_DIR}/test_uart_midi_transport_core"
echo "UART MIDI transport core: OK"

"${CXX}" \
  -std=c++17 -Wall -Wextra -Werror -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_cardputer_uart_midi_transport.cpp" \
  "${ROOT_DIR}/src/platform/cardputer_uart_midi_transport.cpp" \
  -o "${BUILD_DIR}/test_cardputer_uart_midi_transport"

"${BUILD_DIR}/test_cardputer_uart_midi_transport"
echo "Cardputer UART MIDI transport: OK"

"${CXX}" \
  -std=c++17 -Wall -Wextra -Werror -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_tee_midi_transport.cpp" \
  -o "${BUILD_DIR}/test_tee_midi_transport"

"${BUILD_DIR}/test_tee_midi_transport"
echo "Tee MIDI transport: OK"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_transport_clock_source.cpp" \
  -o "${BUILD_DIR}/test_transport_clock_source"

"${BUILD_DIR}/test_transport_clock_source"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_external_midi_transport_event_queue.cpp" \
  -o "${BUILD_DIR}/test_external_midi_transport_event_queue"

"${BUILD_DIR}/test_external_midi_transport_event_queue"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_external_midi_clock_tracker.cpp" \
  -o "${BUILD_DIR}/test_external_midi_clock_tracker"

"${BUILD_DIR}/test_external_midi_clock_tracker"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_usb_midi_realtime_parser.cpp" \
  -o "${BUILD_DIR}/test_usb_midi_realtime_parser"

"${BUILD_DIR}/test_usb_midi_realtime_parser"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_transport_clock_runtime.cpp" \
  -o "${BUILD_DIR}/test_transport_clock_runtime"

"${BUILD_DIR}/test_transport_clock_runtime"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_external_midi_clock_follower.cpp" \
  -o "${BUILD_DIR}/test_external_midi_clock_follower"

"${BUILD_DIR}/test_external_midi_clock_follower"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_external_midi_clock_follow_loop.cpp" \
  -o "${BUILD_DIR}/test_external_midi_clock_follow_loop"

"${BUILD_DIR}/test_external_midi_clock_follow_loop"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_usb_endpoint_health.cpp" \
  -o "${BUILD_DIR}/test_usb_endpoint_health"

"${BUILD_DIR}/test_usb_endpoint_health"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_external_transport_policy.cpp" \
  -o "${BUILD_DIR}/test_smf_external_transport_policy"

"${BUILD_DIR}/test_smf_external_transport_policy"


"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_scene_revision.cpp" \
  -o "${BUILD_DIR}/test_scene_revision"

"${BUILD_DIR}/test_scene_revision"


"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_file_name_policy.cpp" \
  -o "${BUILD_DIR}/test_midi_file_name_policy"

"${BUILD_DIR}/test_midi_file_name_policy"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -I"${ROOT_DIR}" "${ROOT_DIR}/tests/test_midi_directory_window.cpp" -o "${BUILD_DIR}/test_midi_directory_window"

"${BUILD_DIR}/test_midi_directory_window"


"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_smf_export_writer.cpp" \
  "${ROOT_DIR}/src/midi/smf_export_writer.cpp" \
  -o "${BUILD_DIR}/test_smf_export_writer"

"${BUILD_DIR}/test_smf_export_writer" "${BUILD_DIR}/smf_export_fixture.mid"
python3 "${ROOT_DIR}/tests/parse_smf_export_fixture.py" \
  "${BUILD_DIR}/smf_export_fixture.mid"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_song_export.cpp" \
  "${ROOT_DIR}/src/midi/midi_song_export.cpp" \
  "${ROOT_DIR}/src/midi/smf_export_writer.cpp" \
  "${ROOT_DIR}/src/midi/smf_document.cpp" \
  "${ROOT_DIR}/src/phrase/runtime_synth_events.cpp" \
  -o "${BUILD_DIR}/test_midi_song_export"

"${BUILD_DIR}/test_midi_song_export"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_midi_song_export_file.cpp" \
  "${ROOT_DIR}/src/midi/midi_song_export_file.cpp" \
  "${ROOT_DIR}/src/midi/midi_song_export.cpp" \
  "${ROOT_DIR}/src/midi/smf_export_writer.cpp" \
  "${ROOT_DIR}/src/midi/smf_stream.cpp" \
  "${ROOT_DIR}/src/phrase/runtime_synth_events.cpp" \
  -o "${BUILD_DIR}/test_midi_song_export_file"

"${BUILD_DIR}/test_midi_song_export_file" \
  "${BUILD_DIR}/smf_song_export_fixture.mid"
python3 "${ROOT_DIR}/tests/parse_smf_export_file.py" \
  "${BUILD_DIR}/smf_song_export_fixture.mid" --expect-file-fixture


"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_ui_session_state.cpp" \
  -o "${BUILD_DIR}/test_ui_session_state"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_theme_cyber_palette.cpp" \
  -o "${BUILD_DIR}/test_theme_cyber_palette"

"${BUILD_DIR}/test_theme_cyber_palette"

"${CXX}" -std=c++17 -Wall -Wextra -Werror -Wno-c++20-extensions -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_arrangement_style.cpp" -o "${BUILD_DIR}/test_arrangement_style"
"${BUILD_DIR}/test_arrangement_style"

"${BUILD_DIR}/test_ui_session_state"


"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_cardputer_input_edges.cpp" \
  -o "${BUILD_DIR}/test_cardputer_input_edges"

"${BUILD_DIR}/test_cardputer_input_edges"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_wave_morph_synth_voice.cpp" \
  "${ROOT_DIR}/src/dsp/wave_morph_synth_voice.cpp" \
  -o "${BUILD_DIR}/test_wave_morph_synth_voice"

"${BUILD_DIR}/test_wave_morph_synth_voice"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_patterns.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_patterns"

"${BUILD_DIR}/test_performance_patterns"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_performance_euclid_pulse.cpp" \
  "${ROOT_DIR}/src/input/performance_keyboard.cpp" \
  -o "${BUILD_DIR}/test_performance_euclid_pulse"

"${BUILD_DIR}/test_performance_euclid_pulse"

"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-unused-parameter \
  -Wno-misleading-indentation \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_tr606_drum_voice.cpp" \
  "${ROOT_DIR}/src/dsp/mini_drumvoices.cpp" \
  "${ROOT_DIR}/src/dsp/audio_wavetables.cpp" \
  "${ROOT_DIR}/src/dsp/tube_distortion.cpp" \
  -o "${BUILD_DIR}/test_tr606_drum_voice"

"${BUILD_DIR}/test_tr606_drum_voice"

"${CXX}" \
  -std=c++17 \
  -O1 \
  -fsanitize=undefined,float-cast-overflow \
  -fno-sanitize-recover=all \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_drum_phase_wrap.cpp" \
  "${ROOT_DIR}/src/dsp/mini_drumvoices.cpp" \
  "${ROOT_DIR}/src/dsp/audio_wavetables.cpp" \
  "${ROOT_DIR}/src/dsp/tube_distortion.cpp" \
  -o "${BUILD_DIR}/test_drum_phase_wrap"
"${BUILD_DIR}/test_drum_phase_wrap" 808
"${BUILD_DIR}/test_drum_phase_wrap" 909


"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -Wno-c++20-extensions \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_song_pattern_materializer.cpp" \
  -o "${BUILD_DIR}/test_song_pattern_materializer"

"${BUILD_DIR}/test_song_pattern_materializer"

python3 tests/test_remove_texture_mode_runtime.py

ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
  bash "${ROOT_DIR}/tests/run_rhythm_stage7c_tests.sh"

ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
  bash "${ROOT_DIR}/tests/run_feel_stage8_tests.sh"

ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
  bash "${ROOT_DIR}/tests/run_bass_stage9_tests.sh"

ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
  bash "${ROOT_DIR}/tests/run_chord_stage10_tests.sh"

bash "${ROOT_DIR}/tests/run_0918_lead_tests.sh"
bash "${ROOT_DIR}/tests/run_0918_generated_melody_tests.sh"

ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
  bash "${ROOT_DIR}/tests/run_melodic_stage11_tests.sh"

ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
  bash "${ROOT_DIR}/tests/run_phrase_stage12_tests.sh"

ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
  bash "${ROOT_DIR}/tests/run_generation_stage13_tests.sh"

# Unified Song slots: ownership, exact Pattern/Melody playback and display source contract.
ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=0}" \
  bash "${ROOT_DIR}/tests/run_unified_song_slots_tests.sh"

# Melody slot navigation (Q..I / B) and the UI navigation tests: TEMPO + MIDI
# IN Space mute, Alt+N new empty Melody. Both were written but never run.
bash "${ROOT_DIR}/tests/run_melody_slot_navigation_tests.sh"
bash "${ROOT_DIR}/tests/run_ui_navigation_tests.sh"

# 0.9.19 S1: synth engine switches never free or swap an engine in the AudioTask.
bash "${ROOT_DIR}/tests/run_s1_synth_engine_switch_tests.sh"

# 0.9.19 S1: Synth page restores the MORE tab before its components exist.
bash "${ROOT_DIR}/tests/run_s1_synth_page_restore_tests.sh"

# Genre-lab: HARMONY=GRAPH in every genre (BASE, Corpus, Psytrance/Chicago Jack/LoFi House).
bash "${ROOT_DIR}/tests/run_genre_lab_graph_coverage_tests.sh"

# 0.9.23 T13: pure key-header / EUCLID step helpers (no SDL).
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_perform_key_header.cpp" \
  -o "${BUILD_DIR}/test_perform_key_header"

"${BUILD_DIR}/test_perform_key_header"

# 0.9.23 T14: UiViewContinuityState stays 16 bytes with the [LOOP] tab (pure).
"${CXX}" \
  -std=c++17 \
  -Wall \
  -Wextra \
  -Werror \
  -I"${ROOT_DIR}" \
  "${ROOT_DIR}/tests/test_ui_view_continuity_loop_tab.cpp" \
  -o "${BUILD_DIR}/test_ui_view_continuity_loop_tab"

"${BUILD_DIR}/test_ui_view_continuity_loop_tab"
