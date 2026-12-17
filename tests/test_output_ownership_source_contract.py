#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def test_pattern_drums_split_local_and_midi() -> None:
    text = (ROOT / "src/dsp/pattern_drum_event_tap.h").read_text(encoding="utf-8")
    start = text.index("void triggerPattern")
    end = text.index("void triggerKick", start)
    block = text[start:end]
    local = block.index("GroovePuterOutput::allowsInternal")
    trigger = block.index("triggerLocal")
    publish = block.index("publishPatternDrumTrigger")
    require(local < trigger < publish,
            "Pattern Drums must gate local trigger independently before MIDI publication")
    require("Track::Drums" in block and "SourceClass::Pattern" in block,
            "Pattern Drums must use the canonical Drum owner")


def test_sampler_is_internal_source_layer_not_output_owner() -> None:
    text = (ROOT / "src/sampler/drum_sampler_track.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/sampler/drum_sampler_track.h").read_text(encoding="utf-8")
    start = text.index("void DrumSamplerTrack::triggerPad")
    end = text.index("void DrumSamplerTrack::stopPad", start)
    block = text[start:end]
    owner = block.index("GroovePuterOutput::allowsInternal")
    pool = block.index("pool_.trigger")
    require(owner < pool,
            "Sampler local ownership must be decided before starting a sample voice")
    require("Track::Drums" in block,
            "Sampler must inherit Drums output ownership")
    require("setEnabled" not in block and "preload" not in block,
            "OutputMode must not mutate sampler source enable or load state")
    require("void stopAll() { pool_.stopAll(); }" in header,
            "transition cleanup must stop voices without clearing assignments")

    process_start = text.index("void DrumSamplerTrack::process")
    process_block = text[process_start:]
    require("GroovePuterOutput" not in process_block,
            "Sampler process path must not read OutputMode per frame")


def test_perform_drums_reuse_existing_local_owner() -> None:
    cpp = (ROOT / "src/input/internal_synth_output.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/input/internal_synth_output.h").read_text(encoding="utf-8")

    start = cpp.index("if (event.target == MusicalEventTarget::Drums)")
    end = cpp.index(
        "if (event.source == MusicalEventSource::PerformanceKeyboardPoly)",
        start,
    )
    block = cpp[start:end]
    require("allowsInternalNoteOn(event)" in block,
            "PERFORM Drums NoteOn must use canonical output ownership")
    require("triggerRegisteredLocalDrumVoice" in block,
            "PERFORM Drums must reuse the existing local drum engine")
    require("samplerTrack->triggerPad" in block,
            "PERFORM Drums must preserve the optional internal sampler source layer")
    require("samplerTrack->setEnabled" not in block and "preload" not in block,
            "PERFORM output switching must not unload or reconfigure sampler assets")
    require("liveDrumPadMask_" in header,
            "PERFORM Drum sampler cleanup must be bounded to lanes owned by this sink")
    require("samplerTrack->pad(lane).loop" in block and
            "samplerTrack->stopPad(lane)" in block,
            "looping sample key-up must release only its owned pad")
    require("case MusicalEventType::AllNotesOff" in block,
            "PERFORM Drums must retain explicit sampler panic cleanup")


def test_transition_cleanup_reuses_existing_dispatcher() -> None:
    control = (ROOT / "src/midi/midi_control_event_queue.h").read_text(encoding="utf-8")
    scheduled = (ROOT / "src/midi/scheduled_musical_event_queue.h").read_text(encoding="utf-8")
    runtime = (ROOT / "src/output/output_mode_runtime.h").read_text(encoding="utf-8")

    for name, text in (("control", control), ("scheduled", scheduled)):
        require("packedOutputDisableEpochs" in text and
                "midiDisableEpoch" in text,
                f"{name} queue must observe canonical MIDI-disable epochs")
        require("allowsMidiNoteOn" in text and "continue;" in text,
                f"{name} queue must discard stale pre-switch NoteOn at pop time")
        require("takePendingAllNotesOffMask" in text,
                f"{name} queue must reuse existing scoped panic handoff")

    require("liveNoteOff" in runtime,
            "removing Synth local ownership must release an active PERFORM note")
    require("samplerTrack->stopAll" in runtime,
            "removing Drum local ownership must terminate sampler loops")
    require("setMode(track, nextMode)" in runtime,
            "runtime cleanup must publish through the single canonical owner")
    forbidden_calls = (
        "UsbMidiOutput",
        "TinyUSB",
        "SD.",
        "SD::",
        "preload(",
        "loadWav",
        "malloc(",
        "calloc(",
        "realloc(",
        "make_unique",
        "make_shared",
    )
    require(all(token not in runtime for token in forbidden_calls),
            "output transition helper must stay allocation/IO/USB free")


