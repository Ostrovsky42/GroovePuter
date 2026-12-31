#!/usr/bin/env python3
from pathlib import Path
import re
import struct

ROOT = Path(__file__).resolve().parents[1]
VERSION = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
assert re.fullmatch(r"0\.9\.78-rc\.[1-9][0-9]*", VERSION)
# The published Instrument Polish guide and original captures retain their
# actual version. The current DX manual, key map and build use VERSION.
PREVIEW = "0.9.78-dev"
SCREENSHOTS = ROOT / "docs/screenshots" / PREVIEW
CURRENT = ROOT / "docs/screenshots" / VERSION

help_content = (ROOT / "src/ui/global_help_content.h").read_text()
overlay = (ROOT / "src/ui/global_help_overlay.h").read_text()
display = (ROOT / "src/ui/miniacid_display.cpp").read_text()
smf = (ROOT / "src/ui/pages/smf_player_page_structural.cpp").read_text()
drum = (ROOT / "src/ui/pages/drum_sequencer_page.cpp").read_text()
drum_legacy = (ROOT / "src/ui/pages/drum_sequencer_page_legacy.h").read_text()
genre_page = (ROOT / "src/ui/pages/genre_page.cpp").read_text()
workflow = (ROOT / "src/ui/workflow_mode.h").read_text()
readme = (ROOT / "README.md").read_text()
manual = (ROOT / "MANUAL.md").read_text()
keys = (ROOT / "src/ui/docs/keys.md").read_text()
docs_index = (ROOT / "docs/README.md").read_text()
quickstart_path = ROOT / "docs/user/QUICKSTART.md"
quickstart_ru_path = ROOT / "docs/user/QUICKSTART.ru.md"
groove_lab = (ROOT / "docs/GROOVE_LAB.md").read_text()
release = (ROOT / "docs/releases/0_9_1_RELEASE.md").read_text()
integration = (
    ROOT / "docs/stages/INTEGRATED_GENERATE_PHRASE_ACCEPTANCE.md"
).read_text()

# Existing on-device help routing remains intact.
assert '"Alt+H       Toggle this help"' in help_content
assert "Ctrl+H" not in help_content
assert '"HELP: %s  ESC/ALT+H"' in overlay
assert "event.alt && (event.key == 'h' || event.key == 'H')" in overlay
assert "event.ctrl || event.alt" not in overlay

alt_h_handler = re.search(
    r"if \(event\.alt && \(event\.key == 'h'.*?return true;\n\s*}",
    display,
    re.S,
)
assert alt_h_handler, "Alt+H global handler missing"
# Alt+H opens the help of the current page, at that page's own section.
assert "openPageHelp_()" in alt_h_handler.group(0)
open_page_help = re.search(r"void MiniAcidDisplay::openPageHelp_\(\) \{.*?\n\}", display, re.S)
assert open_page_help, "openPageHelp_ missing"
assert "setPageContext(page_index_)" in open_page_help.group(0)
assert "helpAnchor()" in open_page_help.group(0)

for page_constant in (
    "kGenre", "kSynthA", "kSynthB", "kSynthAParameters",
    "kSynthBParameters", "kDx", "kDrums", "kArrange", "kPhrase", "kPattern",
    "kTexture", "kFeel", "kProject", "kGeneration", "kPerform", "kPlayer",
):
    assert f"WorkflowPages::{page_constant}" in help_content

assert "Alt+H remains reserved for page-aware help" in smf
assert "Ctrl+H" not in smf
assert "drawDrumInputLockedFooter" in drum
assert '"ARROWS:GRID Q-I:PAT"' in drum
assert '"C1/2:BANK Alt[]:PAGE"' in drum
assert '"OPT:RHYTHMS Q-I:PAT B:BANK"' in drum_legacy
assert '"DRUM Alt[]:PG"' in drum_legacy
assert '"REF         Mutable pattern references"' in help_content

