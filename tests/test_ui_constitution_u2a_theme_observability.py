#!/usr/bin/env python3
from pathlib import Path

SRC = Path("src/ui/pages/synth_sequencer_page.cpp")
text = SRC.read_text(encoding="utf-8")

start = text.index("const char* SynthSequencerPage::activeTabName")
end = text.index("void SynthSequencerPage::drawTabIndicator", start)
body = text[start:end]

for label in ('"[N]KMI"', '"N[K]MI"', '"NK[M]I"', '"NKM[I]"'):
    assert label in body, f"missing synth tab indicator label {label}"

assert "UI::currentStyle" not in body, (
    "active synth tab observability must not depend on theme/style"
)
assert "VisualStyle::" not in body, (
    "drawTabIndicator must not suppress mandatory information per theme"
)

indicator = text[end:text.index("namespace {", end)]
assert 'constexpr char tabs[] = "NKMI"' in indicator
assert "i == static_cast<int>(synth_tab_)" in indicator
assert "gfx.drawText(cx - 3, 21, tab);" in indicator
# Outside the step grid the same strip is drawn with a chip on the active letter.
assert indicator.count('constexpr char tabs[] = "NKMI"') == 2
assert indicator.count("i == static_cast<int>(synth_tab_)") == 2

phrase_draw = text.index("drawPhraseNotes(gfx);")
phrase_indicator = text.index("drawTabIndicator(gfx);", phrase_draw)
normal_draw = text.index("MultiPage::draw(gfx);")
normal_indicator = text.index("drawTabIndicator(gfx);", normal_draw)
assert phrase_indicator > phrase_draw
assert normal_indicator > normal_draw

print("PASS: synth tab information is theme-independent and rendered for both NOTES paths")
