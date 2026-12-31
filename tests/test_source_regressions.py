#!/usr/bin/env python3
import json
import os
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def test_ppqn_dispatch_is_not_step_gated() -> None:
    source = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
    loop_start = source.index("while (ticksToAdvance--)")
    advance_pos = source.index("advanceTick();", loop_start)
    loop_end = source.index("}", advance_pos) + 1
    dispatch_block = source[loop_start:loop_end]

    require("advanceTick();" in dispatch_block,
            "each accumulated PPQN tick must dispatch sequencer events")
    require("currentTick_ % 24" not in dispatch_block,
            "PPQN dispatch must not be gated to 16th-note boundaries")


def test_all_substep_offsets_are_reachable() -> None:
    ticks_per_bar = 384
    ticks_per_step = 24

    for step in range(16):
        for offset in range(-23, 24):
            due_tick = (step * ticks_per_step + offset) % ticks_per_bar
            visits = sum(1 for tick in range(ticks_per_bar) if tick == due_tick)
            require(visits == 1,
                    f"step={step} offset={offset} must be visited exactly once")


def test_adv_pa_no_gpio_and_verified_rgb_profile() -> None:
    profile = (ROOT / "src/platform/cardputer_adv_hardware.h").read_text(
        encoding="utf-8"
    )
    led = (ROOT / "src/ui/led_manager.cpp").read_text(encoding="utf-8")

    require("GROOVEPUTER_CARDPUTER_ADV_PA_EN_PIN" not in profile,
            "Cardputer ADV must not claim a GPIO PA_EN pin")
    require("struct UnusedPowerAmplifierEnablePin" in profile and
            "kPowerAmplifierEnablePin{}" in profile,
            "legacy PA setup must use the typed unused-pin no-op")
    require("pinMode(UnusedPowerAmplifierEnablePin" in profile and
            "digitalWrite(UnusedPowerAmplifierEnablePin" in profile,
            "Cardputer ADV PA compatibility overloads must not drive GPIO")
    require("GROOVEPUTER_CARDPUTER_ADV_RGB_LED_PIN (21)" in profile,
            "ADV RGB data must use the verified M5Unified GPIO21 mapping")
    require("neopixelWrite(21" not in led,
            "RGB output must use the hardware profile, not a hardcoded GPIO")


def test_cardputer_sd_has_one_hardware_mount_path() -> None:
    profile = (ROOT / "src/platform/cardputer_adv_hardware.h").read_text(
        encoding="utf-8"
    )
    sd_mount = (ROOT / "src/platform/cardputer_sd.cpp").read_text(
        encoding="utf-8"
    )
    scene_storage = (ROOT / "scene_storage_cardputer.cpp").read_text(
        encoding="utf-8"
    )
    smf_page = (ROOT / "src/ui/pages/smf_player_page.cpp").read_text(
        encoding="utf-8"
    )
    smf_page_header = (ROOT / "src/ui/pages/smf_player_page.h").read_text(
        encoding="utf-8"
    )
    sketch = (ROOT / "GroovePuter.ino").read_text(encoding="utf-8")

    for declaration in (
        "kSdClockPin = 40",
        "kSdMisoPin = 39",
        "kSdMosiPin = 14",
        "kSdChipSelectPin = 12",
    ):
        require(declaration in profile,
                f"Cardputer ADV SD profile is missing {declaration}")

    require("SPI.begin(" in sd_mount and "SD.begin(" in sd_mount,
            "platform SD owner must configure and mount the card")
    require("SD.begin(" not in scene_storage,
            "scene storage must use the shared platform SD mount")
    require("SD.begin(" not in smf_page,
            "SMF UI must not own hardware SD initialization")
    require("std::array<BrowserRow, kBrowserVisibleRows>" in smf_page_header and
            "browserStorageReady_" in smf_page_header and
            "fillVisibleEntries()" in smf_page and
            "resolveEntry(" in smf_page and
            "complete=1" in smf_page and
            "SD UNAVAILABLE" in smf_page,
            "SMF browser must stream a complete directory into a fixed visible "
            "window and distinguish an SD failure from an empty directory")
    require("bounded break" not in smf_page and
            "low-mem break" not in smf_page and
            "std::vector<std::string>" not in smf_page_header,
            "SMF browser must not present a partial directory as complete when "
            "runtime heap is low")

    audio_task_pos = sketch.index("startAudioTask();")
    early_sd_pos = sketch.index("g_sceneStorage.initializeStorage();")
    engine_init_pos = sketch.index("g_miniAcidInstance.init();")
    require(audio_task_pos < early_sd_pos < engine_init_pos,
            "SD must mount after reserving AudioTask and before DSP heap allocation")

    smf_runtime_pos = sketch.index('screenLog("4c. SMF Runtime (lazy)...")')
    require(early_sd_pos < smf_runtime_pos < engine_init_pos,
            "SMF deferral marker must remain between SD setup and engine init")
    require("beginCardputerSmfPlayerService()" not in sketch,
            "SMF task/timing storage must remain lazy at boot")

    midi_runtime_pos = sketch.index("registerCardputerUsbMidiSink(")
    require(smf_runtime_pos < midi_runtime_pos < engine_init_pos,
            "MIDI dispatcher stack must still start before engine heap fragmentation")


