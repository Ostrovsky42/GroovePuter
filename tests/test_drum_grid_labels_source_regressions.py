#!/usr/bin/env python3
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path.cwd()


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> None:
    # Drawing moved to drum_grid_view.h (e5a1e416); the checks below read both files.
    grid = (ROOT / "src/ui/components/drum_sequencer_grid.cpp").read_text(
        encoding="utf-8"
    ) + (ROOT / "src/ui/components/drum_grid_view.h").read_text(encoding="utf-8")

    require(
        'kLaneLabelWidth = DrumGridView::kDefaultLaneLabelWidth;' in grid
        and 'constexpr int kDefaultLaneLabelWidth = 24;' in grid
        and 'constexpr int kStepHeaderHeight = 8;' in grid
        and 'layout.grid_x = bounds.x + labelWidth;' in grid
        and 'layout.grid_y = bounds.y + kStepHeaderHeight;' in grid,
        "drum grid must reserve numbered lane labels and the top step header",
    )
    require(
        "GroovePuterUi::projectMuteKey(" in grid,
        "drum lanes must take their mute key from the shared project layout",
    )
    # Exercise the real formatting code for all eight hardware voices without
    # linking the display, MIDI subsystem or audio engine.
    hub = (ROOT / "src/ui/pages/sequencer_hub_page.cpp").read_text(encoding="utf-8")
    formatters = (
        grid[grid.index("const char* drumVoiceLabel("):grid.index("void drawLocalGridWithView(")]
        + hub[hub.index("inline void buildHubTrackLabel("):hub.index("inline bool hubTrackHitAt(")]
    )
    source = r"""
#include <cassert>
#include <cstdio>
#include <string>
#include "src/ui/project_mute_keys.h"
constexpr int NUM_DRUM_VOICES = 8;
constexpr int kHubTrackCount = 10;
""" + formatters + r"""
int main() {
    for (const std::string engine : {"808", "SP12", "606"}) {
        const bool sp12 = engine == "SP12", tr606 = engine == "606";
        const char* keys = sp12 ? "456789-0" : "4567890-";
        const char* names[] = {"KIK", "SNR", "HH1", "HH2", "PR1", "PR2",
                               tr606 ? "CYM" : "RIM", tr606 ? "---" : "CLP"};
        const char* compact[] = {"BD", "SD", "CH", "OH", "MT", "HT",
                                 tr606 ? "CY" : "RM", tr606 ? "--" : "CP"};
        for (int v = 0; v < NUM_DRUM_VOICES; ++v) {
            const std::string key(1, keys[v]);
            assert(drumVoiceLabel(engine, v) == key + names[v]);
            char label[12]{};
            buildHubTrackLabel(v + 2, label, sizeof(label), engine);
            assert(label == key + "|" + compact[v]);
            assert(GroovePuterUi::projectMuteTrack(keys[v], sp12) == v + 2);
        }
    }
}
"""
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "test_drum_labels"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-I", str(ROOT),
                        "-x", "c++", "-", "-o", str(exe)], input=source, text=True, check=True)
        subprocess.run([str(exe)], check=True, cwd=tmp)
    require(
        'void drawStepNumbers(' in grid
        and "label[0] = static_cast<char>('0' + ((firstStepNumber + col) % 10));" in grid
        and 'cfg.firstStepNumber = 1;' in grid
        and grid.count('drawStepNumbers(gfx') == 2,
        "all visual styles must use compact one-glyph step headers 1..9,0..6",
    )
    require(
        'drawAccentLabel(gfx' not in grid
        and 'c.accent = stepData.accent;' in grid
        and 'c.hit && c.accent' in grid
        and 'drawAccentFrame(gfx' in grid
        and 'DrumGridGeometry::laneHeight(' in grid,
        "accent must be rendered per hit and lane height must come from the shell-aware geometry helper",
    )
    require(
        'if (ui_event.x < layout.grid_x || ui_event.x >= layout.grid_right) return false;' in grid,
        "clicks in the new label column must never toggle step 1",
    )
    require(
        'const int availableW = std::max(1, bounds.w - labelWidth);' in grid
        and 'layout.cell_w = availableW / SEQ_STEPS;' in grid,
        "sixteen step cells must fit in the space remaining after the label column",
    )

    print("Drum grid labels source regressions: OK")


if __name__ == "__main__":
    main()
