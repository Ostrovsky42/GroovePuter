CXX ?= clang++
CXXFLAGS ?= -std=c++17 -I.. -I. -include arduino_compat.h -DUSE_RETRO_THEME -DUSE_AMBER_THEME -DGROOVEPUTER_FELUCCA_ANALOG=1

# Depends on SDL2 and SDL2_gfx. Install via Homebrew with:
# brew install sdl2 sdl2_gfx

SDL_CFLAGS := $(shell sdl2-config --cflags 2>/dev/null)
SDL_LIBS := $(shell sdl2-config --libs 2>/dev/null)

ifeq ($(strip $(SDL_CFLAGS)),)
  SDL_CFLAGS := -I/usr/include/SDL2 -D_THREAD_SAFE
  SDL_LIBS := -lSDL2
endif

SDL_GFX_CFLAGS := $(shell pkg-config --cflags SDL2_gfx 2>/dev/null)
SDL_GFX_LIBS := $(shell pkg-config --libs SDL2_gfx 2>/dev/null)

ifeq ($(strip $(SDL_GFX_CFLAGS)),)
  SDL_GFX_CFLAGS := -I/opt/homebrew/include/SDL2
  SDL_GFX_LIBS := -L/opt/homebrew/lib -lSDL2_gfx
endif

TARGET := grooveputer
SOURCES := \
	../src/dsp/filter.cpp \
	../src/dsp/mini_tb303.cpp \
	../src/dsp/mini_drumvoices.cpp \
	../src/dsp/tube_distortion.cpp \
	../src/dsp/miniacid_engine.cpp \
	../src/dsp/atlas_runtime.cpp \
	../src/dsp/swappable_synth_voice.cpp \
	../src/dsp/sid_synth_voice.cpp \
	../src/dsp/sid_synth.cpp \
	../src/dsp/ay_synth_voice.cpp \
	../src/dsp/sh101_synth_voice.cpp \
	../src/dsp/sn76489_synth_voice.cpp \
	../src/dsp/wave_morph_synth_voice.cpp \
	../src/dsp/mode_manager.cpp \
	../src/dsp/genre_manager.cpp \
	../src/dsp/audio_wavetables.cpp \
	../src/dsp/formant_synth.cpp \
	../src/dsp/pattern_generator.cpp \
	../src/dsp/tape_fx.cpp \
	../src/dsp/tape_looper.cpp \
	../src/dsp/drum_reverb.cpp \
	../src/dsp/one_knob_compressor.cpp \
	../src/dsp/transient_shaper.cpp \
	../src/dsp/groove_profile.cpp \
	../src/dsp/advanced_pattern_generator.cpp \
	../src/phrase/runtime_synth_events.cpp ../src/phrase/runtime_synth_playback.cpp \
	../src/generation/generation_context.cpp \
	../src/generation/rhythm_browser/rhythm_browser_catalog.cpp \
	../src/generation/composition/rhythm_selection.cpp \
	../src/generation/composition/generation_profile.cpp \
	../src/generation/composition/phrase_length_request.cpp \
	../src/generation/composition/tonal_profile.cpp \
	../src/generation/feel/feel_interpreter.cpp \
	../src/generation/feel/feel_pattern_adapter.cpp \
	../src/generation/rhythm/rhythm_catalog.cpp \
	../src/generation/rhythm/relationship_resolver.cpp \
	../src/generation/rhythm/rhythm_realizer.cpp \
	../src/generation/rhythm/rhythm_realizer_evolution.cpp \
	../src/generation/rhythm/reference_vocabulary.cpp \
	../src/generation/rhythm/reference_phrase_vocabulary.cpp \
	../src/generation/rhythm/bar_evolution.cpp \
	../src/generation/materialization/pattern_materializer.cpp \
	../src/generation/roles/semantic_pattern_projector.cpp \
	../src/generation/roles/bass_rhythm.cpp \
	../src/generation/roles/bass_pitch_behavior.cpp \
	../src/generation/roles/chord_rhythm.cpp \
	../src/generation/roles/chord_progression.cpp \
	../src/generation/roles/melodic_motif.cpp \
	../src/generation/roles/melodic_pitch_intent.cpp \
	../src/generation/tonal/tonal_projector.cpp \
	../src/generation/tonal/tonal_materializer.cpp \
	../src/generation/harmony/harmonic_source.cpp \
	../src/generation/harmony/song_harmonic_state.cpp \
	../src/generation/harmony/harmonic_source_codec.cpp \
	../src/generation/harmony/harmonic_fingerprint.cpp \
	../src/generation/harmony/song_variant_genome.cpp \
	../src/generation/harmony/genre_harmonic_policy.cpp \
	../src/generation/harmony/harmonic_relation.cpp \
	../src/generation/harmony/pitch_set.cpp \
	../src/generation/harmony/corpus_prior.cpp \
	../src/generation/harmony/harmonic_candidate.cpp \
	../src/generation/harmony/harmonic_route.cpp \
	../src/generation/harmony/phrase_graph_route_builder.cpp \
	../src/generation/phrase/phrase_evolution.cpp \
	../src/generation/migration/tonal_pattern_adapter.cpp \
	../src/generation/migration/strong_rhythm_migration.cpp \
	../src/generation/migration/strong_rhythm_live_bridge.cpp \
	../src/generation/migration/phrase_execution.cpp \
	../src/input/performance_keyboard.cpp \
	../src/input/internal_synth_output.cpp \
	../src/midi/midi_companion_settings.cpp \
	../src/midi/smf_export_writer.cpp \
	../src/midi/smf_stream.cpp \
	../src/midi/midi_song_export.cpp \
	../src/midi/midi_song_export_file.cpp \
	../src/ui/miniacid_display.cpp \
	../src/ui/global_midi_sync_overlay.cpp \
	../src/ui/cassette_skin.cpp \
	../src/ui/led_manager.cpp \
	../src/ui/ui_core.cpp \
	../src/ui/ui_common.cpp \
	../src/ui/ui_themes.cpp \
	../src/ui/layout_manager.cpp \
	../src/ui/ui_widgets.cpp \
	../src/ui/ui_clipboard.cpp \
	../src/ui/midi_file_manager.cpp \
	../src/platform/cardputer_ui_session.cpp \
	../src/platform/cardputer_material_publication_session.cpp \
	../src/platform/gp_breadcrumb.cpp \
	../src/platform/cardputer_usb_role_runtime.cpp \
	../src/platform/cardputer_usb_host_midi.cpp \
	../src/platform/cardputer_midi_song_export.cpp \
	../src/ui/pages/help_page.cpp \
	../src/ui/pages/help_dialog.cpp \
	../src/ui/pages/tb303_params_page.cpp \
	../src/ui/pages/synth_midi_page.cpp \
	../src/ui/pages/waveform_page.cpp \
	../src/ui/pages/voice_page.cpp \
	../src/ui/pages/color_test_page.cpp \
	../src/ui/pages/pattern_edit_page.cpp \
	../src/ui/pages/synth_sequencer_page.cpp \
	../src/ui/pages/drum_sequencer_page.cpp \
	../src/ui/pages/drum_automation_page.cpp \
	../src/ui/pages/song_page.cpp \
	../src/ui/pages/phrase_page.cpp \
	../src/ui/pages/project_page.cpp \
	../src/ui/pages/genre_page.cpp \
	../src/ui/pages/perform_page.cpp \
	../src/ui/pages/smf_player_page.cpp \
	../src/ui/pages/smf_player_page_structural.cpp \
	../src/ui/pages/sequencer_hub_page.cpp \
	../src/ui/pages/sequencer_hub_page_midi.cpp \
	../src/ui/pages/feel_page.cpp \
	../src/ui/pages/sampler_page.cpp \
	../src/ui/pages/tape_page.cpp \
	../src/ui/components/pattern_selection_bar.cpp \
	../src/ui/components/bank_selection_bar.cpp \
	../src/ui/components/label_option.cpp \
	../src/ui/components/drum_sequencer_grid.cpp \
	../src/audio/desktop_audio_recorder.cpp \
	../src/audio/wasm_audio_recorder.cpp \
	../src/audio/pattern_paging.cpp \
	../src/audio/pattern_project_cleanup.cpp \
	../src/audio/midi_importer.cpp \
	../src/sampler/sample_loader.cpp \
	../src/sampler/ram_sample_store.cpp \
	../src/sampler/sample_index.cpp \
	../src/sampler/sampler_voice.cpp \
	../src/sampler/sampler_pool.cpp \
	../src/sampler/drum_sampler_track.cpp \
	../cardputer_display.cpp \
	../scenes.cpp \
	../src/dsp/felucca_analog_voice.cpp \
	../json_evented.cpp \
	sdl_main.cpp \
	sdl_display.cpp \
	scene_storage_sdl.cpp