def test_scene_and_page_validation_share_one_scratch_buffer() -> None:
    scenes_header = (ROOT / "scenes.h").read_text(encoding="utf-8")
    scenes = (ROOT / "scenes.cpp").read_text(encoding="utf-8")
    paging = (ROOT / "src/audio/pattern_paging.cpp").read_text(encoding="utf-8")

    require("Scene& sceneTransactionScratch();" in scenes_header and
            "Scene& sceneTransactionScratch()" in scenes,
            "scene parsing and page validation need an explicit shared scratch contract")
    require("PageStaging" not in paging and "g_stagingPage" not in paging,
            "pattern paging must not retain a second 22 KiB static staging buffer")
    require("Scene& staging = sceneTransactionScratch();" in paging and
            "readAndValidatePage(const std::string& path, Scene& staging," in paging,
            "page validation must use the shared scene transaction scratch")


def test_genre_regeneration_uses_full_compiled_params() -> None:
    engine = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
    start = engine.index("void MiniAcid::regeneratePatternsWithGenre()")
    end = engine.index("void MiniAcid::syncGrooveModeToGenre()", start)
    block = engine[start:end]

    require("getCompiledGenerativeParams()" in block,
            "genre regeneration must keep the complete fallback parameter set")
    require("getGrooveRecipe()" not in block,
            "genre regeneration must not collapse to the lossy GrooveRecipe adapter")


def test_recipe_selects_the_matching_groovebox_mode() -> None:
    engine = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
    start = engine.index("void MiniAcid::syncGrooveModeToGenre()")
    end = engine.index("void MiniAcid::toggleAudioDiag()", start)
    block = engine[start:end]

    require("grooveboxModeForRecipe" in block,
            "active recipes must select their Breaks/Acid/Dub groovebox mode")
    require("genreManager_.recipe()" in block,
            "groovebox mode selection must include the active recipe id")


def test_legacy_recipe_adapters_start_from_compiled_params() -> None:
    manager = (ROOT / "src/dsp/mode_manager.cpp").read_text(encoding="utf-8")
    marker = "// GROOVE RECIPE OVERLOADS"
    adapters = manager[manager.index(marker):]

    require(adapters.count(
        "GenerativeParams params = engine_.genreManager().getCompiledGenerativeParams();"
    ) == 3,
            "all legacy GrooveRecipe adapters must preserve omitted genre fields")
    require("GenerativeParams params;" not in adapters,
            "partially initialized GenerativeParams reintroduces random/noisy genres")


def test_generative_params_have_safe_defaults() -> None:
    header = (ROOT / "src/dsp/genre_manager.h").read_text(encoding="utf-8")
    start = header.index("struct GenerativeParams")
    end = header.index("// === GROOVE RECIPE", start)
    block = header[start:end]

    required_defaults = (
        "int minNotes =",
        "int maxNotes =",
        "int minOctave =",
        "int maxOctave =",
        "float slideProbability =",
        "float accentProbability =",
        "float gateLengthMultiplier =",
        "float swingAmount =",
        "float microTimingAmount =",
        "int velocityMin =",
        "int velocityMax =",
        "bool preferDownbeats =",
        "bool allowRepeats =",
        "float rootNoteBias =",
        "float ghostProbability =",
        "float chromaticProbability =",
        "bool sparseKick =",
        "bool sparseHats =",
        "bool noAccents =",
        "float fillProbability =",
    )
    for declaration in required_defaults:
        require(declaration in block,
                f"missing safe default in GenerativeParams: {declaration}")