def test_scene_persistence_is_transactional_and_composed() -> None:
    sampler = (ROOT / "src/sampler/sample_scene_persistence.h").read_text(encoding="utf-8")
    sdl = (ROOT / "platform_sdl/scene_storage_sdl.cpp").read_text(encoding="utf-8")
    persistence = (ROOT / "src/output/output_scene_persistence.h").read_text(encoding="utf-8")

    require("OutputSceneWriteState outputFilter_" in sampler,
            "Cardputer sampler Scene writer must compose OutputMode into the existing stream")
    require("OutputSceneReadState outputState_" in sampler,
            "Cardputer sampler Scene reader must capture OutputMode in the existing stream")
    failed_start = sampler.index("bool failed()")
    failed_end = sampler.index("bool eof() const", failed_start)
    failed_block = sampler[failed_start:failed_end]
    require("outputState_.commit()" in failed_block,
            "Cardputer OutputMode must commit only after SceneManager completed the filtered read")
    require("bool validateRead()" in sampler and "outputState_.failed()" in sampler,
            "Cardputer read filter must validate without publishing before external pointer commit")
    require("outputState_.commit()" not in sampler[:failed_start],
            "Cardputer output state must not mutate runtime during parsing")

    require("manager.loadScene(serialized, true," in sdl,
            "SDL must pass OutputMode commit as the validated prepublication acknowledgement")
    main_load = sdl.index("bool SceneStorageSdl::readScene(SceneManager& manager,")
    main_end = sdl.index("bool SceneStorageSdl::writeScene(const std::string& data)", main_load)
    main_block = sdl[main_load:main_end]
    require(main_block.index("manager.loadScene(serialized, true,") <
            main_block.index("finishSceneRead(outputModes, publishSelection)"),
            "SDL main Scene must commit OutputMode only after successful manager load")
    sdl_header = (ROOT / "platform_sdl/scene_storage_sdl.h").read_text(encoding="utf-8")
    require(sdl_header.index("persistCurrentSceneName()") <
            sdl_header.index("return readState.commit();"),
            "SDL must publish boot pointer after validation and before runtime publication")
    auto_load = sdl.index("bool SceneStorageSdl::readSceneAuto(SceneManager& manager,")
    auto_end = sdl.index("bool SceneStorageSdl::hasSceneAuto()", auto_load)
    auto_block = sdl[auto_load:auto_end]
    require(auto_block.index("manager.loadScene(serialized, true,") <
            auto_block.index("finishSceneRead(outputModes, publishSelection)"),
            "SDL autosave must commit OutputMode only after successful manager load")

    require("\"out\"" in persistence and "values[3]" in persistence,
            "Output persistence must remain a bounded three-track extension")
    require("present ? values[i] : 0u" in persistence,
            "missing output field must restore hidden legacy compatibility")


def test_alt_o_ui_uses_existing_audio_guards_and_dirty_state() -> None:
    synth = (ROOT / "src/ui/pages/synth_sequencer_page.cpp").read_text(encoding="utf-8")
    drum = (ROOT / "src/ui/pages/drum_sequencer_page.cpp").read_text(encoding="utf-8")

    require("event.alt" in synth and "GROOVEPUTER_O" in synth,
            "Synth pages must expose Alt+O")
    require("Mode::Layer" in synth and "hasExplicitMode(track)" in synth,
            "first Synth Alt+O on legacy state must canonicalize to LAYER")
    require("audio_guard_(apply)" in synth and
            "applyModeWithLocalCleanup" in synth,
            "Synth Alt+O must use the existing AudioGuard and lifecycle helper")
    require("markSceneMutated" in synth,
            "Synth output changes must mark the project dirty")
    require("SYNTH %c OUT:%s" in synth,
            "Synth output change must give an explicit toast")

    output_key = drum.index("if (isDrumOutputCycleKey(ui_event))")
    active_tab_gate = drum.index("if (activePageIndex() != 0")
    require(output_key < active_tab_gate,
            "Drums Alt+O must work from GRID/FEEL/AUTO/SAMPLES, not only main grid")
    require("Mode::Layer" in drum and "hasExplicitMode(track)" in drum,
            "first Drums Alt+O on legacy state must canonicalize to LAYER")
    require("withAudioGuard" in drum[output_key:active_tab_gate] and
            "applyModeWithLocalCleanup" in drum[output_key:active_tab_gate],
            "Drums Alt+O must use the existing AudioGuard and lifecycle helper")
    require("markSceneMutated" in drum[output_key:active_tab_gate],
            "Drums output changes must mark the project dirty")
    require("DRUMS OUT:%s" in drum,
            "Drums output change must give an explicit toast")


