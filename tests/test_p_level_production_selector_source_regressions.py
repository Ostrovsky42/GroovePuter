from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
STATE = (ROOT / "src/state/generation_request_state.h").read_text(encoding="utf-8")
BRIDGE = (
    ROOT / "src/generation/migration/strong_rhythm_live_bridge.cpp"
).read_text(encoding="utf-8")
QUANTIZED = (
    ROOT / "src/generation/migration/quantized_generation_commit_impl.h"
).read_text(encoding="utf-8")
GENRE_MANAGER = (ROOT / "src/dsp/genre_manager.h").read_text(encoding="utf-8")
ENGINE = (ROOT / "src/dsp/miniacid_engine.cpp").read_text(encoding="utf-8")
GENRE = (ROOT / "src/ui/pages/genre_page.cpp").read_text(encoding="utf-8")
FEEL = (ROOT / "src/ui/pages/feel_page.cpp").read_text(encoding="utf-8")
DRUM = (ROOT / "src/ui/pages/drum_sequencer_page.cpp").read_text(encoding="utf-8")
DRUM_LEGACY = (
    ROOT / "src/ui/pages/drum_sequencer_page_legacy.h"
).read_text(encoding="utf-8")
PATTERN = (ROOT / "src/ui/pages/pattern_edit_page.cpp").read_text(encoding="utf-8")


def require(text: str, needle: str, message: str) -> None:
    if needle not in text:
        raise AssertionError(message)


def function_body(text: str, signature: str, next_signature: str) -> str:
    require(text, signature, f"missing function boundary: {signature}")
    body = text.split(signature, 1)[1]
    if next_signature in body:
        body = body.split(next_signature, 1)[0]
    return body


def without_line_comments(text: str) -> str:
    return "\n".join(line.split("//", 1)[0] for line in text.splitlines())


# P-level has one runtime/session owner. P3 is the default so a fresh TAKE is
# developable with D (P0_MUSICAL_PLAY_SPEC section 2.4).
for needle in (
    "kDefaultGenerationLevel =\n    GroovePuterRhythm::RealizationLevel::P3Transformation;",
    "static GroovePuterRhythm::RealizationLevel level = kDefaultGenerationLevel;",
    "currentGenerationLevel()",
    "cycleGenerationLevel(int direction = 1)",
    "generationLevelCode(",
    'return "P1";',
    'return "P2";',
    'return "P3";',
    'return "P1 CANON";',
    'return "P2 VAR";',
    'return "P3 TRANS";',
    "Persistence is deliberately deferred",
):
    require(STATE, needle, f"P-level request owner changed: {needle}")

# F-07 shares the same runtime/session owner but not the same axis. The table is
# a bounded, allocation-free history cache: capacity may forget an old tuple but
# must never reject a newly accepted generation request.
for needle in (
    "GenerationAttemptStatus",
    "GenerationAttemptAllocation",
    "GenerationAttemptStatus::InvalidTuple",
    "kGenerationAttemptCapacity = 64",
    "generation attempt table memory contract",
    "allocateGenerationAttempt(",
    "resetGenerationAttemptState()",
    "attemptVictimStorage()",
    "GenerationAttemptEntry entries[kGenerationAttemptCapacity]{}",
    "return {GenerationAttemptStatus::Ok, 0};",
):
    require(STATE, needle, f"reroll request owner changed: {needle}")
for forbidden in (
    "GenerationAttemptStatus::TableFull",
    "GenerationAttemptStatus::OrdinalExhausted",
):
    if forbidden in STATE:
        raise AssertionError(f"reroll history capacity became a generation failure again: {forbidden}")
state_code = without_line_comments(STATE)
for forbidden in (
    "Preferences",
    "putUChar",
    "putBytes",
    "gp-generation",
    "std::vector",
    "std::map",
    "unordered_map",
    "new ",
    "malloc(",
):
    if forbidden in state_code:
        raise AssertionError(f"generation request state gained persistence/heap: {forbidden}")

# The generic live bridge consumes the one shared P-level and allocates an
# attempt only for callers that did not already accept it in the quantized owner.
for needle in (
    "context.level = GroovePuterState::currentGenerationLevel();",
    "assignGenerationAttempt(scene.genre, context",
    "GroovePuterState::allocateGenerationAttempt(",
    "context.generationAttemptOrdinal = allocation.ordinal;",
    "result.level = baseContext.level;",
    "request.level = baseContext.level;",
    "context.level,",
    '"[PHRASE-PROBE] status=%s level=%s',
    "GroovePuterState::generationLevelCode(result.level)",
):
    require(BRIDGE, needle, f"P-level/reroll live bridge contract changed: {needle}")

# The fixed P2/P3 values in runSubtractiveRuntimeProbe are deliberate capability
# benchmarks. They are not the current production request level and must not be
# generalized into a second selector.
require(
    BRIDGE,
    "reduction.level = RealizationLevel::P2Variation;",
    "P2 reduction benchmark disappeared",
)
require(
    BRIDGE,
    "broken.level = RealizationLevel::P3Transformation;",
    "P3 break benchmark disappeared",
)