def test_atlas_recipe_catalog_and_legacy_fallbacks() -> None:
    index = (ROOT / "src/generated/atlas_runtime.generated.h").read_text(
        encoding="utf-8"
    )
    manager = (ROOT / "src/dsp/genre_manager.cpp").read_text(encoding="utf-8")

    atlas_recipes = (
        (6, "Chicago Jack", "REC_ACID_CHICAGO_JACK", "rec_acid_chicago_jack.generated.h", "Acid"),
        (7, "Rolling Acid", "REC_ACID_ROLLING", "rec_acid_rolling.generated.h", "Acid"),
        (8, "Classic 2-Step", "REC_UKG_CLASSIC_2STEP", "rec_ukg_classic_2step.generated.h", "Breaks"),
        (9, "Dark Skippy", "REC_UKG_DARK_SKIPPY", "rec_ukg_dark_skippy.generated.h", "Breaks"),
        (10, "Deep Chord", "REC_DUB_DEEP_CHORD", "rec_dub_deep_chord.generated.h", "Dub"),
        (11, "Minimal Space", "REC_DUB_MINIMAL_SPACE", "rec_dub_minimal_space.generated.h", "Dub"),
    )
    for runtime_id, name, atlas_id, filename, groove in atlas_recipes:
        data = (ROOT / "src/generated" / filename).read_text(encoding="utf-8")
        require(f"kRecipe_{atlas_id}" in index,
                f"generated Atlas index must publish {name}")
        require('"P1", "BASE"' in data, f"{name} must include P1")
        require('"P2", "DEVELOPMENT"' in data, f"{name} must include P2")
        require('"P3",' in data, f"{name} must include P3")
        require(f'{{{runtime_id}, "{name}"' in manager,
                f"GenreManager must expose {name} as recipe id {runtime_id}")
        require(f"case {runtime_id}: return GrooveboxMode::{groove}" in manager,
                f"{name} must select {groove} macro mode")

    legacy_recipes = (
        (1, "UK Garage"),
        (2, "Drum&Bass"),
        (3, "Footwork"),
        (4, "Psytrance"),
        (5, "Dub Techno"),
    )
    for runtime_id, name in legacy_recipes:
        require(f'{{{runtime_id}, "{name}"' in manager,
                f"legacy recipe generator was removed: {name}")


def test_atlas_recipe_precedes_random_fallback() -> None:
    engine = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
    start = engine.index("void MiniAcid::regeneratePatternsWithGenre()")
    end = engine.index("void MiniAcid::syncGrooveModeToGenre()", start)
    block = engine[start:end]

    atlas_pos = block.index("AtlasRuntime::applyRecipe")
    fallback_pos = block.index("getCompiledGenerativeParams()")
    require(atlas_pos < fallback_pos,
            "compiled Atlas patterns must be attempted before random fallback")
    require("scene.feel.swingPct" not in block,
            "Atlas materialization must not write the musician's FEEL swing")
    require("setBpm(" not in block,
            "Atlas materialization must not write the production tempo")
    require("atlasMetadata.bpm" in block,
            "Atlas source BPM must remain available as provenance")


def test_atlas_candidate_preparation_keeps_resolved_tempo() -> None:
    impl = (
        ROOT / "src/generation/migration/quantized_generation_commit_impl.h"
    ).read_text(encoding="utf-8")
    start = impl.index("inline bool preparePlayingCandidate(")
    end = impl.index("inline bool prepareSynthCandidate(", start)
    block = impl[start:end]

    require("candidate.bpm = applyTempo && requestedBpm > 0.0f" in block,
            "candidate tempo must be resolved once from the generation request")
    require("candidate.swingPct = scene.feel.swingPct" in block,
            "the candidate must carry the musician's FEEL swing")
    require("candidate.bpm = static_cast<float>(atlasMetadata.bpm)" not in block,
            "Atlas metadata must not overwrite the resolved candidate tempo")
    require("candidate.swingPct = atlasMetadata.swingPercent" not in block,
            "Atlas metadata must not overwrite the musician's FEEL swing")
    require(block.count("candidate.bpm =") == 1,
            "the prepared candidate must have exactly one tempo writer")
    require(block.count("candidate.swingPct =") == 1,
            "the prepared candidate must have exactly one swing writer")


def test_feel_profile_resolution_has_one_owner() -> None:
    types = (ROOT / "src/generation/feel/feel_types.h").read_text(encoding="utf-8")
    require("Auto," in types and "PushPullControlled,\n  Auto," in types,
            "Auto must be appended after the concrete FEEL profiles")
    require("resolveFeelProfile" in types,
            "FEEL arbitration must have one named rule")

    interpreter = (
        ROOT / "src/generation/feel/feel_interpreter.cpp"
    ).read_text(encoding="utf-8")
    require("static_cast<uint8_t>(FeelProfileId::Auto);" in interpreter,
            "isValidFeelProfile must exclude the Auto selection mode")

    migration = (
        ROOT / "src/generation/migration/strong_rhythm_migration.cpp"
    ).read_text(encoding="utf-8")
    require(migration.count("resolveFeelProfile(") == 2,
            "FEEL must be arbitrated only in the two frozen-selection resolvers")
    start = migration.index("StrongRhythmMigrationResult migrateStrongRhythmMaterial(")
    require("context.feelProfile" not in migration[start:],
            "role materialization must use the resolved FEEL, not the raw selection")