E1_LIVE_BRIDGE_TARGET := e1_live_bridge_characterization
E1_LIVE_BRIDGE_SOURCES := $(filter-out sdl_main.cpp,$(SOURCES)) ../tests/test_e1_live_bridge_runtime.cpp

ROOT := $(abspath ..)
DOCKER ?= docker
EMCC_IMAGE ?= emscripten/emsdk
WASM_FLAGS := -I.. -std=c++17 -sUSE_SDL=2 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=262144 -sASSERTIONS=1 -sUSE_SDL_GFX=2 -sEXPORTED_RUNTIME_METHODS='[UTF8ToString,stringToUTF8,lengthBytesUTF8,HEAPU8]'

APP_BUNDLE := grooveputer.app
SDL2_DYLIB := /opt/homebrew/opt/sdl2/lib/libSDL2-2.0.0.dylib
SDL2_GFX_DYLIB := /opt/homebrew/opt/sdl2_gfx/lib/libSDL2_gfx-1.0.0.dylib

all: $(TARGET)

felucca_analog_c.o: ../src/dsp/felucca_analog_c.c
	$(CC) -std=c11 -O1 -I.. -c $< -o $@

$(TARGET): $(SOURCES) felucca_analog_c.o
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@

$(E1_LIVE_BRIDGE_TARGET): $(E1_LIVE_BRIDGE_SOURCES)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@

