#!/usr/bin/env bash
# Host checks for the combined tree. No hardware or user storage is opened.
set -euo pipefail
cd "$(dirname "$0")/.."
source tests/lib/isolated_workdir.sh
isolated_init
export TMPDIR="$GP_WORK" SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy
out="$PWD/build/instrument-polish"
# Set GROOVEPUTER_TILT=1 for the ADV menu and keep both object sets independent.
sdl_flags=
if [[ "${GROOVEPUTER_TILT:-0}" == 1 ]]; then
  out="$out/tilt"
  sdl_flags=-DGROOVEPUTER_TILT=1
fi
mkdir -p "$out"
cxx="${CXX:-g++}"
"$cxx" -std=c++17 -I. tests/test_melody_range.cpp -o "$out/test_melody_range"
"$out/test_melody_range"
"$cxx" -std=c++17 -I. tests/test_edit_history.cpp -o "$out/test_edit_history"
"$out/test_edit_history"
cases=(global_help_overlay manual_record_session drum_song_frames generation_off rc_clock edit_history_ui manual_start_ui tempo_sync_ui synth_focus dx_editor dx_steps_shared steps_pair_block steps_pair_sdl dx_midi_track dx_engine_switch dx_hub_slots dx_song_ui song_loop_capture dx_storage dx_song_export song_export_map_storage song_export_map_ui
       instrument_session local_melody_compare performance_boundary_ui perform_page_arrows tilt_menu digit_jumps_player
       melody_range_ui local_pitch_pcm pattern_range_engine synth_clipboard_mode melody_new_empty_ui melody_slot_navigation more_melody_undo melody_vary_bar cr_phase10_menu
       drum_lanes drum_tone_storage drum_step_timbre drum_sound_groove 0_9_14_pml_e_ui 0_9_14_pml_c_reuse 0_9_9_phw_p1_placement
       h5_sdl_process_restart project_new_dialog g6_failed_save 0975_matrix 0978_mute_hud 0980_song_drum_boundary
       project_protection project_melody_copy project_melody_reload g6_selection_rollback
       project_usb_role_ui 0_9_14_save_keeps_undo hgs_song_storage midi_import_ranges
       u4b6_make_phrase_entry looper_melody_undo looper_internal)
make -s -C platform_sdl -j"${JOBS:-3}" -f - OUT="$out" SEQTRAK_FLAGS="$sdl_flags" CASES="${cases[*]}" polish <<'MAKE'
include ../tests/seqtrak_sdl.mk
$(foreach name,$(CASES),$(eval $(call compile,../tests/test_$(name).cpp)))
.PHONY: polish
polish: $(addprefix $(OUT)/test_,$(CASES))
MAKE
for name in "${cases[@]}"; do
  mkdir "$GP_WORK/$name"
  (
    cd "$GP_WORK/$name"
    export GROOVEPUTER_LEARN_PATH="$PWD/cc.dat"
    if [[ "$name" == manual_record_session ]]; then
      "$out/test_$name" record
      "$out/test_$name" resume
      cmp grooveputer/midi/Handmade-Song1{,-2}.mid
    elif [[ "$name" == instrument_session ]]; then
      for action in create resume reopen copy verify; do "$out/test_$name" "$action"; done
      song=grooveputer/midi/Session-Song1
      cmp "$song.mid" "$song-2.mid"
      cmp "$song-3.mid" "$song-4.mid"
      if cmp -s "$song.mid" "$song-3.mid"; then echo "Missing continuation" >&2; exit 1; fi
      copy=grooveputer/midi/SessionX-Song1
      cmp "$song-4.mid" "$copy.mid"
      cmp "$song-4.mid" "$song-5.mid"
      cmp "$copy-2.mid" "$copy-3.mid"
      if cmp -s "$copy.mid" "$copy-2.mid"; then echo "Missing copy edits" >&2; exit 1; fi
      sha256sum "$song"*.mid "$copy"*.mid
    elif [[ "$name" == project_protection ]]; then
      "$out/test_$name" edit
      "$out/test_$name" boot
      cp Guard.json before.json
      printf broken >grooveputer/save-as.pending
      "$out/test_$name" blocked
      cmp before.json Guard.json
    else
      "$out/test_$name"
    fi
  )
  echo "PASS $name"
