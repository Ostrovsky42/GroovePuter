#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def test_theme_selection() -> None:
    theme = (ROOT / "src/ui/ui_theme.h").read_text(encoding="utf-8")
    display = (ROOT / "src/ui/miniacid_display.cpp").read_text(encoding="utf-8")
    launcher = (ROOT / "src/ui/workspace_launcher_overlay.h").read_text(encoding="utf-8")
    colors = (ROOT / "src/ui/ui_colors.h").read_text(encoding="utf-8")
    visuals = (ROOT / "src/ui/components/music_visuals.h").read_text(encoding="utf-8")

    cycle_start = theme.index("inline VisualStyle nextThemeStyle")
    cycle_end = theme.index("inline VisualStyle previousThemeStyle", cycle_start)
    cycle = theme[cycle_start:cycle_end]

    # Owner decision (option B): CLEAN <-> CYBER only; AMBER and STAGE are
    # not reachable from the selector.
    require("VisualStyle::MINIMAL ? VisualStyle::RETRO_CLASSIC" in cycle and
            ": VisualStyle::MINIMAL;" in cycle,
            "the theme selector must toggle CLEAN <-> CYBER")
    for retired in ("AMBER", "MINIMAL_DARK"):
        require(f"VisualStyle::{retired}" not in cycle,
                f"{retired} must not be reachable from the theme selector")

    require('#include "ui_theme.h"' in display and
            "return UI::nextThemeStyle(style);" in display,
            "global Alt+\\ theme switching must use the shared single-theme selector")
    require("UI::nextThemeStyle(UI::currentStyle)" in launcher,
            "launcher theme key must use the same single-theme selector")

    common = (ROOT / "src/ui/ui_common.cpp").read_text(encoding="utf-8")
    require("VisualStyle currentStyle = VisualStyle::MINIMAL;" in common,
            "the boot style before any session load must be CLEAN")
    project = (ROOT / "src/ui/pages/project_page.cpp").read_text(encoding="utf-8")
    style_start = project.index("VisualStyle nextStyle(VisualStyle style)")
    style_end = project.index("VisualStyle prevStyle(VisualStyle style)", style_start)
    require("return UI::nextThemeStyle(style);" in project[style_start:style_end] and
            "return UI::previousThemeStyle(style);" in project,
            "PROJECT Theme row must share the single-theme selector")
    require("VisualStyle::AMBER" not in project,
            "PROJECT Theme row must not cycle into AMBER")
    session = (ROOT / "src/state/ui_session_state.h").read_text(encoding="utf-8")
    require("uint8_t visualStyle{0};" in session and
            "value == kCyberVisualStyle ? kCyberVisualStyle : kCleanVisualStyle" in session,
            "session default is CLEAN and restore keeps CYBER")

    cyber = theme.index("case VisualStyle::RETRO_CLASSIC:")
    require("RetroTheme::BG_DEEP_BLACK" in theme[cyber:cyber + 400],
            "themePalette must map RETRO_CLASSIC to the CYBER palette")
    require("IGfxColor(0x000000), IGfxColor(0x000000), IGfxColor(0x000000)" in theme,
            "MINIMAL (CLEAN) surfaces must be true black with no panel fill")
    require("IGfxColor(0xE7E3DE)" in theme and "IGfxColor(0x9C9A94)" in theme,
            "MINIMAL (CLEAN) Warm text and secondary must match docs/design/CLEAN_THEME_SPEC.md")
    require("COLOR_TEXT = IGfxColor(0xD2DAE2)" in colors,
            "legacy MINIMAL pages must also avoid broad pure-white text")

    require('#include "../ui_theme.h"' in visuals and
            "UI::themePalette()" in visuals,
            "PERFORM and MIDI Player visuals must consume the shared semantic palette")
    for role in ("palette.panel", "palette.text", "UI::themePalette().accent2",
                 "UI::arrangementStyle()", "p.live", "p.ink", "palette.dim", "palette.invert"):
        require(role in visuals,
                f"music visuals must use semantic theme role: {role}")
    require("COLOR_ACCENT" not in visuals and "COLOR_INFO" not in visuals and
            "COLOR_WARN" not in visuals,
            "music visuals must not bypass the shared palette with legacy accent constants")


