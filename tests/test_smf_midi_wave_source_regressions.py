#!/usr/bin/env python3
import runpy
from pathlib import Path

ROOT = Path.cwd()


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> None:
    visual = (ROOT / "src/midi/smf_midi_visual.h").read_text(encoding="utf-8")
    service = (ROOT / "src/platform/cardputer_smf_player.cpp").read_text(encoding="utf-8")
    page = (ROOT / "src/ui/pages/smf_player_page.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/ui/pages/smf_player_page.h").read_text(encoding="utf-8")

    require("kCapacity = 16" in visual and "std::array" in visual,
            "MIDI visual events must use bounded fixed storage")
    require("std::vector" not in visual and "new " not in visual and "malloc(" not in visual,
            "MIDI visual path must remain allocation-free")
    require("midiVisualTimeline_.queue" in service and
            "snapshot_.midiVisual" in service,
            "SMF service must publish actual accepted NoteOn activity")
    playing = page[page.index("void SmfPlayerPage::drawNowPlaying("):
                   page.index("void SmfPlayerPage::drawMuteMixer(")]
    require("drawMidiWaveOverlay" in playing and "state.currentTick" in playing
            and "state.endTick" in playing and "wave.y + wave.h" in playing,
            "MIDI activity and elapsed ticks must have separate visible regions")
    require("midiWaveEnvelope_" in header and "midiWavePhase_" in header,
            "animation state must stay local to the UI page")
    require("region.y + region.h - 1" in page and "std::clamp(midY" in page,
            "loud NoteOn accents must stay inside the wave area")
    require("std::max<uint8_t>(64, visual.velocity)" in page and
            "midiWaveEnvelope_ - 5u" in page,
            "MIDI wave needs visible attack and a readable decay tail")
    require("TinyUSB" not in page and "USBMIDI" not in page,
            "MIDI Player UI must not become a USB owner")
    print("SMF MIDI wave source regressions: OK")

    # Stages 1B through 1D and the related Hub/drum UI gates are chained into
    # an already mandatory host regression entry point.
    runpy.run_path(
        str(ROOT / "tests/test_smf_structural_inspector_source_regressions.py"),
        run_name="__main__",
    )
    runpy.run_path(
        str(ROOT / "tests/test_hub_midi_stage_1c_source_regressions.py"),
        run_name="__main__",
    )
    runpy.run_path(
        str(ROOT / "tests/test_drum_grid_labels_source_regressions.py"),
        run_name="__main__",
    )
    runpy.run_path(
        str(ROOT / "tests/test_smf_session_generation.py"),
        run_name="__main__",
    )


if __name__ == "__main__":
    main()
