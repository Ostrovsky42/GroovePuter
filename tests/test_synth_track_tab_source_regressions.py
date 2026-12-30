#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def test_synth_track_owns_local_and_midi_navigation() -> None:
    source = (ROOT / "src/ui/pages/synth_sequencer_page.cpp").read_text(
        encoding="utf-8"
    )
    params = (ROOT / "src/ui/pages/tb303_params_page.cpp").read_text(
        encoding="utf-8"
    )
    pattern = (ROOT / "src/ui/pages/pattern_edit_page_legacy.h").read_text(
        encoding="utf-8"
    )
    geometry = (ROOT / "src/ui/screen_geometry.h").read_text(encoding="utf-8")
    common = (ROOT / "src/ui/ui_common.cpp").read_text(encoding="utf-8")
    display = (ROOT / "src/ui/miniacid_display.cpp").read_text(encoding="utf-8")
    header = (ROOT / "src/ui/pages/synth_sequencer_page.h").read_text(
        encoding="utf-8"
    )

    require("enum class SynthTab" in header,
            "synth track must own an explicit local tab state")
    require("Notes = 0" in header and "Knobs" in header and "More" in header,
            "synth local hierarchy must contain NOTES, KNOBS and MORE")
    require("std::make_shared<PatternEditPage>" in source,
            "NOTES must keep the existing PatternEditPage")
    require("std::make_shared<TB303ParamsPage>" in source,
            "KNOBS/MORE must reuse the existing synth params page")
    require("GlobalSynthFeelPage" not in source,
            "duplicate technical synth settings page must be removed")
    focus = (ROOT / "src/ui/components/synth_focus.h").read_text(encoding="utf-8")
    midi = (ROOT / "src/ui/pages/synth_midi_page.cpp").read_text(encoding="utf-8")
    require(source.count("handleSynthNavigation(") == 3 and
            "UIInput::isTab(event)" in source and
            "synth_tab_ == SynthTab::Midi ? SynthTab::Knobs : SynthTab::Midi" in source and
            "if (!event.repeat) setSynthTab(SynthTab::More)" in source,
            "DX and A/B must share Tab and Alt+Tab, with MORE behind Enter")
    require('constexpr char tabs[] = "NLM"' in source and '"[N]LM"' in source and
            "if (synth_tab_ != SynthTab::Notes) return;" in source,
            "NOTES, LOCAL and MIDI markers must leave room for parameter titles")
    require("kNotesTabStripX > kPatternNumbersEndX" in source and
            "kNotesTabStripX + kTabStripW <= Layout::SCREEN_W" in source and
            "206 + 13 * i" in source and "!repeatsAltVertical()" in source,
            "markers must follow the bank strip and leave Melody's bar row free")
    for page in (params, midi):
        require("UI::drawSynthFocus(" in page and "UIInput::isTab(" not in page and
                "SelectionPopup" not in page and "openControllerList" not in page,
                "parameter views share one layout, without a separate Tab handler or popup")
    require("publishParameterHelp" in focus and "footer.parameterArrows" in common,
            "focus and value arrows must be shown by the shell footer")
    parent_draw = source.split("void SynthSequencerPage::draw(IGfx& gfx)", 1)[1].split("\n}", 1)[0]
    require("UI::drawStandardFooter" not in parent_draw,
            "parent must not redraw the params footer")
    require("constexpr LayoutRect PERFORMANCE_HUD" in geometry,
            "global performance overlays need a reserved layout strip")
    require("constexpr LayoutRect PERFORMANCE_WAVEFORM" in geometry,
            "waveform needs a non-overlapping slot inside the HUD strip")
    require("PERFORMANCE_HUD.y + 4" in geometry and
            "PERFORMANCE_MUTE_X - 84" in geometry and
            "PERFORMANCE_HUD.h - 4" in geometry,
            "waveform must sit lower and end before the first mute digit")
    require(common.count("const int y = Layout::PERFORMANCE_HUD.y;") == 2,
            "Feel and Mutes overlays must share the reserved strip")
    require("const auto& area = Layout::PERFORMANCE_WAVEFORM;" in common and
            "int x = area.x;" in common and
            "drawTrace(gfx, mini_acid, x, area.y, area.x + area.w - x, area.h, false)" in common,
            "waveform must remain inside its reserved HUD slot")
    require("overlayPhase" not in common and "sourcePeak" not in common,
            "physical waveform must not force synthetic full-width motion")
    require("waveBuffer.count - 1" in common and "points - 1" in common,
            "physical waveform must sample the real post-volume audio buffer")
    require("amplitudeUp" in common and "amplitudeDown" in common,
            "physical waveform must use the full asymmetric HUD height")
    require("overlayHistory" not in common and "kOverlayFadeColors" not in common,
            "ghost history must not mask motion on the 1x hardware display")
    require("void drawPerformanceHud" in common and
            "gfx.fillRect(Layout::PERFORMANCE_HUD.x" in common and
            "palette.background" in common,
            "one global owner must clear the performance HUD every frame")
    require("UI::drawPerformanceHud" in display and
            "UI::drawWaveformOverlay" not in display and
            "UI::drawFeelOverlay" not in display and
            "UI::drawMutesOverlay" not in display,
            "display must compose the performance HUD through its single owner")
    hud_start = common.index("void drawPerformanceHud")
    hud = common[hud_start:common.index("void drawFeelHeaderHud", hud_start)]
    require(hud.index("drawWaveformOverlay") < hud.index("drawFeelOverlay") <
            hud.index("drawMutesOverlay"),
            "mute digits must be the topmost performance HUD layer")
    require("gfx.fillRect(Layout::PERFORMANCE_HUD.x" not in source,
            "synth page must not retain a page-local HUD clearing workaround")
    require("y + Layout::PERFORMANCE_HUD.h - 1" in common and "y - 4" not in common,
            "mute underlines must stay inside the owned HUD strip")
    require("static_assert(rail + 6 < Layout::PERFORMANCE_HUD.y" in focus,
            "parameter readout and ruler must stay above the performance HUD")
    require("gridBottom = Layout::PERFORMANCE_HUD.y - 3" in pattern and
            "gridBottom - gridTop" in pattern,
            "the shared NOTES and pair grids must stop above the performance HUD")
    require("std::min(y + h - 12, Layout::PERFORMANCE_HUD.y) - contentY" in pattern,
            "the legacy AMBER grid must stop above the performance HUD")


