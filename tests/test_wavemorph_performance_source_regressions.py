#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def block(text: str, start: str, end: str) -> str:
    begin = text.index(start)
    finish = text.index(end, begin)
    return text[begin:finish]


def test_wavemorph_is_bounded_and_sample_loop_is_lightweight() -> None:
    header = (ROOT / "src/dsp/wave_morph_synth_voice.h").read_text(encoding="utf-8")
    source = (ROOT / "src/dsp/wave_morph_synth_voice.cpp").read_text(encoding="utf-8")
    process = block(source, "float WaveMorphSynthVoice::process()", "void WaveMorphSynthVoice::setParameterNormalized")

    require("kTableSize = 128" in header and "kTableCount = 8" in header,
            "WaveMorph must retain the fixed 8x128 wavetable budget")
    require("std::vector" not in header and "new " not in source and "malloc" not in source,
            "WaveMorph must remain allocation-free")
    for expensive in ("std::sin", "sinf(", "std::exp", "expf(", "std::pow", "powf("):
        require(expensive not in process,
                f"WaveMorph process() must not call {expensive}")
    require("std::clamp(dcBlocked, -1.0f, 1.0f)" in process,
            "WaveMorph output must remain explicitly bounded")
    require("updateEnvelopeCoefficients" in source and
            "if (index == 5) updateEnvelopeCoefficients();" in source,
            "decay coefficients must update outside the sample loop")


def test_engine_catalog_and_legacy_slot_are_stable() -> None:
    header = (ROOT / "src/dsp/swappable_synth_voice.h").read_text(encoding="utf-8")
    source = (ROOT / "src/dsp/swappable_synth_voice.cpp").read_text(encoding="utf-8")
    engine = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
    makefile = (ROOT / "platform_sdl/Makefile").read_text(encoding="utf-8")

    require("OPL2      = 3" in header and "SH101     = 4" in header and
            "SN76489   = 5" in header and "WAVEMORPH = 6" in header,
            "persisted synth enum values must not be renumbered")
    require("case SynthEngineType::WAVEMORPH" in source and
            "std::make_unique<WaveMorphSynthVoice>" in source,
            "the swappable voice must instantiate WaveMorph")
    require("case SynthEngineType::OPL2" in source and
            "return SynthEngineType::TB303" in source,
            "legacy OPL2 state must continue to normalize to TB303")
    require('return {"TB303", "SID", "AY", "SH101", "SN76489", "WAVEMORPH"};' in engine,
            "MiniAcid must expose the complete safe synth catalog")
    require('targetName = "WAVEMORPH";' in engine and
            "SynthEngineType::WAVEMORPH" in engine,
            "MiniAcid must route WaveMorph selection to its enum slot")
    require("wave_morph_synth_voice.cpp" in makefile,
            "SDL build must link WaveMorph")
    require(not (ROOT / "src/dsp/opl2_synth_voice.cpp").exists() and
            not (ROOT / "src/dsp/opl2_synth_voice.h").exists(),
            "the removed OPL2 implementation must not return")


