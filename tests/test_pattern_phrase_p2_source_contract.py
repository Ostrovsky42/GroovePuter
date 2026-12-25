#!/usr/bin/env python3
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def between(text: str, start: str, end: str) -> str:
    begin = text.index(start)
    finish = text.index(end, begin)
    return text[begin:finish]


header = read("src/dsp/miniacid_engine.h")
engine = read("src/dsp/miniacid_engine.cpp")
bank_header = read("src/phrase/runtime_pattern_event_bank.h")
pattern_header = read("src/ui/pages/pattern_edit_page.h")
pattern_page = read("src/ui/pages/pattern_edit_page.cpp")
pattern_legacy = read("src/ui/pages/pattern_edit_page_legacy.h")
synth_page = read("src/ui/pages/synth_sequencer_page.cpp")
display = read("src/ui/miniacid_display.cpp")
feel = read("src/ui/pages/feel_page.cpp")

# P2-S1: one compact prepared bank describes exactly the resident Pattern page.
# Page identity belongs to the bank itself; do not create a second shadow owner.
for required in (
    '"../phrase/runtime_pattern_event_bank.h"',
    "PhraseRuntime::RuntimePatternEventBank patternRuntimeBank_",
    "rebuildPatternRuntimeEventBank",
    "refreshPatternRuntimeEvents",
    "activePatternRuntimeEvents",
):
    require(required in header or required in engine,
            f"missing P2 prepared-source owner token: {required}")

for required in (
    "pageIdentity() const",
    "publishPageIdentity",
    "invalidatePageIdentity",
    "selectForPage",
):
    require(required in bank_header,
            f"compact Pattern bank lacks page-identity contract: {required}")

require("patternRuntimeBankPage_" not in header,
        "P2 must not duplicate compact-bank page identity in MiniAcid")
require("RuntimeSynthEventBuffer patternRuntime" not in header,
        "MiniAcid must not retain PHRASE-sized buffers per Pattern slot")
require("[kMaxPages]" not in between(
            header,
            "PhraseRuntime::RuntimePatternEventBank patternRuntimeBank_",
            "PatternEventQueueHandle patternEventQueue_"),
        "P2 prepared bank must describe one resident page, not all pages")

# Resident material identity comes from PatternPagingService. SceneManager page
# bookkeeping is deliberately excluded from this runtime bank contract.
rebuild = between(engine,
                  "bool MiniAcid::rebuildPatternRuntimeEventBank",
                  "bool MiniAcid::refreshPatternRuntimeEvents")
require("PatternPagingService::activePageIndex()" in rebuild,
        "prepared bank must derive page identity from resident paging material")
require("sceneManager_.currentPageIndex()" not in rebuild and
        "sceneManager().currentPageIndex()" not in rebuild,
        "SceneManager page bookkeeping must not choose runtime bank identity")
# The Song boundary prepares a non-resident page with the same helper, so the
# identity is stamped there, after every slot, and only then published.
prepare = between(engine,
                  "bool MiniAcid::preparePatternRuntimeEventBank",
                  "void MiniAcid::publishPatternRuntimeEventBank")
require(prepare.rstrip().endswith("return candidate.publishPageIdentity(page);\n}") and
        prepare.index("candidate.refresh(") < prepare.index("publishPageIdentity"),
        "complete resident bank must publish its page identity last")
require("urrentPageIndex()" not in prepare,
        "bank identity must come from the page the caller names")
require(rebuild.index("preparePatternRuntimeEventBank(") <
        rebuild.index("publishPatternRuntimeEventBank("),
        "a bank must be complete before it is published")

active = between(engine,
                 "const PhraseRuntime::RuntimePatternEventBuffer&\nMiniAcid::activePatternRuntimeEvents",
                 "void MiniAcid::")
require("selectForPage" in active,
        "runtime selection must fail closed on a bank/page mismatch")
require("currentPageIndex()" in active,
        "runtime selection must use MiniAcid published page identity")
require("sceneManager_.currentPageIndex()" not in active and
        "sceneManager().currentPageIndex()" not in active,
        "SceneManager divergence must not select runtime Pattern material")

# The projector is control-side only. AudioTask may select prepared data but may
# never project/copy mutable Pattern bytes into runtime form.
sequencer = between(engine,
                    "void MiniAcid::processSequencerEvents",
                    "void MiniAcid::generateAudioBuffer")
audio = between(engine,
                "void MiniAcid::generateAudioBuffer",
                "void MiniAcid::randomize303Pattern")
for block_name, block in (("sequencer", sequencer), ("audio", audio)):
    for forbidden in (
        "projectPatternToRuntimeEvents",
        "projectPatternToRuntimePatternEvents",
        "patternRuntimeBank_.refresh",
        "rebuildPatternRuntimeEventBank",
        "refreshPatternRuntimeEvents",
    ):
        require(forbidden not in block,
                f"AudioTask {block_name} performs control-side projection: {forbidden}")