def test_hub_hides_legacy_sound_pages_but_keeps_ids_compatible() -> None:
    workflow = (ROOT / "src/ui/workflow_mode.h").read_text(encoding="utf-8")

    require("constexpr int kSynthAParameters = 3" in workflow,
            "legacy Synth A sound page id must remain defined")
    require("constexpr int kSynthBParameters = 4" in workflow,
            "legacy Synth B sound page id must remain defined")
    require("if (page == kSynthAParameters) return kSynthA;" in workflow,
            "legacy Synth A sound sessions must normalize to SYNTH A")
    require("if (page == kSynthBParameters) return kSynthB;" in workflow,
            "legacy Synth B sound sessions must normalize to SYNTH B")
    require("case WorkflowMode::Hub: return 5;" in workflow,
            "HUB must expose five top-level pages after sound-page collapse")
    require("kPattern, kSynthA, kSynthB, kDx, kDrums" in workflow,
            "HUB page ring must be OVERVIEW, SYNTH A, SYNTH B, DX, DRUMS")
    require('return "SYNTH A SOUND"' not in workflow and
            'return "SYNTH B SOUND"' not in workflow,
            "standalone SOUND labels must not remain in top-level navigation")

    ownership_start = workflow.index("inline bool allowsPerformanceKeyboard")
    ownership = workflow[ownership_start:]
    require("return normalizeLegacyPage(page) == kPerform;" in ownership,
            "only PERFORM may own the global performance-keyboard route")
    require("kSynthAParameters" not in ownership and
            "kSynthBParameters" not in ownership,
            "retired SOUND ids must normalize to synth editors without stealing letter keys")
    require("page == kSynthA || page == kSynthB" not in ownership,
            "track collapse must not steal letter keys from the note editor")


if __name__ == "__main__":
    test_synth_track_owns_local_and_midi_navigation()
    test_hub_hides_legacy_sound_pages_but_keeps_ids_compatible()
    print("synth track tab source regressions: PASS")
