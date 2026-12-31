#!/usr/bin/env python3
from pathlib import Path

CPP = Path("src/ui/pages/synth_sequencer_page.cpp").read_text(encoding="utf-8")
HDR = Path("src/ui/pages/synth_sequencer_page.h").read_text(encoding="utf-8")
CONT = Path("src/ui/ui_view_continuity.h").read_text(encoding="utf-8")

assert '#include "../phrase_notes_viewport.h"' in CPP or '#include "../phrase_notes_viewport.h"' in HDR or 'phrase_notes_viewport.h' in CPP + HDR
assert "PhraseNotesViewport::resolve" in CPP
assert "PhraseNotesCursor::focusBar" in CPP
assert "phraseCursorCell[2]" in CONT
assert "phraseGrid[2]" in CONT
assert "phraseFocusBar[2]" not in CONT
assert "phrase_focus_bar_" not in HDR

old = "std::min<uint16_t>(\n      phrase.lengthTicks, 2 * PhraseRuntime::kTicksPerBar)"
assert old not in CPP, "Phrase draw must not stay hard-wired to the first two bars"

# The shared piano roll now maps the cursor step, zoom and anchored pitch
# to a visible window. The linked editor and local editor have different rows.
assert "MelodyRollPitchMap::build<roll.rows>" in CPP
assert "geometry.firstStep * PhraseNotesView::cell" in CPP
assert "zoom * PhraseNotesView::bar" in CPP
assert "viewport.totalBars" in CPP and "cursorTick / 24" in CPP
assert "noteAt(selected).pitch" in CPP and "first_note_pitch_" in CPP
assert "roll_view_" in CPP and "MelodyRollCanvas::grid" in CPP

assert "UI::drawStandardFooter" in CPP or "UI::publishShellFooter" in CPP
# Footer literals moved to plain words with the beginner redesign. Pinned as
# the key plus the words for its effect, so further wording work does not
# require editing this gate again.
assert "L/R PICK" in CPP, "the cursor binding must stay advertised"
assert "HIGHER LOWER" in CPP, "the pitch binding must stay advertised"
assert "U/D:GRID" not in CPP, \
    "Up/Down is bound to pitch now; advertising it as GRID would be false"

handler_start = CPP.index("bool SynthSequencerPage::handlePhraseNotesEvent")
handler_end = CPP.index("void SynthSequencerPage::draw", handler_start)
handler = CPP[handler_start:handler_end]
assert "GROOVEPUTER_LEFT" in handler and "GROOVEPUTER_RIGHT" in handler
assert "PhraseNotesCursor::move" in handler
assert "PhraseNotesViewport::moveFocus" not in handler
assert "RuntimePhraseEdit::commit" not in handler
assert "commitPreparedPhrase" not in handler

print("PASS: U4A Phrase viewport remains bounded and now follows the GRID cursor")