e1-live-bridge-characterization: $(E1_LIVE_BRIDGE_TARGET)
	./$(E1_LIVE_BRIDGE_TARGET)

wasm: $(SOURCES)
	mkdir -p $(ROOT)/web
	$(DOCKER) run --rm -v $(ROOT):/src -w /src/platform_sdl $(EMCC_IMAGE) emcc $(SOURCES) $(WASM_FLAGS) -o /src/web/grooveputer.html

bundle: $(TARGET)
	@echo "Creating app bundle..."
	mkdir -p $(APP_BUNDLE)/Contents/MacOS
	mkdir -p $(APP_BUNDLE)/Contents/Frameworks
	mkdir -p $(APP_BUNDLE)/Contents/Resources
	cp $(TARGET) $(APP_BUNDLE)/Contents/MacOS/
	cp $(SDL2_DYLIB) $(APP_BUNDLE)/Contents/Frameworks/
	cp $(SDL2_GFX_DYLIB) $(APP_BUNDLE)/Contents/Frameworks/
	install_name_tool -change $(SDL2_DYLIB) @executable_path/../Frameworks/libSDL2-2.0.0.dylib $(APP_BUNDLE)/Contents/MacOS/$(TARGET)
	install_name_tool -change $(SDL2_GFX_DYLIB) @executable_path/../Frameworks/libSDL2_gfx-1.0.0.dylib $(APP_BUNDLE)/Contents/MacOS/$(TARGET)
	install_name_tool -change $(SDL2_DYLIB) @executable_path/../Frameworks/libSDL2-2.0.0.dylib $(APP_BUNDLE)/Contents/Frameworks/libSDL2_gfx-1.0.0.dylib
	@echo "Code signing libraries and executable..."
	codesign --force --deep --sign - $(APP_BUNDLE)/Contents/Frameworks/libSDL2-2.0.0.dylib
	codesign --force --deep --sign - $(APP_BUNDLE)/Contents/Frameworks/libSDL2_gfx-1.0.0.dylib
	codesign --force --deep --sign - $(APP_BUNDLE)/Contents/MacOS/$(TARGET)
	codesign --force --deep --sign - $(APP_BUNDLE)
	@echo '<?xml version="1.0" encoding="UTF-8"?>' > $(APP_BUNDLE)/Contents/Info.plist
	@echo '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">' >> $(APP_BUNDLE)/Contents/Info.plist
	@echo '<plist version="1.0"><dict>' >> $(APP_BUNDLE)/Contents/Info.plist
	@echo '<key>CFBundleExecutable</key><string>$(TARGET)</string>' >> $(APP_BUNDLE)/Contents/Info.plist
	@echo '<key>CFBundleIdentifier</key><string>com.grooveputer.app</string>' >> $(APP_BUNDLE)/Contents/Info.plist
	@echo '<key>CFBundleName</key><string>GroovePuter</string>' >> $(APP_BUNDLE)/Contents/Info.plist
	@echo '<key>CFBundleVersion</key><string>1.0</string>' >> $(APP_BUNDLE)/Contents/Info.plist
	@echo '<key>CFBundlePackageType</key><string>APPL</string>' >> $(APP_BUNDLE)/Contents/Info.plist
	@echo '</dict></plist>' >> $(APP_BUNDLE)/Contents/Info.plist
	@echo "App bundle created at $(APP_BUNDLE)"
	@echo "You can now run: open $(APP_BUNDLE)"

clean:
	rm -f $(TARGET) $(E1_LIVE_BRIDGE_TARGET)
	rm -rf $(APP_BUNDLE)

.PHONY: all clean wasm bundle e1-live-bridge-characterization

TEMPO_SYNC_UI_TARGET := tempo_sync_ui_test
TEMPO_SYNC_UI_SOURCES := $(filter-out sdl_main.cpp,$(SOURCES)) ../tests/test_tempo_sync_ui.cpp
$(TEMPO_SYNC_UI_TARGET): $(TEMPO_SYNC_UI_SOURCES)
	$(CXX) $(CXXFLAGS) $(SDL_CFLAGS) $(SDL_GFX_CFLAGS) $^ $(SDL_LIBS) $(SDL_GFX_LIBS) -o $@

tempo-sync-ui-test: $(TEMPO_SYNC_UI_TARGET)
	./$(TEMPO_SYNC_UI_TARGET)