# P remains reachable from both GENERATE pages and the main DRUMS grid through
# the same session owner. The internal P1/P2/P3 contract is projected to the
# musician as STYLE; Cardputer may deliver a printable key or only scancode.
for name, source in (("GENRE", GENRE), ("FEEL", FEEL), ("DRUMS", DRUM)):
    require(
        source,
        "GroovePuterState::cycleGenerationLevel()",
        f"{name} no longer cycles the shared P-level",
    )
    require(
        source,
        "GroovePuterState::generationStyleName(level)",
        f"{name} no longer projects the selected realization as STYLE",
    )
    require(
        source,
        "GROOVEPUTER_P",
        f"{name} no longer recognizes scancode-only P",
    )
    if "GroovePuterState::generationLevelShortName(level)" in source:
        raise AssertionError(f"{name} leaks the internal P-level to the musician")
    if "CONTINUE: Ctrl+Alt+G" in source:
        raise AssertionError(f"{name} still treats plain P as continuation")

require(FEEL, "P:STYLE", "FEEL footer no longer exposes STYLE control")
if "P:LEVEL" in FEEL:
    raise AssertionError("FEEL footer exposes internal P-level vocabulary")

# Existing generation ownership remains separate: normal generation is G,
# phrase audition is Ctrl+Alt+G, and CHAOS stays outside P1/P2/P3/reroll.
# UI-P5 deliberately retires the standalone REROLL/REPEAT G affordance: reroll
# semantics stay internal to the canonical G generation boundary.
require(GENRE, "applyCurrent(true);", "GENRE G production route disappeared")
for retired_affordance in ('"REROLL"', '"REPEAT G"'):
    if retired_affordance in GENRE:
        raise AssertionError(
            f"standalone reroll UI affordance must stay retired: {retired_affordance}")
require(
    DRUM,
    "regenerateDrumsWithStrongRhythmMigration",
    "DRUMS G production route disappeared",
)
require(
    DRUM,
    "regeneratePhraseAuditionWithProbe",
    "Ctrl+Alt+G phrase audition route disappeared",
)
require(
    DRUM_LEGACY,
    "mini_acid_.randomizeDrumPatternChaos();",
    "Alt+G CHAOS route disappeared",
)
if "cycleGenerationLevel" in DRUM_LEGACY:
    raise AssertionError("legacy Ctrl/Alt+G handler became a second P-level owner")

# STEPS generation must not stop/restart transport or hold AudioMutationGate
# while preparing the next bar. Entering JAM explicitly starts playback.
apply_current = function_body(GENRE, "void GenrePage::applyCurrent(", "\n}\n")
generate_from_g = function_body(GENRE, "bool GenrePage::generateFromG(", "\n}\n")
for needle in (
    "regenerateWithQuantizedCommit(",
    "if (doRegenerate && mini_acid_.isPlaying())",
    "AudioTask keeps rendering the current bar",
    'resultLabel = "STEPS -> NEXT BAR";',
):
    require(apply_current, needle, f"GENRE quantized route changed: {needle}")
# SONG JAM explicitly starts a newly prepared draft on entry. Allow that
# guarded call only, never a transport change from the generation path.
on_enter = function_body(GENRE, "void GenrePage::onEnter(int context) {",
                         "void GenrePage::onExit() {")
require(" ".join(on_enter.split()),
        "if (jam) { generateDraft(); if (ui.take_session_.active) { "
        "ui.jam = true; withAudioGuard([&] { mini_acid_.start(); }); } return; }",
        "SONG JAM must start only after a draft becomes active")
if ("mini_acid_.stop();" in GENRE or GENRE.count("mini_acid_.start();") != 1
        or "mini_acid_.start();" in apply_current + generate_from_g):
    raise AssertionError("GENRE generation reintroduced transport stop/restart")

playing_branch = apply_current.split(
    "if (doRegenerate && mini_acid_.isPlaying())", 1
)[1].split("} else {", 1)[0]
if "withAudioGuard" in playing_branch:
    raise AssertionError("PLAY generation still pauses AudioTask through AudioGuard")

require(PATTERN, "regenerateSynthWithQuantizedCommit(",
        "SYNTH G lost the Genre-aware synth-only owner")