def test_perform_piano_key_shapes() -> None:
    visuals = (ROOT / "src/ui/components/music_visuals.h").read_text(
        encoding="utf-8"
    )

    row_start = visuals.index("inline void drawPianoKeyRow")
    row_end = visuals.index("inline void drawPiano(", row_start)
    row = visuals[row_start:row_end]

    require("isBlackPianoPitch(note)" in row and
            "const int blackH" in row and "const int blackW" in row,
            "melodic rows must retain long white keys with shorter black keys")
    require("drawKeyNoteLabel" in row and "keyboard.noteForKey" in row,
            "piano keys must show their resolved note names")
    require("drawTinyNoteLabel" in visuals.split("inline void drawKeyNoteLabel")[1].split("inline void drawPianoKeyRow")[0],
            "a key too narrow for the regular font keeps the tiny label")
    require("keyboard.isPhysicalKeyHeld(physical)" in row,
            "two piano rows must preserve independent physical-key held state")
    require("char keyLabel" not in row and "gfx.drawText" not in row,
            "piano rows must not print Cardputer key letters or large 5x7 labels")
    require('constexpr char kUpperRow[] = "qwertyuiop";' in visuals and
            'constexpr char kLowerRow[] = "asdfghjkl";' in visuals,
            "both physical note rows must remain represented")
    require("tinyGlyph" in visuals and "gfx.fillRect(cursorX + column" in visuals,
            "compact note labels must remain immediate-mode and allocation-free")