# Manual Pattern COMMIT settles derived data inside the existing bounded owner.
manual_commit = between(pattern_header,
                        "PatternMutationResult commitPatternMutation",
                        "template <typename PrepareFn>\n  bool commitSongMutation")
require("restoreSynthPatternUndo(manager, prepared)" in manual_commit,
        "authoritative manual Pattern assignment disappeared")
require("refreshPatternRuntimeEvents" in manual_commit,
        "manual Pattern COMMIT does not settle its prepared runtime slot")
require(manual_commit.index("restoreSynthPatternUndo(manager, prepared)") <
        manual_commit.index("refreshPatternRuntimeEvents"),
        "runtime projection must refresh from committed Pattern truth")
require("audio_guard_(apply)" in manual_commit,
        "manual Pattern settlement must stay inside existing audio guard")

# Undo/Redo is another persistent Pattern mutation and must settle the same slot.
pattern_undo = between(pattern_legacy,
                       "case GROOVEPUTER_APP_EVENT_UNDO",
                       "default:\n        return false;")
require("exchangeSynthPatternUndo" in pattern_undo,
        "canonical Pattern Undo exchange disappeared")
require("refreshPatternRuntimeEvents" in pattern_undo,
        "Pattern Undo/Redo leaves prepared runtime data stale")
require(pattern_undo.index("exchangeSynthPatternUndo") <
        pattern_undo.index("refreshPatternRuntimeEvents"),
        "Pattern Undo must refresh from exchanged persistent truth")

compact_generation_undo = between(
    pattern_page,
    "if (owner.kind() == UndoKind::Generation &&\n        owner.payloadSize() == sizeof(SynthPatternUndoPayload))",
    "using GroovePuterUndo::PatternEdit::adjustFxParam")
require("exchangeSynthPatternUndo" in compact_generation_undo,
        "compact Generation Undo exchange disappeared")
require("refreshPatternRuntimeEvents" in compact_generation_undo,
        "compact Generation Undo leaves prepared runtime data stale")

# Plain G now has one NOTES child owner for STOP and PLAY. Runtime/cache
# behavior is tested by test_synth_generation_runtime; the parent must not
# resurrect the old stopped-only assignment that bypassed shared P.
require("isSynthGenerateKey" not in synth_page,
        "stopped-only Synth generation duplicate returned")
require("return MultiPage::handleEvent(ui_event);" in synth_page,
        "Synth page no longer delegates ordinary NOTES input")
require("regenerateSynthWithQuantizedCommit" in pattern_page,
        "NOTES child lost quantized synth generation ownership")

# Paging publication order is strict: everything that can fail happens first,
# outside the audio guard. Then one guarded exchange publishes
# resident Scene -> complete bank -> MiniAcid currentPage.
song_pages = read("src/audio/song_pages.h")
open_page = song_pages[song_pages.index("OpenResult open(MiniAcid& engine"):]
exchange = open_page[open_page.index("engine.captureSongGuests(target);"):]
order = ("savePageSnapshot(from, snapshot, generation)",
         "PatternPagingService::preparePage(target, ticket)",
         "engine.preparePatternRuntimeEventBank(*events, target, *staged)",
         "publishStagedPageRam(ticket, live)",
         "engine.publishPatternRuntimeEventBank(*events)",
         "engine.setCurrentPage(static_cast<int8_t>(target))")
positions = [open_page.index(token) for token in order]
require(positions == sorted(positions),
        "page opening order must be save -> read -> bank -> Scene -> bank publish -> page")
require("return OpenResult::" not in exchange[:exchange.index("done = true;")] and
        "PatternPagingService::savePage" not in exchange and
        "PatternPagingService::preparePage" not in exchange,
        "the guarded exchange must not touch storage")
for refusal in ("SaveFailed", "ReadFailed", "CreateFailed"):
    require(open_page.index(f"return OpenResult::{refusal};") <
            open_page.index("engine.setCurrentPage("),
            f"{refusal} must leave the open page and its bank unchanged")
require(open_page.count("engine.setCurrentPage(") == 1,
        "only a completed exchange may publish the page")
require("SongPages::open(" in display and "loadPage(" not in display,
        "the display must open pages through one path")

# Live FEEL swing changes playback timing today; refresh all prepared projections
# under the already-existing guard without adding FEEL semantics.
feel_adjust = between(feel,
                      "void FeelPage::adjustFocused",
                      "void FeelPage::applyPreset")
feel_preset = between(feel,
                      "void FeelPage::applyPreset",
                      "void FeelPage::draw")
for name, block in (("adjust", feel_adjust), ("preset", feel_preset)):
    require("rebuildPatternRuntimeEventBank" in block,
            f"live FEEL {name} does not refresh prepared timing projections")
    require("withAudioGuard" in block,
            f"live FEEL {name} projection refresh escaped existing audio guard")

print("P2 prepared-source ownership/publication contract: OK")