done

midi_check_case() {
  local name="$1"
  shift
  "$cxx" -std=c++17 -O1 -Wall -Wextra -Werror -Wno-c++20-extensions -I. "tests/test_$name.cpp" "$@" -o "$out/$name"
  if [[ "$name" == midi_song_export_file ]]; then
    isolated_run "$out/$name" "$GP_WORK/export.mid"
    python3 tests/parse_smf_export_file.py "$GP_WORK/export.mid" --expect-file-fixture
  else
    isolated_run "$out/$name"
  fi
  echo "PASS $name"
}
for name in tee_midi_transport c9_tee_recovery external_midi_clock_tracker external_midi_clock_startup \
            external_midi_clock_follower external_midi_clock_follow_loop external_follow_gate transport_clock_runtime \
            external_midi_clock_input external_midi_transport_event_queue transport_clock_source uart_midi_transport_core \
            usb_endpoint_health midi_out_destination usb_midi_packet_pacer; do
  midi_check_case "$name"
done
midi_check_case midi_transport_settings_persistence src/midi/midi_companion_settings.cpp src/midi/midi_companion_settings_codec.cpp
midi_check_case musical_event_queue
midi_check_case audio_ui_relief
midi_check_case audio_profile
midi_check_case drum_span
midi_check_case core_idle_probe -pthread
midi_check_case drum_worker
midi_check_case drum_worker -DGROOVEPUTER_DUAL_HOST -pthread
midi_check_case dx_render_math src/dsp/filter.cpp
midi_check_case dx_bus_fx src/dsp/one_knob_compressor.cpp src/dsp/tube_distortion.cpp
midi_check_case drum_render_coefficients src/dsp/{mini_drumvoices,transient_shaper,tube_distortion,audio_wavetables}.cpp -Wno-unused-parameter -Wno-misleading-indentation
midi_check_case midi_transport_sync
midi_check_case smf_external_transport_policy
midi_check_case energy_curve
midi_check_case cardputer_uart_midi_transport src/platform/cardputer_uart_midi_transport.cpp
for name in usb_midi_pending_release midi_out_switch_din_gap usb_midi_output usb_midi_disconnect_cleanup \
            usb_midi_smf_output pattern_midi_articulation usb_midi_cutoff; do
  midi_check_case "$name" src/midi/usb_midi_output.cpp src/midi/midi_companion_settings.cpp
done
midi_check_case usb_midi_cutoff -DGROOVEPUTER_TILT=1 src/midi/usb_midi_output.cpp src/midi/midi_companion_settings.cpp
midi_check_case midi_song_export src/midi/midi_song_export.cpp src/midi/smf_export_writer.cpp \
  src/midi/smf_document.cpp src/phrase/runtime_synth_events.cpp
midi_check_case midi_song_export_file src/midi/midi_song_export_file.cpp src/midi/midi_song_export.cpp \
  src/midi/smf_export_writer.cpp src/midi/smf_stream.cpp src/phrase/runtime_synth_events.cpp
for name in midi_song_export_ui_source_regressions pattern_phrase_p2_executor_contract genre_cant_grow_source_regressions ui_session_source_regressions \
            looper_source_regressions synth_persistence_source_regressions cardputer_memory_baseline_source_regressions \
            release_version_resolution build_identity hardware_candidate_packaging generation_activation_0_9_9_source instrument_stand; do
  python3 "tests/test_$name.py"
done
bash tests/run_smart_play_tests.sh looper_engine looper_record_sound
bash tests/run_0975_live.sh
bash tests/run_performance_macro_engine_tests.sh
bash tests/run_0_9_11_c4_midi_convergence_tests.sh
bash tests/run_midi_output_destination_tests.sh
OUT="$out/p1-dx" bash tests/run_dx_output_bench.sh
OUT="$out/p79-midi" bash tests/run_0979_midi_matrix.sh
OUT="$out/p77-storage" bash tests/run_project_power_loss.sh
echo 'Instrument Polish host checks PASS'