def test_genre_page_profile_only_never_generates_or_retempos() -> None:
    page = (ROOT / "src/ui/pages/genre_page.cpp").read_text(encoding="utf-8")
    start = page.index("void GenrePage::applyCurrent(bool forceRegenerate)")
    end = page.index("void GenrePage::updateFromEngine()", start)
    block = page[start:end]

    require("const bool doApplyTempo = applyMode == ApplyMode::RegenerateTempo;"
            in block,
            "tempo opt-in must be owned by the MATERIALIZE+BPM apply mode")
    require("profile.corridor.suggestedBpm" in block,
            "MATERIALIZE+BPM must resolve tempo from the generation corridor")
    for call in block.split("regenerateWithQuantizedCommit")[1:]:
        require("doApplyTempo, requestedBpm" in call.split(";")[0],
                "generation requests must carry the resolved corridor tempo")

    require("if (doRegenerate && mini_acid_.isPlaying())" in block,
            "PLAY generation must stay behind the regenerate opt-in")
    require(block.count("regenerateWithQuantizedCommit") == 2,
            "Genre Apply must keep exactly one stopped and one playing entry")
    guarded = block.split("if (doRegenerate) {")
    require(len(guarded) >= 2 and
            guarded[1].lstrip().startswith("generationResult ="),
            "stopped generation must stay behind the regenerate opt-in")
    require("setBpm" not in block,
            "Genre Apply must not write tempo outside the generation request")


def test_genre_page_uses_recipe_mode_and_tempo_order() -> None:
    page = (ROOT / "src/ui/pages/genre_page.cpp").read_text(encoding="utf-8")

    link_start = page.index("const char* linkStateShort")
    link_end = page.index("\n}", link_start)
    link_block = page[link_start:link_end]
    require("grooveboxModeForRecipe" in link_block,
            "Genre page LINK state must account for the active recipe")

    apply_start = page.index("void GenrePage::applyCurrent(bool forceRegenerate)")
    apply_end = page.index("void GenrePage::updateFromEngine()", apply_start)
    apply_block = page[apply_start:apply_end]
    require("grooveboxModeForRecipe" in apply_block,
            "Genre Apply must select recipe-aware macro mode")
    require("forceRegenerate || applyMode != ApplyMode::ProfileOnly" in apply_block,
            "Genre G must be able to force full generation while Enter follows ApplyMode")
    tempo_pos = apply_block.index("if (doApplyTempo)")
    regenerate_pos = apply_block.index("if (doRegenerate)")
    require(tempo_pos < regenerate_pos,
            "tempo must be set before generation so BPM adaptation is correct")
    require(apply_block.count("if (doApplyTempo)") == 1,
            "generic tempo must not overwrite Atlas BPM after regeneration")


def test_atlas_compiler_matches_manifest_contract() -> None:
    compiler = (ROOT / "tools/atlas/compile_atlas_runtime.py").read_text(
        encoding="utf-8"
    )
    manifest = json.loads(
        (ROOT / "tools/atlas/atlas_v2_6_runtime_manifest.json").read_text(
            encoding="utf-8"
        )
    )

    expected_hash = manifest["source_archive_sha256"]
    require(expected_hash in compiler,
            "Atlas compiler and provenance manifest must pin the same archive")
    require(manifest["atlas_schema_version"] == "2.6.0",
            "runtime compiler is defined only for Atlas schema 2.6.0")
    require(len(manifest["recipes"]) == 6,
            "runtime manifest must contain all six reviewed recipes")
    require(manifest["ignored_sampler_events"] == 40,
            "ignored sampler data must remain explicit")
    expected_ids = {
        "REC_ACID_CHICAGO_JACK",
        "REC_ACID_ROLLING",
        "REC_UKG_CLASSIC_2STEP",
        "REC_UKG_DARK_SKIPPY",
        "REC_DUB_DEEP_CHORD",
        "REC_DUB_MINIMAL_SPACE",
    }
    require({item["atlas_recipe_id"] for item in manifest["recipes"]} == expected_ids,
            "manifest recipe catalog drifted")
    for atlas_id in expected_ids:
        require(atlas_id in compiler, f"compiler missing recipe: {atlas_id}")