def test_performance_tools_use_fixed_control_rate_state() -> None:
    keyboard_header = (ROOT / "src/input/performance_keyboard.h").read_text(encoding="utf-8")
    keyboard_source = (ROOT / "src/input/performance_keyboard.cpp").read_text(encoding="utf-8")
    page_header = (ROOT / "src/ui/pages/perform_page.h").read_text(encoding="utf-8")
    page = (ROOT / "src/ui/pages/perform_page.cpp").read_text(encoding="utf-8")
    usb_header = (ROOT / "src/midi/usb_midi_output.h").read_text(encoding="utf-8")
    usb_source = (ROOT / "src/midi/usb_midi_output.cpp").read_text(encoding="utf-8")
    usb_test = (ROOT / "tests/test_usb_midi_output.cpp").read_text(encoding="utf-8")

    require("ScheduledEvent scheduled_[kMaxScheduledEvents]" in keyboard_header and
            "uint8_t generatedNotes_[kMaxGeneratedNotes]" in keyboard_header,
            "performance scheduling must use fixed-size storage")
    require("std::vector" not in keyboard_header and "std::vector" not in keyboard_source,
            "performance scheduling must not allocate")
    require("MusicalEventSource::Arpeggiator" in keyboard_source and
            "router_.route" in keyboard_source,
            "generated notes must use the existing musical event router")
    require("serviceHardwareClock();" in keyboard_source and
            "setTransportPlaying" in keyboard_source,
            "the existing main-loop heartbeat must service generated events")
    require("target_ == MusicalEventTarget::Drums" in keyboard_source,
            "native drum routing must remain outside melodic transforms")

    require("bool toolsLayerVisible_{false};" in page_header and
            "selectedContext_" in page_header and "selectedRow_" in page_header,
            "PERFORM must keep only bounded local navigation state")
    require("event.key == '\\t' || event.scancode == GROOVEPUTER_TAB" in page,
            "plain Tab must open the local Performance Instrument layer")
    require("HeldPerformanceSnapshot" not in page and
            "captureHeldPerformanceKeys" not in page and
            "restoreHeldPerformanceKeys" not in page and
            "keyboard_.keyDown(" not in page,
            "UI changes must never synthetically recreate physical held-key ownership")
    # TO MELODY is a separate, explicit control-side export. It uses one
    # temporary nothrow buffer and refuses on allocation failure; exclude only
    # that method from the no-allocation rule for the performance UI.
    export_start = page.index("void PerformPage::exportLooperToMelody()")
    export_end = page.index("bool PerformPage::looperKey(", export_start)
    export = page[export_start:export_end]
    performance_page = page[:export_start] + page[export_end:]
    require("new " not in performance_page and "std::vector" not in page,
            "Performance Instrument UI must remain fixed-allocation outside TO MELODY")
    require("new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer()" in export and
            "TO MELODY: NO MEMORY" in export,
            "TO MELODY must bound allocation and refuse cleanly on failure")
    handle_block = block(page, "bool PerformPage::handleEvent", "void PerformPage::drawHeader")
    tool_block = block(page, "bool PerformPage::handleToolKey", "void PerformPage::drawToolsLayer")
    require("event.meta" in handle_block and "return false" in handle_block,
            "Fn/meta commands must pass through instead of stealing global shortcuts")
    for scancode in ("GROOVEPUTER_LEFT", "GROOVEPUTER_RIGHT",
                     "GROOVEPUTER_UP", "GROOVEPUTER_DOWN"):
        require(scancode in tool_block,
                f"local Performance Instrument layer must consume {scancode}")
    require("adjustSelectedValue" in tool_block and "toggleSelectedValue" in tool_block,
            "tool edits must use one bounded contextual command dispatcher")
    require("keyboard_.panic()" not in tool_block,
            "local command dispatcher must not own global panic")
    require("Fn A/C/K/S/R/E/V" not in page and "Tab Tools" in page,
            "PERFORM hints must describe the local tool layer, not conflicting Fn keys")
    require("keyboard_.setTempoBpm(miniAcid_.bpm());" in page,
            "arp/ratchet timing must follow the current GroovePuter BPM")
    for label in ("KEY", "CHORD", "ARP", "RHYTHM", "MACRO",
                  "TENSION", "ENERGY", "SPACE", "MUTATION",
                  "ROOT", "SCALE", "OCTAVE", "VELOCITY",
                  "MODE", "INVERSION", "SPREAD", "LEADING", "MEMORY",
                  "ORDER", "RATE", "OCTAVES", "GATE", "LATCH",
                  "RATCHET", "EUCLID", "ROTATE", "STRUM"):
        require(label in page, f"PERFORM contextual tools must show {label}")

    require("kGeneratedBitsetBytes" in usb_header and
            "generatedActive_" in usb_header and
            "generatedPendingRelease_" in usb_header,
            "generated performance MIDI must use bounded fixed-size polyphonic state")
    performance_sources = block(
        usb_source,
        "bool UsbMidiOutput::isSynthPerformanceSource",
        "bool UsbMidiOutput::sourceRequestsPolyReceiver")
    for source_name in ("PerformanceKeyboard", "PerformanceKeyboardPoly", "Arpeggiator"):
        require(f"MusicalEventSource::{source_name}" in performance_sources,
                f"USB MIDI performance-source domain must include {source_name}")
    require("isSynthPerformanceSource(event.source)" in usb_source and
            "acquireGeneratedNote" in usb_source and
            "releaseGeneratedNote" in usb_source and
            "releaseGeneratedTarget" in usb_source,
            "Arpeggiator/Chord/Strum/Ratchet/Euclidean events must reach USB MIDI")
    require("isSynthPerformanceSource(source)" in usb_source and
            "releaseGeneratedTarget(target);" in usb_source,
            "the shared performance panic domain must clean generated MIDI too")
    require("testPerformanceTransformMidiPolyphony" in usb_test and
            "MusicalEventSource::MidiInput" in usb_test,
            "host tests must prove generated polyphony while raw MidiInput stays closed")


def test_knob_keys_use_coarse_and_fine_steps() -> None:
    page = (ROOT / "src/ui/pages/tb303_params_page.cpp").read_text(encoding="utf-8")
    require("kKnobStepFine = 1" in page and "kKnobStepCoarse = 5" in page,
            "retain the existing one-step/five-step control policy")
    require("fine || control->hasOptions() ? kKnobStepFine : kKnobStepCoarse" in page,
            "discrete controls such as DUAL OSC preset must move one item per press")
    require('constexpr char keys[] = "azsxdcfv"' in page and
            "adjustParameter(main_focus_slot_, offset % 2 ? -1 : 1, fine)" in page and
            "adjustParameter(index, direction, fine)" in page,
            "direct keys and arrow controls must share one parameter adjustment path")


