#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def test_synth_track_owns_notes_knobs_more_cycle() -> None:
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
    require("synth_tab_ == SynthTab::Notes ? SynthTab::Knobs" in source and
            "synth_tab_ == SynthTab::Knobs ? SynthTab::More" in source and
            "synth_tab_ == SynthTab::Midi ? SynthTab::Knobs : SynthTab::Midi" in source,
            "Tab keeps the three local pages, Alt+Tab flips between KNOBS and MIDI")
    require('"[N]KMI"' in source,
            "compact NOTES indicator must be visible")
    require('"N[K]MI"' in source,
            "compact KNOBS indicator must be visible")
    require('"NK[M]I"' in source,
            "compact MORE indicator must be visible")
    require("constexpr int kNotesTabStripX = 190;" in source,
            "NOTES tab must appear after the pattern-number row")
    require("constexpr int kParamsTabStripX = 172;" in source,
            "params tab must sit near the right edge before its mode label")
    require("constexpr int kTabStripW = 38;" in source,
            "compact synth tabs (six letters) must fit the strip and stop before the pattern-number row")
    require("kNotesTabStripX > kPatternNumbersEndX" in source and
            "kNotesTabStripX + kTabStripW <= Layout::SCREEN_W" in source,
            "NOTES tab must prove it is after pattern numbers and on screen")
    require('constexpr char tabs[] = "NKMI"' in source and
            "notesTab && !repeatsAltVertical()" in source and
            "193 + 13 * i" in source,
            "the four indicators must follow the bank strip and leave Melody's bar row free")
    require("notesTab ? kNotesTabStripX : kParamsTabStripX" in source,
            "tabs must use their respective right-side safe slots")
    require('"[NOTES] KNOBS MORE"' not in source and
            '"NOTES [KNOBS] MORE"' not in source and
            '"NOTES KNOBS [MORE]"' not in source,
            "wide synth tab labels must not return over pattern controls")
    require("drawTabSwitcher" not in params and '"MAIN"' not in params,
            "params page must not duplicate the parent N/K/M switcher")
    require("UIInput::isTab(ui_event)" not in params,
            "only SynthSequencerPage may own the three-state Tab cycle")
    parent_draw = source.split("void SynthSequencerPage::draw(IGfx& gfx)", 1)[1].split("\n}", 1)[0]
    require("UI::drawStandardFooter" not in parent_draw,
            "parent must not redraw the params footer")
    require('"[TAB]N [U/D]ROW [L/R]CHANGE"' in params and
            '"[TAB]M [L/R]FOCUS [U/D]VAL"' in params,
            "MORE footer must describe the new return-to-NOTES behavior")
    require('return "NOTES"' not in source and
            'return "KNOBS"' not in source and
            'return "MORE"' not in source,
            "tab toast must reuse compact N/K/M orientation markers")
    require('gfx.textWidth("TAB >")' not in params,
            "summary must not duplicate the footer Tab hint")
    require("constexpr LayoutRect PERFORMANCE_HUD" in geometry,
            "global performance overlays need a reserved layout strip")
    require("constexpr LayoutRect PERFORMANCE_WAVEFORM" in geometry,
            "waveform needs a non-overlapping slot inside the HUD strip")
    require("PERFORMANCE_HUD.y + 4" in geometry and
            "SCREEN_W - 88" in geometry and
            "PERFORMANCE_HUD.h - 4" in geometry,
            "waveform must sit lower and continue beneath the mute indicators")
    require("kHudTextY = Layout::PERFORMANCE_HUD.y + 1;" in common and
            common.count("kHudTextY") >= 3,
            "Feel and Mutes overlays must share the reserved strip")
    require("Layout::PERFORMANCE_WAVEFORM.h" in common and
            "Layout::PERFORMANCE_WAVEFORM.y" in common and
            "Layout::PERFORMANCE_WAVEFORM.x" in common and
            "kDigitsX - Layout::PERFORMANCE_WAVEFORM.x" in common,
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
    require("y + 8" in common and "y - 4" not in common,
            "mute timing ticks must stay inside the owned HUD strip")
    require("synth summary must stay above the performance HUD" in params and
            "synth MORE rows must stay above the performance HUD" in params,
            "params layout must prove that it cannot enter the HUD strip")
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
    require("case WorkflowMode::Hub: return 4;" in workflow,
            "HUB must expose four top-level pages after sound-page collapse")
    require("kPattern, kSynthA, kSynthB, kDrums" in workflow,
            "HUB page ring must be OVERVIEW, SYNTH A, SYNTH B, DRUMS")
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
    test_synth_track_owns_notes_knobs_more_cycle()
    test_hub_hides_legacy_sound_pages_but_keeps_ids_compatible()
    print("synth track tab source regressions: PASS")