# Runtime workflow truth: 13 active pages. GENERATE still has two top-level
# pages, GENRE and FEEL. The 0.9.18 GEN 2/3 surface is a local panel inside
# GenrePage, not a third WorkflowPages page. Generation/Texture and standalone
# SOUND ids remain persisted compatibility aliases, not live pages.
assert "case WorkflowMode::Perform: return 2;" in workflow
assert "case WorkflowMode::Generate: return 2;" in workflow
assert "case WorkflowMode::Hub: return 5;" in workflow
assert "case WorkflowMode::Song: return 3;" in workflow
assert "case WorkflowMode::Settings: return 1;" in workflow
assert "if (page == kTexture || page == kGeneration) return kFeel;" in workflow
assert "if (page == kSynthAParameters) return kSynthA;" in workflow
assert "if (page == kSynthBParameters) return kSynthB;" in workflow
assert "kGenre, kFeel" in workflow
assert "kPattern, kSynthA, kSynthB, kDx, kDrums" in workflow
assert "panel_ = Panel::Gen;" in genre_page
assert "requestPageTransition(WorkflowPages::kFeel);" in genre_page
assert '"GEN 2/3"' in genre_page

# Keep the Instrument Polish pre-release distinct from the stable package.
assert readme.startswith("# GroovePuter\n")
assert "M5Stack Cardputer ADV" in readme
assert f"Standalone candidate · {VERSION}" in readme
assert f"## Build and test {VERSION}" in readme
assert 'export GROOVEPUTER_BUILD_VERSION="$(cat VERSION)"' in readme
assert f"Instrument Polish · {PREVIEW}" in readme
assert f"Project DX · {VERSION}" in (ROOT / "keys_sheet.md").read_text()
assert f"## {VERSION} " in (ROOT / "docs/testing/DX_MIDI_11.ru.md").read_text()
assert "docs/releases/INSTRUMENT_POLISH.md" in readme
assert "v0.9.16" in readme
assert "v0.9.38" in readme
assert "releases/tag/v0.9.38" in readme
assert "v0.9.16 — Foundation Freeze** remains the latest packaged" not in readme
assert "docs/user/QUICKSTART.md" in readme
assert "active **0.9.17" not in readme
assert "0.9.14 / 0.9.15 public-beta candidate" not in readme
assert "docs/README.md" in readme
assert "docs/PRODUCT_POSITIONING.md" in readme
assert "GENRE != FEEL != SOUND" in readme
assert "Fn+M      workspace launcher" in readme
assert re.search(r"v0\.9\.38.*(?:stable|latest published)|(?:stable|latest packaged).*v0\.9\.38",
                 readme, re.I), "README must identify the stable v0.9.38 package"
assert "GEN is the optional middle page" not in readme
assert "INPUT 2/3" in readme and "Generation" in readme and "OFF" in readme
assert "two workflow pages" in readme

quickstart = quickstart_path.read_text()
quickstart_ru = quickstart_ru_path.read_text()
assert quickstart.startswith("# GroovePuter — First Five Minutes")
assert "(QUICKSTART.ru.md)" in quickstart and "(QUICKSTART.md)" in quickstart_ru
for guide in (quickstart, quickstart_ru):
    assert f"v{VERSION}" in guide and "(../../MANUAL.md)" in guide
    for action in ("Space", "Fn+M", "Ctrl+B", "D", "Ctrl+Z", "Ctrl+Y", "Ctrl+U", "Fn+7", "Z", "V", "Alt+H", "Alt+V", "Alt+0", "Alt+Enter"):
        assert f"`{action}`" in guide, action
    for internal_term in ("provenance", "lineage", "MaterialVersion", "ReferenceRole"):
        assert internal_term not in guide, internal_term
    # Protect the open project before New. Keep Working edits before reloading.
    warning = guide.index("NAME USED: ENTER REPLACES")
    assert "`Esc`" in guide[warning:guide.index("**New**")]
    assert "`Alt+Enter`" in guide[guide.index("WORKING UNSAVED"):guide.index("**Load Scene**")]
    assert guide.index("**Load Scene**") < guide.index("**Export MIDI**")
    assert "/grooveputer/midi/" in guide
    for label in ("INPUT 2/3", "TO MELODY", "Generation", "OFF", "COUNT IN", "MUTE", "ATLAS 4"):
        assert label in guide, label
    assert "DEVELOP" not in guide and "Press `G`" not in guide

assert f"DX hardware candidate · v{VERSION}" in docs_index
assert f"v{PREVIEW}" in docs_index and "PDF" in docs_index
for target in ("user/QUICKSTART.md", "user/QUICKSTART.ru.md", "../MANUAL.md",
               "../src/ui/docs/keys.md", "releases/INSTRUMENT_POLISH.md"):
    assert f"({target})" in docs_index and (ROOT / "docs" / target).is_file(), target
