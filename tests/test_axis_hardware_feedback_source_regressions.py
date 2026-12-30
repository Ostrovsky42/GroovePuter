#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


song = read("src/ui/pages/song_page.cpp")
feel = read("src/ui/pages/feel_page.cpp")
genre = read("src/ui/pages/genre_page.cpp")
genre_header = read("src/ui/pages/genre_page.h")
tb303 = read("src/ui/pages/tb303_params_page.cpp")
drum_sound = read("src/ui/pages/drum_sequencer_page_legacy.h")  # SWING/HUMANIZE live on SOUND
assert not (ROOT / "src/ui/pages/drum_automation_page.cpp").exists(), "DRUMS AUTO page source must stay removed"
genre_manager = read("src/dsp/genre_manager.cpp")
ui_input = read("src/ui/ui_input.h")
status_chrome = read("src/ui/ui_status_chrome.h")
layout_manager = read("src/ui/layout_manager.cpp")

for removed in (
    "src/ui/pages/texture_page.cpp",
    "src/ui/pages/texture_page.h",
    "src/ui/pages/generation_page.cpp",
    "src/ui/pages/generation_page.h",
):
    assert not (ROOT / removed).exists(), f"Removed axis source must not return: {removed}"

for token in (
    "AtlasRuntime::hasRecipe(activeRecipe)",
    "AtlasRuntime::applyRecipe(activeRecipe",
    "GenreManager::grooveboxModeForRecipe",
    "generator.setFlavorLocal(0)",
    "genreTag * 17u + recipeTag * 5u",
):
    assert token in song, f"Song genre materialization contract missing: {token}"

# Sound coloration is now owned by persisted synth/Tape/delay/distortion state.
# GenreManager must not recreate the removed TEXTURE projection path.
for token in (
    "TextureParams",
    "kTexturePresets",
    "applyTexture(",
    "tape.fxEnabled = tapeOn;",
    "currentScene().feel.tapeEnabled = tapeOn;",
):
    assert token not in genre_manager, f"Removed TextureMode path returned: {token}"

for token in (
    "LIVE: offbeat playback delay",
    "NEXT GEN: bounded role timing",
    "NEXT GEN: profile intensity",
    "NEXT GEN: note velocity spread",
    "HOLD L/R:ACCEL",
):
    assert token in feel, f"FEEL causality contract missing: {token}"

# Hold acceleration was intentionally softened: x2 after 6 repeat events,
# x3 after 14, x4 after 24. Keep the regression aligned with that bounded ramp
# instead of the older 3/8/14 thresholds.
for token in (
    "class HoldAccelerator",
    "bool forcedFast = false",
    "if (forcedFast) return 5;",
    "streak_ >= 24",
    "streak_ >= 14",
    "streak_ >= 6",
    "multiplierAt",
):
    assert token in ui_input, f"Hold acceleration missing: {token}"

# F-02/F-07 retires the misleading MORPH percentage from the live Genre axis.
# Repeated G is now the only explicit variation/reroll surface. Persisted MORPH
# fields stay in the Scene codec for backwards decode, but this page normalizes
# them to zero on explicit apply/generation and must not own an accelerator.
# UI-P5 deliberately retires the standalone "REROLL"/"REPEAT G" affordance in
# favor of the canonical G generation boundary; see
# docs/architecture/GENERATION_REROLL_UI_UX_CONTRACT.md.
for token in (
    "settings.morphTarget = 0;",
    "settings.morphAmount = 0;",
    "requestedSettings.morphTarget = 0;",
    "requestedSettings.morphAmount = 0;",
):
    assert token in genre, f"Genre reroll migration contract missing: {token}"
for retired in (
    "adjustMorph",
    "morphAccelerator",
    "morph_amount_",
    "FocusRow::Morph",
    '"REROLL"',
    '"REPEAT G"',
):
    assert retired not in genre + genre_header, (
        f"Retired Genre MORPH owner returned: {retired}"
    )

for token in (
    "if (!ui_event.repeat) accelerator_.reset();",
    "!fine && control && !control->hasOptions()",
    "direction *= accelerator_.multiplier(direction)",
    "adjustFocusedElement(nav == GROOVEPUTER_UP ? 1 : -1, fine)",
):
    assert token in tb303, f"Synth parameter hold acceleration missing: {token}"

for token in (
    "UIInput::HoldAccelerator hold_accelerator_",
    "adjustGroove(selected_row_,",
    "direction * hold_accelerator_.multiplier(direction)",
):
    assert token in drum_sound, f"SOUND groove hold acceleration missing: {token}"

# U1B inserted the independent sequenced-source/transport route ahead of the
# transport state. The BPM contract is unchanged: snapshot it, include it in
# cache equality, and render the same explicit "NNN BPM Bx/y" segment inside
# the route-aware status line.
for token in (
    "uint16_t bpm{uiStatusBpm()}",
    '"%s%s%s %s %u BPM B%u/%u %s %s%s%s"',
    "lhs.bpm == rhs.bpm",
):
    assert token in status_chrome, f"BPM status chrome contract missing: {token}"

assert "UI::setUiStatusBpm(bpm);" in layout_manager, (
    "Standard header must feed the current BPM into status chrome"
)

print("Axis hardware feedback source regressions: PASS")
