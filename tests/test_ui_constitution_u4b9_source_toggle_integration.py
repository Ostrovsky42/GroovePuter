#!/usr/bin/env python3
"""Alt+R and MAKE MELODY share selection and conversion with the local editor."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PARAMS = (ROOT / "src/ui/pages/tb303_params_page.cpp").read_text(encoding="utf-8")
SYNTH = (ROOT / "src/ui/pages/synth_sequencer_page.cpp").read_text(encoding="utf-8")


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> None:
    for name, text in (("MORE", PARAMS), ("NOTES", SYNTH)):
        require("PhraseSourceToggle::switchSource(mini_acid_, audio_guard_, voice_index_)" in text,
                f"{name} must use the runtime owner without marking the project as edited")
    more = PARAMS.split("void TB303ParamsPage::fillMore", 1)[1].split("\n}", 1)[0]
    require('mini_acid_.currentSequencedSource(voice_index_)' in more and
            'std::snprintf(view.status' in more and 'melody ? "MELODY" : "STEPS"' in more,
            "MORE must identify the current source in its status line")
    require('field(2, "MELODY", moreAvailable(MakeMelody) ? "MAKE" : "--")' in more and
            '"ENT MAKE"' in more,
            "MORE must expose MAKE MELODY as a dedicated action with an Enter hint")
    require("PhraseSourceToggle::makePhrase" in PARAMS,
            "the MAKE PHRASE row must call the shared materialization owner")

    # The discriminator is the conversion decision, not the receipt. A first
    # draft of this gate forbade "UndoKind::RuntimePhrase, receipt" outright
    # and caught commitRuntimePhraseEditWithUndo, which records a *material*
    # edit -- a different owner that legitimately builds its own receipt.
    # What must not exist twice is the choice between converting, switching and
    # returning, and makePhrase is the only call unique to it.
    for name, text in (("tb303_params_page", PARAMS),
                       ("synth_sequencer_page", SYNTH)):
        require("mini_acid_.makePhrase(" not in text,
                f"{name} bypasses the shared materialization owner")

    require("OPT MELODY" in (ROOT / "src/ui/pages/pattern_edit_page_legacy.h").read_text(),
            "the switch must be advertised on the screen it governs")


if __name__ == "__main__":
    main()