assert "releases/tag/v0.9.38" in docs_index and "stable" in docs_index
assert "blob/v0.9.38/docs/user/QUICKSTART.md" in docs_index
assert "(releases/0_9_38_RELEASE.md)" in docs_index
assert "(tests/SONG_JAM_CARDPUTER_ADV.md)" in docs_index
assert "(docs/tests/SONG_JAM_CARDPUTER_ADV.md)" in manual
assert (ROOT / "docs/tests/SONG_JAM_CARDPUTER_ADV.md").is_file()
assert "older 0.9.1-era manual" not in docs_index

assert manual.startswith(f"# GroovePuter Manual — v{VERSION}\n")
assert "(docs/user/QUICKSTART.md)" in manual and "(docs/user/QUICKSTART.ru.md)" in manual
assert "(docs/releases/INSTRUMENT_POLISH.md)" in manual
assert "(docs/releases/0_9_38_RELEASE.md#" in manual
assert "NAME USED: ENTER REPLACES" in manual and "Save As" in manual
assert "WORKING UNSAVED" in manual and "AUTOSAVE FAILED / CHECK SD" in manual
assert "GENERATE: GENRE -> FEEL" in manual
assert "GRAB LENGTH" in manual and "Generation" in manual
assert "SONG:     SONG -> MATERIAL -> MATERIAL BANK" in manual
assert "Ctrl+U" in manual and "Ctrl+Y" in manual
assert "`Alt+Enter` / `Ctrl+Enter`: ACCEPT" in manual
assert "Pattern or Melody" in manual
assert "GENERATION -> FEEL" in manual
assert "TEXTURE    -> FEEL" in manual
assert "A current navigation defect worth knowing" not in manual
assert "Alt+V` through legacy page id 11" not in manual
assert "`Alt+V` opens GENRE" in manual
assert "GENRE 1/2" not in manual
assert "FEEL 2/2" not in manual
assert "### GENRE 1/3" in manual
assert "### INPUT 2/3" in manual
assert "### FEEL 3/3" in manual
assert "### FORM" in manual
assert "GRAB" in manual

# Hard-global ownership is part of the key truth. Alt+V is the accepted direct
# GENRE shortcut in current runtime; Alt+X remains LiveMix before page dispatch.
alt_v_handler = re.search(
    r"if \(event\.alt && \(event\.key == 'v'.*?return true;\n\s*}",
    display,
    re.S,
)
assert alt_v_handler, "Alt+V global handler missing"
assert "goToPage(WorkflowPages::kGenre);" in alt_v_handler.group(0)
assert "kGeneration = 11" in workflow
assert "if (page == kTexture || page == kGeneration) return kFeel;" in workflow
assert "Alt+V` is **not** a reachable Synth CONNECT shortcut" in manual
assert "Alt+X` is **not** a reachable Synth DISCARD shortcut" in manual

# Alt+X is hard-global LiveMix before page dispatch. The key map must not claim
# it as Synth DISCARD, while Alt+Backspace remains the documented reachable path.
assert "LiveMix: ON" in display and "event.alt && (event.key == 'x'" in display
assert "| `Alt+Backspace` / `Alt+X` | Discard working edits" not in keys
assert "| `Alt+Backspace` | Discard working edits to accepted material |" in keys
assert "`Alt+X` is reserved globally for LiveMix" in keys

# Canonical key map: current version plus beginner constitution and full expert reference.
assert keys.startswith(f"# GroovePuter Key Map — Cardputer ADV · v{VERSION}\n")
assert "HIT TIMING READ ONLY" in keys and "TIMING (starts ON)" not in keys
for current in (manual, keys):
    assert "`Alt+O`" in current and "local TB-303" in current
    assert "DX has no local audio" not in current
    assert "Length" in current and "AUTO" in current and "`R` on Execute" in current
assert "## First Five Minutes" in keys
for expected in (
    "`Space`",
    "`Fn+M`",
    "`Ctrl+B`", "`Ctrl+Y`", "INPUT 2/3",
    "`D`",
    "`Ctrl+Z`",
    "`Alt+H`",
):
    assert expected in keys