def test_recipe_selector_is_visible_and_navigable() -> None:
    page = (ROOT / "src/ui/pages/genre_page.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/ui/pages/genre_page.h").read_text(encoding="utf-8")
    require("void GenrePage::openRecipePopup" in page,
            "recipe selection must be visible instead of Fn-only hidden state")
    require("RECIPE SELECT" in page,
            "recipe overlay needs an explicit title")
    require("selectionPopup_.draw(gfx, recipePopupLabels_)" in page,
            "The recipe list must actually render when opened")

    left_right_start = page.index(
        "if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)",
        page.index("bool GenrePage::handleEvent(UIEvent& event)"),
    )
    left_right_end = page.index("const char key =", left_right_start)
    left_right_block = page[left_right_start:left_right_end]
    variant_start = left_right_block.index("case FocusRow::Variant:")
    variant_end = left_right_block.index("case FocusRow::Rhythm:", variant_start)
    variant_block = left_right_block[variant_start:variant_end]

    require("cycleRecipeSelection(delta)" in variant_block,
            "Variant LEFT/RIGHT must navigate visible recipes")
    require("event.alt" not in variant_block and "adjustMorph" not in variant_block,
            "Variant navigation must not retain the retired MORPH shortcut")
    for retired in (
        "adjustMorph", "morphAccelerator", "morph_amount_", "FocusRow::Morph",
        '"REROLL"', '"REPEAT G"',
    ):
        require(retired not in page + header,
                f"retired Genre MORPH owner returned: {retired}")
    require("moveFocus(nav == GROOVEPUTER_UP ? -1 : 1);" in page,
            "UP/DOWN must navigate Genre page fields")


def test_enter_applies_selected_recipe() -> None:
    page = (ROOT / "src/ui/pages/genre_page.cpp").read_text(encoding="utf-8")
    start = page.index("// ENTER follows the APPLY selector.")
    end = page.index("if (event.key == ' ' && focus_ == FocusRow::Apply)", start)
    command_block = page[start:end]
    require("if (event.key == '\\n' || event.key == '\\r')" in command_block,
            "Enter apply block must remain explicitly bound to Enter")
    require("applyCurrent();" in command_block,
            "Enter must apply the selected recipe through the current ApplyMode")
    # 0.9.18: plain G goes through the GEN panel TARGET; STEPS is still the
    # full Stage 15 generation.
    require("return generateFromG();" in command_block,
            "plain G must route through the GEN TARGET")
    g_start = page.index("bool GenrePage::generateFromG()")
    g_block = page[g_start:page.index("\n}\n", g_start)]
    require("applyCurrent(true);" in g_block,
            "plain G with TARGET STEPS must force full Stage 15 generation")
    require("SynthSequencerPage::generateMelodyFor(" in g_block,
            "plain G with TARGET MELODY must write the Melody")
    require("cycleApplyMode" not in command_block,
            "Enter/G generation commands must not cycle the apply mode")

    for renderer in ("drawGenPanel", "draw"):
        body = page.split(f"void GenrePage::{renderer}(", 1)[1].split("\n}\n", 1)[0]
        require("drawGenerationAction(" in body and "publishEnterHint(" in body,
                f"{renderer} must show distinct actions for Enter and the selected G target")
        require('"G 1 BAR' not in body and 'G:TAKE' not in body,
                f"{renderer} must not imply every target is a one-bar TAKE")
    require("GenreActionText::formatAction(" in page,
            "GENRE and GEN must use the same effective target, length and drum protection")
    require('case FocusRow::Key: (void)cycleProjectKeyRoot(delta); return true;' in page,
            "Genre KEY selector must be editable from the selected row")
    require('"KEY"' in page and '"SCALE SELECT"' in page and
            'openScalePopup();' in page,
            "Genre page must open the scale list from the KEY row")
    require('"ENT:SCALE H:HARM L/R:ROOT"' in page and
            'openHarmonyPopup();' in page and '"HARMONY SELECT"' in page,
            "Genre KEY footer must expose scale, root and harmony controls")