def test_workflow_local_page_navigation() -> None:
    workflow = (ROOT / "src/ui/workflow_mode.h").read_text(encoding="utf-8")
    display = (ROOT / "src/ui/miniacid_display.cpp").read_text(encoding="utf-8")
    display_h = (ROOT / "src/ui/miniacid_display.h").read_text(encoding="utf-8")
    launcher = (ROOT / "src/ui/workspace_launcher_overlay.h").read_text(encoding="utf-8")
    feel = (ROOT / "src/ui/pages/feel_page.cpp").read_text(encoding="utf-8")

    for mode in ("Perform", "Generate", "Hub", "Song", "Settings"):
        require(f"WorkflowMode::{mode}" in workflow,
                f"missing top-level workflow: {mode}")
    require("constexpr int count = 5;" in workflow,
            "Fn+Tab must remain a bounded five-workflow ring")

    require("kPerform, kPlayer" in workflow,
            "PERFORM workflow must contain keyboard then MIDI Player")
    require("kGenre, kFeel," in workflow,
            "GENERATE must expose GENRE then FEEL")
    require("case WorkflowMode::Generate: return 2;" in workflow,
            "GENERATE workflow must have two fixed page addresses")
    generate_pages = workflow.split(
        "static constexpr int kGeneratePages[]", 1
    )[1].split("};", 1)[0]
    require("kTexture" not in generate_pages and "kGeneration" not in generate_pages,
            "retired GENERATION/TEXTURE ids must not return to normal navigation")
    require("if (page == kTexture || page == kGeneration) return kFeel;" in workflow and
            "case Workspace::Texture:" in workflow and
            "case Workspace::Generation:" in workflow,
            "legacy GENERATION/TEXTURE addresses must redirect to FEEL")

    require("kPattern, kSynthA, kSynthB, kDx, kDrums" in workflow,
            "HUB workflow must expose overview, synth A/B, DX and drums")
    require("case WorkflowMode::Hub: return 5;" in workflow,
            "HUB workflow must have five fixed page addresses")
    hub_pages = workflow.split(
        "static constexpr int kHubPages[]", 1
    )[1].split("};", 1)[0]
    require("kSynthAParameters" not in hub_pages and
            "kSynthBParameters" not in hub_pages,
            "retired standalone synth SOUND ids must not return to HUB navigation")
    require("if (page == kSynthAParameters) return kSynthA;" in workflow and
            "if (page == kSynthBParameters) return kSynthB;" in workflow,
            "legacy synth SOUND addresses must redirect to their owning synth pages")
    require("static constexpr int kSongPages[]" in workflow and
            "kArrange, kPhrase" in workflow and
            "case WorkflowMode::Song: return 3;" in workflow and
            "case WorkflowMode::Song: return kSongPages[index];" in workflow and
            "return pageAt(mode, 0);" in workflow,
            "SONG must open the arranger and retain Phrase as its second page,"
            " with Phrase Core as a third, separately reachable page (PHW-P1)")
    require("static constexpr int kSettingsPages[]" in workflow and
            "kProject" in workflow and
            "case WorkflowMode::Settings: return 1;" in workflow and
            "case WorkflowMode::Settings: return kSettingsPages[index];" in workflow,
            "SETTINGS must contain only project/setup after FEEL moved to GENERATE")

    require("#include <M5Cardputer.h>" in workflow and
            "M5Cardputer.Keyboard.keysState().fn" in workflow,
            "hardware workflow navigation must read the physical Fn state")
    session = (ROOT / "src/state/ui_session_state.h").read_text(encoding="utf-8")
    require("workflowNavigationTarget" in session and
            "rememberedAdjacentWorkflowPage" in session,
            "workflow changes must resolve through per-workflow page memory")
    require("case SessionWorkflow::Generate: return 2;" in session and
            "case SessionWorkflow::Hub: return 5;" in session,
            "persisted workflow navigation must match the visible page rings")
    require("void switchWorkflow_(int direction);" in display_h and
            "rememberedAdjacentWorkflowPage" in display and
            display.count("switchWorkflow_(") >= 6,
            "Fn+Tab and Fn brackets must share one remembered-page route")
    require("pageForMode(\n                WorkflowPages::nextMode" not in display,
            "workflow switches must not reset to the first page")

    page_dispatch = display.index("currentPage->handleEvent(event)")
    fn_left = display.index("event.meta && (event.key == '['")
    fn_right = display.index("event.meta && (event.key == ']'")
    brackets = display.index("if (event.key == ']')", page_dispatch)
    require(fn_left < page_dispatch and fn_right < page_dispatch,
            "Fn brackets must bypass page-local first refusal")
    require(page_dispatch < brackets,
            "plain brackets must still give local editors first refusal")
    require("UIInput::navCode(event)" in feel and
            "nav == GROOVEPUTER_UP" in feel and
            "moveFocus(-1)" in feel and
            "nav == GROOVEPUTER_DOWN" in feel and
            "moveFocus(1)" in feel and
            "FocusRow::Swing" in feel and "FocusRow::TimingHumanize" in feel and
            "FocusRow::VelocityHumanize" in feel,
            "FEEL must navigate timing/velocity rows through the current Up/Down route")

    require('GroovePuterPlatform::generationMode() == GroovePuterPlatform::GenerationMode::Off' in launcher
            and '? "GENERATE [OFF]" : "GENERATE [A4]"' in launcher,
            "launcher must identify the actual device generation setting")
    for label in ("PERFORM", "HUB", "SONG", "SETTINGS", "HELP"):
        require(f'return "{label}";' in launcher,
                f"launcher must expose workflow label: {label}")
    require("L/R PAGE" in launcher and "PAGE %d/%d" in launcher,
            "launcher must preview pages inside each workflow")
    require("FN+[ ] WORKFLOW" in launcher and "[ ] PAGE" in launcher,
            "launcher must explain the two navigation levels")
    require("GROOVEPUTER / NAV R3" in launcher and
            "MEM %d %d %d %d %d" in launcher,
            "hardware retest must expose build revision and workflow memory")


def main() -> None:
    test_theme_selection()
    test_perform_piano_key_shapes()
    test_workflow_local_page_navigation()
    print("theme + workflow navigation source regressions: OK")


if __name__ == "__main__":
    main()