assert "| `Alt+V` | GENRE |" in keys
assert "GENERATE: GENRE -> FEEL" in keys
assert "GRAB LENGTH" in keys
assert "MATERIAL BANK keeps `D` as derive" in keys
assert "slot's saved descriptor selects" in keys
assert "## GENRE 1/3" in keys
assert "## INPUT 2/3" in keys
assert "## FEEL 3/3" in keys
assert "## MATERIAL BANK" in keys
assert "## GENERATION 3/3" not in keys
assert "PAUSE MIDI FIRST" not in keys

# Test the current routes explicitly. The earlier GEN/TAKE help applied only
# to the legacy generator. It must not leak into this firmware.
for doc in (manual, keys):
    for label in ("`Ctrl+B`", "`Alt+J`", "`Ctrl+X`", "PAIR", "Ctrl+Y", "Ctrl+U", "ATLAS 4", "COUNT IN"):
        assert label in doc, label
    for retired in ("HOUSE 8B: SET 4B P3, G THEN D", "Generate the thing you are looking at",
                    "DX assignment. Use", "DEVELOP fresh TAKE", "GENRE with TARGET TAKE"):
        assert retired not in doc, retired
assert '"Fn+M        Workspace launcher"' in help_content
assert '"Alt+V       GENRE"' in help_content
assert '"Alt+V       FEEL (legacy)"' not in help_content
assert '"Alt+V       Groove Lab"' not in help_content
assert '"--- INPUT 2/3 (Tab) ---"' in help_content and '"INPUT 2/3"' in genre_page
assert '"C           Capture loop in PATTERN"' in help_content
assert '"R           Make room / reuse"' in help_content
assert "G:GEN Alt+G:ALL" not in (ROOT / "src/ui/global_help_content.h").read_text()

assert groove_lab.startswith("# Groove Lab — Historical Page Note")
assert "Mode Page is retired" in groove_lab

assert release.startswith("# GroovePuter 0.9.1 — Release Record")
assert "170bbe1407daf37621949301a34a5ec345844b24" in release
assert "4cd8244b091e748ddf93819a03c051d978e01266" in release
assert "## Runtime freeze" in release
assert "## Hardware acceptance" in release
assert "## Known deferred" in release

# Historical integrated Phrase acceptance remains reproducible evidence.
for expected in (
    "## Purpose",
    "## Hardware list",
    "## Wiring",
    "## Build and flash",
    "## Expected behavior",
    "## Troubleshooting",
    "## Acceptance checklist",
    "REF MUTABLE refresh",
    "Alt+W",
):
    assert expected in integration

def png_size(path):
    assert path.is_file(), f"Missing screenshot: {path}"
    with path.open("rb") as image:
        header = image.read(24)
    assert header[:8] == b"\x89PNG\r\n\x1a\n" and header[12:16] == b"IHDR", path
    return struct.unpack(">II", header[16:24])


# Check the images readers actually open. Resolve each link relative to the
# document, including the thumbnail target in linked image pairs.
for path, text in ((ROOT / "MANUAL.md", manual), (quickstart_path, quickstart),
                   (quickstart_ru_path, quickstart_ru)):
    assert "0.9.58" not in text, f"Stale screenshot version in {path}"
    links = set(re.findall(r"!\[[^\]\n]*\]\(([^)\s]+)\)", text))
    assert links, f"No screenshots in {path}"
    links.update(re.findall(r"\]\(([^)\s]+\.png)\)", text))
    for link in links:
        image = (path.parent / link).resolve()
        assert image.parent in ({SCREENSHOTS, CURRENT} if text is manual else {CURRENT}), f"Wrong screenshot version in {path}: {link}"
        width, height = png_size(image)
        if image.name not in {"reaper-live.png", "reaper-import.png"}:
            assert width >= 240 and width % 240 == 0 and height == 135 * (width // 240), (
                image, width, height)

screens = ("genre", "overview", "synth", "drums", "song", "perform", "project")
for screen in screens:
    comparison = f"docs/screenshots/themes/{screen}-themes.svg"
    assert (ROOT / comparison).is_file()
    assert comparison in readme
    for theme in ("clean", "cyber"):
        name = f"docs/screenshots/themes/{screen}-{theme}.png"
        width, height = png_size(ROOT / name)
        assert (width, height) == (480, 270), (name, width, height)
        assert name in readme

assert "docs/screenshots/groove_lab.png" not in readme

print("global help source regressions passed")