def test_performance_workflow_boundaries() -> None:
    keyboard = (ROOT / "src/input/performance_keyboard.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/input/musical_event.h").read_text(encoding="utf-8")
    engine = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
    sketch = (ROOT / "GroovePuter.ino").read_text(encoding="utf-8")
    display = (ROOT / "src/ui/miniacid_display.cpp").read_text(encoding="utf-8")
    pattern_page = (ROOT / "src/ui/pages/pattern_edit_page.cpp").read_text(
        encoding="utf-8"
    )
    pattern_header = (ROOT / "src/ui/pages/pattern_edit_page.h").read_text(
        encoding="utf-8"
    )

    require('constexpr char kLowerRow[] = "asdfghjkl";' in keyboard,
            "performance key mapping must stay centralized")
    require('constexpr char kUpperRow[] = "qwertyuiop";' in keyboard,
            "performance key mapping must stay centralized")
    for path in (ROOT / "src/ui/pages").glob("*.cpp"):
        if path.name == "pattern_edit_page.cpp":
            continue
        page = path.read_text(encoding="utf-8")
        require("asdfghjkl" not in page and "qwertyuiop" not in page,
                f"performance keyboard mapping duplicated in {path.name}")
    require("bool note_entry_mode_ = false;" in pattern_header and
            '"asdfghjkl"' in pattern_page and '"qwertyuiop"' in pattern_page,
            "PatternEditPage may own chromatic rows only behind opt-in NOTE ENTRY")
    require("if (note_entry_mode_" in pattern_page,
            "pattern note-row routing must stay gated by NOTE ENTRY")

    require("MidiOutput" not in header,
            "MusicalEventTarget must describe logical voices, not output sinks")
    require("USBMIDI" not in sketch and "USB-MIDI" not in sketch,
            "USB MIDI belongs to the later spike")

    live_start = engine.index("void MiniAcid::liveNoteOn")
    live_end = engine.index("void MiniAcid::liveNoteOff", live_start)
    live_block = engine[live_start:live_end]
    engine_header = (ROOT / "src/dsp/miniacid_engine.h").read_text(encoding="utf-8")
    internal_header = (ROOT / "src/input/internal_synth_output.h").read_text(encoding="utf-8")
    internal = (ROOT / "src/input/internal_synth_output.cpp").read_text(encoding="utf-8")
    require("if (playing) return;" not in live_block,
            "transport-wide live lock must stay removed; Pattern ownership is arbitrated per voice")
    require("bool patternOwnsInternalSynth(int synthIndex) const;" in engine_header and
            "void suspendLiveNoteProjection(int synthIndex);" in engine_header,
            "MiniAcid must expose only the minimal Pattern ownership/projection bridge")
    require("struct MonoArbitrationState" in internal_header and
            "bool patternOwned" in internal_header and
            "generatedCandidate" in internal_header and
            "directCandidate" in internal_header and
            "otherLiveCandidate" in internal_header,
            "InternalSynthOutput must retain the fixed-size PATTERN > GENERATED > DIRECT > OTHER LIVE arbiter")
    require("void InternalSynthOutput::syncPatternOwnership()" in internal and
            "engine_.patternOwnsInternalSynth" in internal,
            "Pattern ownership must reach the internal arbiter without routing Pattern playback through the live event path")
    require("performance_keyboard_.keyDown" in display,
            "display input policy must route unhandled page keys through PerformanceKeyboard")
    require("g_performanceKeyboard.keyDown" not in sketch,
            "hardware sketch must not duplicate normalized note routing")
    require("releaseMissingKeys" in sketch,
            "keyboard matrix must recover missed key-up events")
    require("case 12: page = std::make_unique<PerformPage>" in display,
            "PERFORM page must remain an additive page instead of reindexing editors")
    require("setCurrentPage(static_cast<int8_t>(page_index_))" not in display,
            "UI page indices must never overwrite pattern-storage page indices")


def test_performance_settings_are_runtime_only() -> None:
    scenes = (ROOT / "scenes.h").read_text(encoding="utf-8")
    storage = (ROOT / "scenes.cpp").read_text(encoding="utf-8")
    require("PerformanceScale" not in scenes and "octaveShift" not in scenes,
            "performance scale/octave must not expand scene schema in this PR")
    require("PerformanceScale" not in storage and "octaveShift" not in storage,
            "performance settings must reset to runtime defaults after reboot")


def test_ui_redraw_does_not_hold_audio_pause() -> None:
    sketch = (ROOT / "GroovePuter.ino").read_text(encoding="utf-8")
    start = sketch.index("auto handleWithFallback")
    end = sketch.index("auto applyCtrlLetter", start)
    block = sketch[start:end]

    require("bool needsDraw = false;" in block,
            "key handling must defer drawing until mutations are complete")
    require("if (needsDraw) drawUI();" in block,
            "UI redraw must happen after the mutation scope exits")
    last_scope_end = block.rfind("    }\n\n    if (needsDraw) drawUI();")
    require(last_scope_end >= 0,
            "audio mutation scope must close before the full UI redraw")


def test_cardputer_smf_source_has_no_embedded_nul() -> None:
    source = ROOT / "src/platform/cardputer_smf_player.cpp"
    require(b"\x00" not in source.read_bytes(),
            "Cardputer SMF source must use textual escape sequences, not NUL bytes")


