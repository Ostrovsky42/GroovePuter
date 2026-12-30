#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
SCENES = (ROOT / "scenes.h").read_text(encoding="utf-8")
SYNTH_UI = (ROOT / "src/ui/pages/synth_sequencer_page.cpp").read_text(encoding="utf-8")


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def between(text: str, start: str, end: str) -> str:
    begin = text.index(start)
    finish = text.index(end, begin)
    return text[begin:finish]


sequencer = between(
    ENGINE,
    "void MiniAcid::processSequencerEvents(uint32_t absoluteTick) {",
    "void MiniAcid::generateAudioBuffer(",
)
# LIVE can launch a row on a beat or a step. The first audible step must
# then be zero, while the absolute transport still runs continuously.
launch = (ROOT / "src/dsp/song_live_launch.inc").read_text(encoding="utf-8")
phase_tick = "uint32_t barTick = (absoluteTick - matrixPhase_) % 384;"
require(
    phase_tick in sequencer
    and "const uint32_t barNumber = (absoluteTick - matrixPhase_) / 384u;" in sequencer
    and "matrixPhase_ = tick % 384u;" in launch,
    "P0 requires the exact 384-tick bar rebased to the live launch",
)
require(
    sequencer.index("consumeLiveLaunch_(absoluteTick)") < sequencer.index(phase_tick)
    and "if (absoluteTick % 384 == 0)" in sequencer,
    "a launch must rebase step zero before scheduling and preserve absolute boundaries",
)
for method in ("start", "stop"):
    body = between(ENGINE, f"void MiniAcid::{method}() {{", "\n}")
    require("matrixPhase_ = 0;" in body, f"{method} must clear the prior live launch phase")
require(
    "currentStepIndex = barTick / 24;" in sequencer,
    "P0 requires the current 16 physical steps x 24 ticks scheduler",
)
require(
    "gridSteps" not in sequencer,
    "gridSteps unexpectedly entered the synth scheduler before PHRASE work",
)
require(
    "activePatternRuntimeEvents" in sequencer
    and "eventForSourceStep" in sequencer
    and "->startTick" in sequencer,
    "P2 Synth scheduling is not driven by prepared runtime source-step events",
)
require(
    "activeSynthPattern(0).steps" not in sequencer
    and "activeSynthPattern(1).steps" not in sequencer,
    "mutable SynthPattern timing re-entered the P2 executor",
)

selection = between(
    ENGINE,
    "void MiniAcid::applySongPositionSelection() {",
    "void MiniAcid::advanceSongPlayhead()",
)
require(
    "hardBarrierPatternPlayback_();" in selection,
    "Song physical-pattern selection must cross the owner-aware Pattern playback barrier",
)
require(
    "publishPatternAllNotesOff_();" not in selection,
    "Song physical-pattern selection must not bypass the runtime owner with global cleanup",
)

require(
    "uint8_t gridSteps = 16;" in SCENES,
    "FeelSettings.gridSteps persistence owner changed",
)
require(
    "case SynthTab::Notes:" in SYNTH_UI
    and "case SynthTab::Knobs:" in SYNTH_UI
    and "case SynthTab::More:" in SYNTH_UI,
    "current NOTES/KNOBS/MORE Tab contract changed",
)
print("P0 source contract: owner-aware Song cleanup barrier=RATIFIED")