def test_status_chrome_exposes_compact_track_output() -> None:
    chrome = (ROOT / "src/ui/ui_status_chrome.h").read_text(encoding="utf-8")

    require('"src/output/output_ownership.h"' in chrome,
            "status chrome must read the canonical OutputOwnership owner")
    for token in ('"SND"', '"MIDI"', '"BOTH"'):
        require(token in chrome,
                f"status chrome must expose compact output token {token}")
    require('"[-]"' not in chrome and '"[I]"' not in chrome,
            "status chrome speaks words, not bracket codes")
    require("UiStatusContext::SynthA" in chrome and
            "Track::SynthA" in chrome and
            "UiStatusContext::SynthB" in chrome and
            "Track::SynthB" in chrome and
            "UiStatusContext::Drums" in chrome and
            "Track::Drums" in chrome,
            "status chrome must map Synth A/B and Drums to their canonical owners")
    require("hasExplicitMode(track)" in chrome and "UiStatusOutput::Legacy" in chrome,
            "legacy Scenes keep their own state without a fourth mode")
    require("sceneRevisionSnapshot" in chrome and "UiStatusDirtyStamp" in chrome,
            "cached status chrome must refresh on every output Scene mutation")
    require("uiStatusCanonicalTrackOutput(status)" in chrome,
            "formatted status line must use the canonical track output")


def test_sampler_layer_label_remains_source_layer() -> None:
    sampler = (ROOT / "src/ui/pages/sampler_page.cpp").read_text(encoding="utf-8")
    require("LAYER" in sampler and "samplerTrack" in sampler,
            "existing sampler LAYER control must remain present as sampler source state")
    require("OutputMode" not in sampler and "Alt+O" not in sampler,
            "SamplerPage LAYER must not be silently redefined as MIDI output ownership")


def test_no_new_routing_framework() -> None:
    files = [
        ROOT / "src/dsp/pattern_drum_event_tap.h",
        ROOT / "src/sampler/drum_sampler_track.cpp",
        ROOT / "src/input/internal_synth_output.cpp",
        ROOT / "src/output/output_mode_runtime.h",
    ]
    combined = "\n".join(path.read_text(encoding="utf-8") for path in files)
    require("new MusicalEventQueue" not in combined,
            "0.9.6 must not allocate a second MIDI queue")
    require("UsbMidiOutput" not in combined and "TinyUSB" not in combined,
            "local output ownership must stay independent from physical USB routing")


def test_audio_task_honours_the_audition_transport_hold() -> None:
    sketch = (ROOT / "GroovePuter.ino").read_text(encoding="utf-8")
    call = sketch.index("beginMidiRenderBlock(")
    block = sketch[call:sketch.index(");", call)]
    require("GroovePuterMidi::publishesOutboundTransport(" in block and
            "transportClockSourcePublishesOutboundClock(clockSource)" in block,
            "the audio task must pass the clock-source rule through publishesOutboundTransport")
    runtime = (ROOT / "src/midi/transport_clock_runtime.h").read_text(encoding="utf-8")
    require("outboundTransportSuppressed" in runtime and "publishesOutboundTransport" in runtime,
            "the transport runtime owns the audition hold")
    owner = (ROOT / "src/output/output_ownership.h").read_text(encoding="utf-8")
    require("auditionExternalOnly" in owner, "the output owner has the internal-only override")


if __name__ == "__main__":
    test_pattern_drums_split_local_and_midi()
    test_sampler_is_internal_source_layer_not_output_owner()
    test_perform_drums_reuse_existing_local_owner()
    test_transition_cleanup_reuses_existing_dispatcher()
    test_scene_persistence_is_transactional_and_composed()
    test_alt_o_ui_uses_existing_audio_guards_and_dirty_state()
    test_status_chrome_exposes_compact_track_output()
    test_sampler_layer_label_remains_source_layer()
    test_no_new_routing_framework()
    test_audio_task_honours_the_audition_transport_hold()
    print("Output ownership source contract: PASS")