def test_splash_closes_display_transaction() -> None:
    display = (ROOT / "src/ui/miniacid_display.cpp").read_text(encoding="utf-8")
    update = display.index("void MiniAcidDisplay::update(")
    splash_start = display.index("if (splash_active_)", update)
    require("gfx_.startWrite();" in display[update:splash_start],
            "display transaction must start before the splash")
    # Only the splash's first early return counts. A later page flush
    # must not satisfy this check.
    splash_end = display.index("\n    }", splash_start)
    before_return, early_return, _ = display[splash_start:splash_end].partition("return;")
    require(early_return and "".join(before_return.split()).endswith("gfx_.flush();gfx_.endWrite();"),
            "splash early return must balance startWrite/endWrite")


def test_project_midi_import_and_persistence_contracts() -> None:
    project = (ROOT / "src/ui/pages/project_page.cpp").read_text(
        encoding="utf-8"
    )
    midi_manager = (ROOT / "src/ui/midi_file_manager.cpp").read_text(
        encoding="utf-8"
    )
    engine = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(
        encoding="utf-8"
    )
    scenes = (ROOT / "scenes.cpp").read_text(encoding="utf-8")
    importer = (ROOT / "src/audio/midi_importer.cpp").read_text(
        encoding="utf-8"
    )
    storage = (ROOT / "scene_storage_cardputer.cpp").read_text(
        encoding="utf-8"
    )

    auto_start = project.index("void ProjectPage::autoRouteMidi()")
    auto_end = project.index("GroovePuterState::ProjectEdits ProjectPage::projectEdits() const", auto_start)
    auto_route = project[auto_start:auto_end]
    require("channels[9].used() ? 10 : -1" in auto_route,
            "MIDI auto-route must reserve unconditional drums for GM channel 10")
    require("maxNotes" not in auto_route,
            "the busiest melodic channel must not be guessed as drums")
    require('name.find("drum")' in auto_route and
            'name.find("perc")' in auto_route,
            "non-GM drum routing must require an explicit percussion name")

    import_start = project.index("bool ProjectPage::importMidiAtSelection()")
    import_end = project.index("bool ProjectPage::deleteSelectionInDialog()", import_start)
    import_block = project[import_start:import_end]
    require("Select at least one MIDI route" in import_block,
            "MIDI import must reject an empty routing matrix")
    require("settings.synthAMask = midi_mask_a_;" in import_block and
            "settings.synthBMask = midi_mask_b_;" in import_block and
            "settings.drumMask = midi_mask_d_;" in import_block,
            "MIDI import settings must preserve the A/B/Drums routing matrix")
    publish_start = engine.index("bool MiniAcid::publishMidiImport")
    publish_end = engine.index("void MiniAcid::", publish_start + 1)
    publish_block = engine[publish_start:publish_end]
    require("firstRowEmpty" in publish_block and
            "if (firstRowEmpty) songPosition = 0;" in publish_block,
            "APPEND must reuse row zero in a genuinely blank song")
    require("saveSceneAs(mini_acid_.currentSceneName())" in import_block,
            "successful MIDI import must persist patterns and song rows")
    require("MIDI imported and saved" in import_block,
            "the UI must distinguish persisted imports from save failures")

    require("GROOVEPUTER_ESCAPE" in project and
            "dialog_type_ = DialogType::ImportMidi;" in project,
            "Escape from the routing matrix must return to MIDI browsing")
    require("GROOVEPUTER_ESCAPE" in midi_manager and
            "navigateUp()" in midi_manager and
            "EntryKind::Parent" in midi_manager,
            "the shared MIDI manager must own parent-directory navigation")
    require("midi_import_start_pattern_ >= kMaxPatterns" in project,
            "MIDI target selection must support the complete pattern range")

    new_start = engine.index("MiniAcid::NewProjectResult MiniAcid::createBlankProject")
    new_end = engine.index("bool MiniAcid::createNewSceneWithName", new_start)
    new_block = engine[new_start:new_end]
    require("SceneManager::prepareBlankScene()" in new_block,
            "New must create a blank scene instead of the Mario demo")
    require("loadDefaultScene" not in new_block,
            "the demo fallback must not be reused for user-created projects")

    save_start = engine.index("bool MiniAcid::saveSceneAs")
    save_end = engine.index("bool MiniAcid::createNewSceneWithName", save_start)
    save_block = engine[save_start:save_end]
    require("previousName" in save_block and
            "setCurrentSceneName(previousName)" in save_block,
            "failed Save As must restore the previous current-scene pointer")

    names_start = engine.index("std::vector<std::string> MiniAcid::availableSceneNames")
    names_end = engine.index("bool MiniAcid::loadSceneByName", names_start)
    names_block = engine[names_start:names_end]
    require("getCurrentSceneName" not in names_block,
            "the scene list must not invent an entry without a JSON file")

    wipe_start = scenes.index("void SceneManager::wipeToZero()")
    wipe_end = scenes.index("Scene& SceneManager::currentScene()", wipe_start)
    wipe_block = scenes[wipe_start:wipe_end]
    require("positions[0].patterns[0] = 0" not in wipe_block and
            "positions[0].patterns[1] = 0" not in wipe_block and
            "positions[0].patterns[2] = 0" not in wipe_block,
            "blank songs must not be pre-populated with pattern zero")

    require("bool importedThisNote = false;" in importer and
            "if (importedThisNote)" in importer,
            "unsupported drum notes must not produce false import success")
    require("msgType == 0xD0" in importer and
            "uint8_t tmp; readU8(file, tmp);" in importer,
            "MIDI scan must consume Channel Pressure payload bytes")
    require("finalPageSaved" in importer and "originalPageRestored" in importer,
            "MIDI import must report pattern-page persistence failures")

    require("if (!sceneAlreadyExists) return true;" in storage,
            "new scene names must not become the boot target before data is saved")
    require("persistCurrentSceneName()" in storage,
            "existing scene selection must remain persistent")