def test_compact_synth_controls_fit_the_cardputer_screen() -> None:
    header = (ROOT / "src/ui/pages/tb303_params_page.h").read_text(encoding="utf-8")
    page = (ROOT / "src/ui/pages/tb303_params_page.cpp").read_text(encoding="utf-8")
    focus = (ROOT / "src/ui/components/synth_focus.h").read_text(encoding="utf-8")
    synth = (ROOT / "src/ui/pages/synth_sequencer_page.cpp").read_text(encoding="utf-8")
    require("UI::drawSynthFocus(gfx, voice_index_, view)" in page and
            "drawDial" not in page and "SelectionPopup" not in header + page,
            "both local panels must use the shared inline editor")
    require("Layout::PERFORMANCE_HUD.y" in focus and "static_assert" in focus and
            "Layout::SCREEN_W" in focus and "view.values[selected]" in focus,
            "the selected readout and ruler must fit inside the Cardputer content area")
    require("drawTabSwitcher" not in page and "UIInput::isTab(" not in page and
            "UIInput::isTab(" in synth,
            "the parent synth page alone owns Tab and Alt+Tab")
    require("main_focus_slot_" in header and "more_focus_slot_" in header and
            "view.selected = main_focus_slot_" in page and
            "view.selected = more_focus_slot_ % 4" in page,
            "LOCAL and MORE must retain their own focus")
    require("moveFocus(nav == GROOVEPUTER_RIGHT ? 1 : -1)" in page and
            "adjustFocusedElement(nav == GROOVEPUTER_UP ? 1 : -1, fine)" in page,
            "both panels must use left/right selection and up/down values")
    require("A/Z  S/X  D/C  F/V" in page and "if (more_tab_) return true;" in page,
            "direct keys must be advertised and reserved for LOCAL")
    more = block(page, "void TB303ParamsPage::fillMore", "void TB303ParamsPage::draw(")
    for label in ("TYPE", "OSC", "FILTER", "DISTORT", "DELAY", "PRESET", "MELODY", "SOUND"):
        require(f'"{label}"' in more, f"MORE must retain its {label} field")
    require("is303DistortionEnabled(voice_index_)" in more and
            "is303DelayEnabled(voice_index_)" in more and
            '"ON" : "OFF"' in more and '"--"' in more and
            "while (!moreAvailable(more_focus_slot_))" in page,
            "effects work per voice, with unavailable controls distinct from OFF and skipped")
    require("pending_index_" in more and "ESC CANCEL" in more and "ENT APPLY" in more,
            "inline preset/type edits need explicit commit and cancel hints")
    require("new " not in more and "std::vector" not in more,
            "redrawing MORE must not rebuild the engine catalog")


def test_tr606_shared_clock_is_not_owned_by_kick() -> None:
    header = (ROOT / "src/dsp/mini_drumvoices.h").read_text(encoding="utf-8")
    source = (ROOT / "src/dsp/mini_drumvoices.cpp").read_text(encoding="utf-8")
    engine = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
    wrapper = (ROOT / "src/dsp/pattern_drum_event_tap.h").read_text(encoding="utf-8")
    grid = (ROOT / "src/ui/components/drum_sequencer_grid.cpp").read_text(encoding="utf-8")

    require("virtual void beginSample() {}" in header and
            "void beginSample() override;" in header,
            "drum engines must expose a once-per-sample shared-state hook")
    begin_sample = block(source, "void TR606DrumSynthVoice::beginSample()", "void TR606DrumSynthVoice::triggerKick")
    kick_process = block(source, "float TR606DrumSynthVoice::processKick()", "float TR606DrumSynthVoice::processSnare()")
    require("updateMetalBank();" in begin_sample and "accentEnv *= accentDecay;" in begin_sample,
            "TR-606 metal/accent state must advance in beginSample")
    require("updateMetalBank" not in kick_process,
            "TR-606 hats/cymbal must not depend on processKick")
    require("drums->beginSample();" in engine,
            "the mixer must advance shared drum state before mute-gated voices")
    require("void beginSample() { if (voice_) voice_->beginSample(); }" in wrapper,
            "the pattern-publishing drum decorator must forward shared sample state")
    require("6200.0f" in source and "0.55f" in source and
            "fast_tanh(metalSignal * 1.6f)" in source,
            "TR-606 cymbal must retain the tamed 22.05 kHz profile")
    page = (ROOT / "src/ui/pages/drum_sequencer_page.cpp").read_text(encoding="utf-8")
    editor = (ROOT / "src/ui/pages/drum_sequencer_page_legacy.h").read_text(encoding="utf-8")
    require('engine == "606"' in editor and '"CYM"' in editor and
            'voice == 7 && engine == "606" ? "CLP MIDI"' in page and
            "GroovePuterUi::projectMuteKey(" in grid,
            "the 606 grid must distinguish its cymbal and the MIDI-only clap lane")


if __name__ == "__main__":
    test_wavemorph_is_bounded_and_sample_loop_is_lightweight()
    test_engine_catalog_and_legacy_slot_are_stable()
    test_performance_tools_use_fixed_control_rate_state()
    test_knob_keys_use_coarse_and_fine_steps()
    test_compact_synth_controls_fit_the_cardputer_screen()
    test_tr606_shared_clock_is_not_owned_by_kick()
    print("wavemorph/performance source regressions: PASS")
