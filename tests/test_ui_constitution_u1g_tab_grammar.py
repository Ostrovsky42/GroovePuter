#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FEEL = (ROOT / "src/ui/pages/feel_page.cpp").read_text(encoding="utf-8")
GENRE = (ROOT / "src/ui/pages/genre_page.cpp").read_text(encoding="utf-8")
PHRASE = (ROOT / "src/ui/pages/phrase_page.cpp").read_text(encoding="utf-8")
SONG_OWNER = (ROOT / "src/ui/pages/song_page_r4_owner.inc").read_text(encoding="utf-8")
SYNTH = (ROOT / "src/ui/pages/synth_sequencer_page.cpp").read_text(encoding="utf-8")
PERFORM = (ROOT / "src/ui/pages/perform_page.cpp").read_text(encoding="utf-8")
DISPLAY = (ROOT / "src/ui/miniacid_display.cpp").read_text(encoding="utf-8")


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> None:
    # Field-list grammar: Up/Down own field focus. Plain Tab owns peer/local
    # representation switching and must never become another field-next key.
    require("requestPageTransition(WorkflowPages::kGenre)" in FEEL,
            "FEEL Tab must switch to GENRE peer")
    require("TAB/U/D:FIELD" not in FEEL,
            "FEEL must not advertise Tab as field navigation")
    require("U/D:FIELD L/R:CHANGE" in FEEL,
            "FEEL must keep explicit Up/Down field navigation help")
    require("nav == GROOVEPUTER_UP" in FEEL and "nav == GROOVEPUTER_DOWN" in FEEL,
            "FEEL Up/Down focus navigation must remain intact")

    require("requestPageTransition(WorkflowPages::kFeel)" in GENRE,
            "GENRE Tab must switch to FEEL peer")
    require("TAB/U/D:FIELD" not in GENRE,
            "GENRE must not advertise Tab as field navigation")
    require("U/D:FIELD L/R:CHANGE" in GENRE,
            "GENRE must keep explicit Up/Down field navigation help")
    require("nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN" in GENRE,
            "GENRE Up/Down focus navigation must remain intact")

    require("UIInput::isTab(ui_event)" in PHRASE and
            "requestPageTransition(WorkflowPages::kArrange)" in PHRASE,
            "PHRASE Tab must return to SONG/ARRANGE peer")
    require("UIInput::isTab(ui_event)" in SONG_OWNER and
            "ALT+J: TAKE AT THIS ROW" in SONG_OWNER,
            "SONG Tab must not jump to PHRASE")
    require("requestPageTransition(WorkflowPages::kGenre, row + 1)" in (ROOT / "src/ui/pages/song_page.cpp").read_text(encoding="utf-8"),
            "Alt+J must carry the focused row into GENRE TAKE")

    # Peer/local representation consumers are preservation targets.
    require("UIInput::isTab(event)" in SYNTH and
            SYNTH.count("handleSynthNavigation(") == 3 and
            "synth_tab_ == SynthTab::Notes || synth_tab_ == SynthTab::Midi" in SYNTH and
            "? SynthTab::Knobs : SynthTab::Notes" in SYNTH and
            "synth_tab_ == SynthTab::Midi ? SynthTab::Knobs : SynthTab::Midi" in SYNTH,
            "Synth Tab and Alt+Tab must address LOCAL and MIDI identically on all three voices")
    require("const bool tabPressed" in PERFORM and "moveContext(" in PERFORM,
            "PERFORM Tab must keep owning its local KEY/CHORD/ARP/RHYTHM layer")

    # The global workflow chord stays a higher-priority modified Tab command.
    require("event.meta && (event.key == '\\t' || event.scancode == GROOVEPUTER_TAB)" in DISPLAY,
            "Meta/Fn+Tab workflow switching must remain globally owned")
    page_dispatch = DISPLAY.index("if (currentPage->handleEvent(event))")
    workflow_tab = DISPLAY.index("event.meta && (event.key == '\\t' || event.scancode == GROOVEPUTER_TAB)")
    require(workflow_tab < page_dispatch,
            "Fn+Tab workflow switching must stay ahead of page-local dispatch")


if __name__ == "__main__":
    main()