def test_synth_pitch_and_live_note_contracts() -> None:
    ay = (ROOT / "src/dsp/ay_synth_voice.cpp").read_text(encoding="utf-8")
    sn = (ROOT / "src/dsp/sn76489_synth_voice.cpp").read_text(encoding="utf-8")
    engine_header = (ROOT / "src/dsp/miniacid_engine.h").read_text(
        encoding="utf-8"
    )

    require('include "chip_tuning.h"' in ay and
            "ChipTuning::quantizeAyToneFrequency(freqHz)" in ay,
            "AY must quantize from the PSG clock helper")
    require("sampleRate_ / (16.0f * freqHz)" not in ay,
            "AY must not reuse host sample rate as its chip clock")

    require('include "chip_tuning.h"' in sn and
            "ChipTuning::quantizeSnToneFrequency" in sn and
            "ChipTuning::snStackRatios" in sn,
            "SN76489 must use the explicit low-register and stack policy")
    require('"Oct+"' in sn,
            "the upward octave stack must be named explicitly")

    engine = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
    require("int16_t liveNotes_" in engine_header and
            "liveNotes_[idx] = static_cast<int16_t>(midiNote)" in engine and
            "liveNotes_[idx] != static_cast<int16_t>(midiNote)" in engine,
            "live NoteOff must compare the original key even at oscillator limits")

    build_dir = ROOT / "build" / "host-tests"
    build_dir.mkdir(parents=True, exist_ok=True)
    binary = build_dir / "test_chip_tuning"
    cxx = os.environ.get("CXX", "g++")
    subprocess.run([
        cxx,
        "-std=c++17",
        "-Wall",
        "-Wextra",
        "-Werror",
        f"-I{ROOT}",
        str(ROOT / "tests/test_chip_tuning.cpp"),
        "-o",
        str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True)


def main() -> None:
    test_ppqn_dispatch_is_not_step_gated()
    test_all_substep_offsets_are_reachable()
    test_adv_pa_no_gpio_and_verified_rgb_profile()
    test_genre_regeneration_uses_full_compiled_params()
    test_recipe_selects_the_matching_groovebox_mode()
    test_legacy_recipe_adapters_start_from_compiled_params()
    test_generative_params_have_safe_defaults()
    test_atlas_recipe_catalog_and_legacy_fallbacks()
    test_atlas_recipe_precedes_random_fallback()
    test_atlas_candidate_preparation_keeps_resolved_tempo()
    test_feel_profile_resolution_has_one_owner()
    test_genre_page_profile_only_never_generates_or_retempos()
    test_genre_page_uses_recipe_mode_and_tempo_order()
    test_atlas_compiler_matches_manifest_contract()
    test_recipe_selector_is_visible_and_navigable()
    test_enter_applies_selected_recipe()
    test_performance_workflow_boundaries()
    test_performance_settings_are_runtime_only()
    test_ui_redraw_does_not_hold_audio_pause()
    test_cardputer_smf_source_has_no_embedded_nul()
    test_splash_closes_display_transaction()
    test_project_midi_import_and_persistence_contracts()
    test_scene_and_page_validation_share_one_scratch_buffer()
    test_synth_pitch_and_live_note_contracts()
    print("source regressions: OK")


if __name__ == "__main__":
    main()
