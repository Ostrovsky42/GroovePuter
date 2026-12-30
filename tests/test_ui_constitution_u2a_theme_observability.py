#!/usr/bin/env python3
from pathlib import Path

SRC = Path("src/ui/pages/synth_sequencer_page.cpp")
text = SRC.read_text(encoding="utf-8")

start = text.index("void SynthSequencerPage::drawTabIndicator")
indicator = text[start:text.index("namespace {", start)]
assert 'constexpr char tabs[] = "NLM"' in indicator
assert 'constexpr char label[] = "[N]LM"' in indicator
assert "gfx.drawText(cx - 3, 21, tab);" in indicator
assert "gfx.textWidth(label)" in indicator

# Every theme gets the mode name above the four controls, in both editors.
focus = Path("src/ui/components/synth_focus.h").read_text(encoding="utf-8")
assert "Widgets::drawClippedText(gfx, 5, 20, statusX - 10, view.title)" in focus
assert "gfx.drawText(statusX, 20, view.status)" in focus
for name, title in (("tb303_params_page", '"LOCAL"'), ("synth_midi_page", '"MIDI  ')):
    page = (SRC.parent / (name + ".cpp")).read_text(encoding="utf-8")
    assert title in page and "UI::drawSynthFocus(" in page

phrase_draw = text.index("drawPhraseNotes(gfx);")
phrase_indicator = text.index("drawTabIndicator(gfx);", phrase_draw)
normal_draw = text.index("MultiPage::draw(gfx);")
normal_indicator = text.index("drawTabIndicator(gfx);", normal_draw)
assert phrase_indicator > phrase_draw
assert normal_indicator > normal_draw

print("PASS: synth tab information is theme-independent and rendered for both NOTES paths")