# Pending publication remains a fixed-size double buffer. Repeated G may reclaim
# Ready (newest intent); attempt identity is assigned before preparation and is
# carried by the request even if that publication is later cancelled/superseded.
for needle in (
    "inline PendingGeneration g_slots[2]{};",
    "SlotState::Writing",
    "SlotState::Ready",
    "SlotState::Reading",
    "g_publishedSlot.exchange(-1, std::memory_order_acq_rel)",
    "WriteLease acquireWriteLease()",
    "lease.hasPreviousPending",
    "publishWriteSlot(lease.slot);",
    "targetStillActive(scenes, target)",
    "targetStillActive(scenes, pending.target)",
    "setPendingCommitHook(&commitQuantizedGenerationAtBarStart)",
    "QuantizedGenerationResult::PendingNextBar",
    "QuantizedGenerationResult::CommittedNow",
    "QuantizedGenerationResult::AttemptUnavailable",
    "allocateAttemptFor(requestedGenre, requestLevel, target, attemptOrdinal)",
):
    require(QUANTIZED, needle, f"lock-free quantized/reroll contract changed: {needle}")

# PLAY preparation must be scratch-only and receive the already accepted
# P-level/attempt. It must not mutate live Scene/DSP before publication.
prepare = function_body(
    QUANTIZED,
    "inline bool preparePlayingCandidate(",
    "}  // namespace QuantizedGenerationDetail",
)
for needle in (
    "RealizationLevel requestLevel",
    "uint32_t generationAttemptOrdinal",
    "AtlasRuntime::applyRecipe(",
    "GrooveboxModeManager scratchMode(engine);",
    "scratchMode.setModeLocal(requestedMode);",
    "scratchMode.setGenerationSeed(engine.modeManager().generationSeed());",
    "scratchMode.generatePattern(",
    "scratchMode.generateDrumPattern(",
    "context.level = requestLevel;",
    "context.generationAttemptOrdinal = generationAttemptOrdinal;",
    "migrateStrongRhythmMaterial(",
):
    require(prepare, needle, f"PLAY scratch request lost: {needle}")
for forbidden in (
    "scene.genre =",
    "engine.setGrooveboxMode(",
    "engine.setBpm(",
    "editCurrentSynthPattern(",
    "editCurrentDrumPattern(",
    "allocateGenerationAttempt(",
    "regenerateWithStrongRhythmMigration(",
):
    if forbidden in prepare:
        raise AssertionError(f"PLAY preparation mutates/reallocates request: {forbidden}")

# STOP remains immediate but now allocates before the first live mutation and
# performs migration directly with that exact ordinal to avoid double allocation.
stop = QUANTIZED.split("if (!engine.isPlaying())", 1)[1].split(
    "// PLAY preparation", 1
)[0]
for needle in (
    "allocateAttemptFor(requestedGenre, requestLevel, target, attemptOrdinal)",
    "scene.genre = requestedGenre;",
    "engine.regeneratePatternsWithGenre();",
    "context.level = requestLevel;",
    "context.generationAttemptOrdinal = attemptOrdinal;",
    "migrateStrongRhythmMaterial(",
):
    require(stop, needle, f"STOP immediate/reroll contract changed: {needle}")
if "regenerateWithStrongRhythmMigration(engine);" in stop:
    raise AssertionError("STOP double-allocates accepted reroll through live bridge")

# Heavy generation must never run from audio BAR_START. Commit serial is allowed
# only as publication telemetry; it must never be consumed by generation RNG.
require(
    ENGINE,
    "if (genreManager_.commitPendingRecipe()) {",
    "real BAR_START commit hook disappeared",
)
require(
    GENRE_MANAGER,
    "if (pendingCommitHook_ != nullptr) pendingCommitHook_(scenes_);",
    "Genre BAR_START compatibility hook no longer invokes pending commit",
)
require(
    GENRE_MANAGER,
    "return false;",
    "BAR_START hook may fall through into heavy audio-thread generation",
)

commit = function_body(
    QUANTIZED,
    "inline bool commitQuantizedGenerationAtBarStart(",
    "inline QuantizedGenerationResult regenerateWithQuantizedCommit(",
)
for forbidden in (
    "AtlasRuntime::applyRecipe(",
    "generatePattern(",
    "generateDrumPattern(",
    "migrateStrongRhythmMaterial(",
    "allocateGenerationAttempt(",
    "regenerateWithStrongRhythmMigration(",
):
    if forbidden in commit:
        raise AssertionError(f"BAR_START performs heavy generation/request allocation: {forbidden}")

for forbidden in ("std::vector", "std::string", "new ", "malloc(", "calloc("):
    if forbidden in QUANTIZED:
        raise AssertionError(
            f"quantized generation pending state is no longer allocation-free: {forbidden}"
        )

require(
    QUANTIZED,
    "GroovePuterState::markSceneMutated();",
    "successful BAR_START commit no longer publishes Scene revision",
)

if "g_commitSerial" in STATE:
    raise AssertionError("generation request state must not depend on commit serial")
if "morph_amount_" in GENRE:
    raise AssertionError("retired MORPH UI must not remain in GENRE body")
if "FocusRow::Morph" in GENRE:
    raise AssertionError("retired MORPH focus row must not remain in GENRE body")

print("P-level + bounded reroll + lock-free quantized generation regressions: OK")
