#pragma once

#include "../../scenes.h"
#include "../state/generation_access.h"
#include "atlas_runtime.h"
#include "src/generation/tonal/scale_catalog.h"
#include "generated_phrase_p1r_materializer.h"
#include "mode_manager.h"
#include "phrase_generator.h"
#include "slot_reuse.h"
#include "src/state/generated_phrase_undo_payload.h"
#include "src/audio/pattern_paging.h"
#include "src/generation/migration/quantized_generation_commit.h"
#include "src/generation/migration/strong_rhythm_migration.h"
#include "src/generation/idiom/lead_register.h"
#include "src/generation/harmony/song_harmonic_state.h"
#include "src/generation/harmony/generated/corpus_prior_data.h"
#include "src/state/generated_phrase_recipe.h"
#include "src/state/take_reroll_session.h"
#include "src/state/generated_synth_a_origin.h"
#include "src/state/generation_request_state.h"
#include "src/state/generation_shape_state.h"
#include "src/state/material_slot_access.h"
#include "src/state/slot_content_token.h"
#include "src/state/scene_revision.h"
#include "src/state/undo_owner.h"

#include <algorithm>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace GeneratedPhraseSong {

enum class TakeRerollStatus : uint8_t {
  Applied = 0,
  NoOpenCells,
  InactiveSession,
  LegacyRoute,
  StaleUndo,
  TargetChanged,
  SharedSlot,
  ContextChanged,
  GraphStateUnavailable,
  NoVariation,
  DrumsFixed,
  PreparationFailed,
  CommitFailed,
  FollowingRows,
  TransposeFailed,
  NoSlots,
  RowOccupied,
  RowRange,
  StopFirst,
  IncompatibleRecipe,
};

constexpr int kMaxPreparedBars = 8;

enum class LifecycleStatus : uint8_t {
  Failed = 0,
  CommittedNow,
  PendingNextBar,
  Busy,
  TargetChanged,
  OutOfMemory,
};

struct Result {
  PhraseGenerator::PhraseResult phrase{};
  LifecycleStatus status = LifecycleStatus::Failed;
  GeneratedPhraseP1R::PreparationEvidence p1r{};

  explicit operator bool() const {
    return status == LifecycleStatus::CommittedNow ||
           status == LifecycleStatus::PendingNextBar;
  }
};

inline const char* statusText(const Result& result) {
  switch (result.status) {
    case LifecycleStatus::CommittedNow: return "PHRASE COMMITTED";
    case LifecycleStatus::PendingNextBar: return "PHRASE -> NEXT BAR";
    case LifecycleStatus::Busy: return "GENERATION BUSY";
    case LifecycleStatus::TargetChanged: return "PHRASE TARGET CHANGED";
    case LifecycleStatus::OutOfMemory: return "PHRASE PREPARE OOM";
    case LifecycleStatus::Failed:
      if (result.p1r.usedP1r) {
        return result.p1r.executionStatus ==
                       GroovePuterRhythm::PhraseExecutionStatus::Rejected
            ? "PHRASE LENGTH REJECTED"
            : "PHRASE EXEC FAILED";
      }
      return PhraseGenerator::errorText(result.phrase.error);
  }
  return "PHRASE ERROR";
}

// PMB-P1 bounded PREPARE: this is the compact plan PREPARE produces, and it
// deliberately holds NO 8-bar physical material array. PMB-A1/PMB-A2 proved
// (byte-level, host-tested, permanently regression-guarded) that every
// route's per-bar physical materialization is a pure, replayable function of
// this plan's fields, so PREPARE only needs to PROVE every bar will
// materialize (PREFLIGHT, one reused PhraseBar-sized scratch, discarded);
// COMMIT later replays the identical computation bar-by-bar and persists it
// immediately. See
// docs/contracts/0_9_9_PHRASE_PMB_P1_BOUNDED_PREPARE_COMMIT.md.
struct PreparedPhraseArrangement {
  PhraseGenerator::PhraseRequest request{};
  PhraseGenerator::PhraseResult result{};
  GroovePuterRhythm::QuantizedGenerationDetail::PatternTarget selectionTarget{};
  uint32_t baseRevision = 0;
  int16_t songSlot = -1;
  int16_t audibleSongRow = -1;
  int16_t firstLocalSlot = -1;
  int16_t legacyFlavor = 0;
  GroovePuterMaterial::MaterialIdReservation synthAReservation{};
  GeneratedPhraseP1R::PreparationEvidence p1r{};

  // Route + compact execution carrier, valid for the whole PREPARE->COMMIT
  // lifetime of one generate() call. Exactly one of the two shapes is used,
  // selected by useP1RRoute; genre is common to both (applyCurrentMigration
  // needs it on the legacy path).
  bool useP1RRoute = false;
  bool legacyAtlas = false;
  GenreRecipeId legacyRecipe = 0;
  GrooveboxMode legacyMappedMode = GrooveboxMode::Minimal;
  GroovePuterRhythm::PreparedPhraseExecution p1rExecution{};
  GenreSettings genre{};
  float legacyBpm = 0.0f;
  GenerativeParams legacyParams{};
  GenreBehavior legacyBehavior{};

  GroovePuterMaterial::MaterialId synthAId(uint8_t bar) const {
    return synthAReservation.idAt(bar);
  }
};

static_assert(std::is_trivially_copyable<GeneratedPhraseUndoPayload>::value,
              "generated Phrase Undo must remain fixed value state");
static_assert(sizeof(GeneratedPhraseUndoPayload) <=
                  GroovePuterUndo::kUndoPayloadBytes,
              "generated Phrase Undo must fit the canonical one-slot owner");
static_assert(std::is_trivially_copyable<PreparedPhraseArrangement>::value,
              "Phrase PREPARE staging must remain fixed size");
// PMB-P1 bound: the compact plan (route + execution state) must stay well
// under one PhraseGenerator::PhraseBar (1,416 B) -- if this ever grows past
// that, an 8-bar (or any per-bar) physical array has silently crept back in.
// See docs/contracts/0_9_9_PHRASE_PMB_P1_BOUNDED_PREPARE_COMMIT.md.
static_assert(sizeof(PreparedPhraseArrangement) <= 1024,
              "PMB-P1: PreparedPhraseArrangement must stay a compact plan, "
              "not per-bar physical material");

struct GraphContinuationContext {
  bool valid = false;
  uint32_t songIdentity = 0;
  GroovePuterHarmony::HarmonicState current{};
  GroovePuterHarmony::TonalContext currentTonal{};
  GroovePuterHarmony::RecentHarmonyMemory recent{};
};

inline uint8_t atlasVariationForRole(PhraseGenerator::PhraseBarRole role) {
  switch (role) {
    case PhraseGenerator::PhraseBarRole::Base:
    case PhraseGenerator::PhraseBarRole::Return:
      return 0;
    case PhraseGenerator::PhraseBarRole::MicroVariation:
    case PhraseGenerator::PhraseBarRole::Development:
    case PhraseGenerator::PhraseBarRole::Build:
      return 1;
    case PhraseGenerator::PhraseBarRole::Breakdown:
    case PhraseGenerator::PhraseBarRole::Fill:
    case PhraseGenerator::PhraseBarRole::EndingFill:
      return 2;
  }
  return 0;
}

inline uint32_t phraseSeed(MiniAcid& engine,
                           int pageIndex,
                           int songStart,
                           int bars) {
  uint32_t seed = engine.modeManager().generationSeed();
  seed ^= static_cast<uint32_t>(pageIndex + 1) * 0x9E3779B9u;
  seed ^= static_cast<uint32_t>(songStart + 1) * 0x85EBCA6Bu;
  seed ^= static_cast<uint32_t>(bars + 1) * 0xC2B2AE35u;
  return seed == 0 ? 0x47525048u : seed;
}

inline GroovePuterRhythm::StrongRhythmMigrationContext migrationContextFor(
    const Scene& scene,
    int variationCoordinate,
    uint8_t phraseBarOrdinal) {
  GroovePuterRhythm::StrongRhythmMigrationContext context{};
  context.patternAddress = static_cast<int16_t>(variationCoordinate);
  context.level = GroovePuterState::currentGenerationLevel();
  const auto coordinates =
      GroovePuterRhythm::phraseTemporalCoordinatesForBar(phraseBarOrdinal);
  context.phraseBarOrdinal = coordinates.phraseBarOrdinal;
  context.evolutionOrdinal = coordinates.evolutionOrdinal;
  context.feelProfile = static_cast<GroovePuterRhythm::FeelProfileId>(
      scene.feel.timingProfile);

  float feelAmount = scene.generatorParams.microTimingAmount;
  if (feelAmount < 0.0f) feelAmount = 0.0f;
  if (feelAmount > 1.0f) feelAmount = 1.0f;
  context.feelAmount = static_cast<uint8_t>(feelAmount * 100.0f + 0.5f);

  int root = scene.generatorParams.scaleRoot % 12;
  if (root < 0) root += 12;
  context.tonalMaterializationEnabled = true;
  context.rootPitchClass = static_cast<uint8_t>(root);
  context.scaleTypeValue = static_cast<GroovePuterRhythm::ScaleTypeValue>(
      scene.generatorParams.scale);
  return context;
}

inline void applyCurrentMigration(
    const Scene& scene,
    const GenreSettings& genre,
    int variationCoordinate,
    uint8_t phraseBarOrdinal,
    PhraseGenerator::PhraseBar& bar,
    uint32_t ideaPress = 0,
    uint8_t ideaPhraseBars = 0,
    const DrumPatternSet* idiomKickSource = nullptr,
    const uint16_t* idiomBassMask = nullptr) {
  auto context = migrationContextFor(
      scene, variationCoordinate, phraseBarOrdinal);
  context.ideaPress = ideaPress;
  context.ideaPhraseBars = ideaPhraseBars;
  context.idiomKickSource = idiomKickSource;
  context.idiomBassMask = idiomBassMask;
  (void)GroovePuterRhythm::migrateStrongRhythmMaterial(
      genre, context, bar.drums, bar.synthA, bar.synthB);
}

// PMB-P1 bounded legacy materialization: rebuilds bar `barIndex`'s content
// directly into the caller's single reused scratch buffer, from only the
// compact fields captured on `prepared` at PREPARE time (no persistent
// proceduralBase carrier -- PMB-A2 proved regenerating it fresh per bar is
// deterministic/idempotent, and PhraseGenerator::deriveBar tolerates
// base==output in-place aliasing). Called once per bar during PREFLIGHT
// (output discarded, inside prepareWithGenerationAttempt) and once per bar
// during COMMIT (output persisted, inside applyPreparedPersistent); PMB-A2
// proved both calls are byte-identical for the same inputs.
inline bool materializeLegacyBar(
    MiniAcid& engine,
    const Scene& scene,
    const PreparedPhraseArrangement& prepared,
    int barIndex,
    PhraseGenerator::PhraseBar& bar,
    int legacyMigrationCoordinate = 0,
    uint32_t ideaPress = 0,
    const DrumPatternSet* idiomKickSource = nullptr,
    const uint16_t* idiomBassMask = nullptr) {
  // The phrase idea of a genre idiom follows the TAKE seed unless the caller
  // (Melody G) counts presses itself.
  if (ideaPress == 0) ideaPress = prepared.request.seed | 1u;
  bar = PhraseGenerator::PhraseBar{};
  const GenreSettings& genre = prepared.genre;
  const auto role = PhraseGenerator::roleForBar(prepared.request.bars, barIndex);
  const uint8_t phraseBarOrdinal = static_cast<uint8_t>(barIndex);

  if (prepared.legacyAtlas) {
    const uint8_t variation = atlasVariationForRole(role);
    if (!AtlasRuntime::applyRecipe(
            prepared.legacyRecipe, variation,
            bar.synthA, bar.synthB, bar.drums, nullptr)) {
      return false;
    }
    applyCurrentMigration(scene, genre, variation, phraseBarOrdinal, bar, ideaPress,
                          prepared.request.bars, idiomKickSource, idiomBassMask);
    return true;
  }

  GrooveboxModeManager scratchMode(engine);
  scratchMode.setModeLocal(prepared.legacyMappedMode);
  scratchMode.setFlavorLocal(prepared.legacyFlavor);
  scratchMode.setGenerationSeed(prepared.request.seed);
  scratchMode.generatePattern(
      bar.synthA, prepared.legacyBpm, prepared.legacyParams, prepared.legacyBehavior, 0);
  scratchMode.generatePattern(
      bar.synthB, prepared.legacyBpm, prepared.legacyParams, prepared.legacyBehavior, 1);
  scratchMode.generateDrumPattern(
      bar.drums, prepared.legacyParams, prepared.legacyBehavior);

  applyCurrentMigration(scene, genre, legacyMigrationCoordinate,
                        phraseBarOrdinal, bar, ideaPress, prepared.request.bars,
                        idiomKickSource, idiomBassMask);
  // Motif recipes already wrote the form of the phrase: only their drums develop by bar role.
  const bool ownForm = GenreIdiom::writesMotifSynths(genre.generativeMode, genre.recipe) ||
      GenreIdiom::writesPairedGroove(genre.generativeMode, genre.recipe);
  const SynthPattern synthA = bar.synthA;
  const SynthPattern synthB = bar.synthB;
  PhraseGenerator::deriveBar(bar, role, prepared.request.seed, barIndex, bar);
  if (ownForm) {
    bar.synthA = synthA;
    bar.synthB = synthB;
  }
  return true;
}

inline bool exactPreparedSlotsRemainSafe(
    MiniAcid& engine,
    const Scene& scene,
    const PreparedPhraseArrangement& prepared) {
  if (prepared.firstLocalSlot < 0 ||
      prepared.firstLocalSlot + prepared.request.bars > kPatternsPerPage) {
    return false;
  }
  for (int bar = 0; bar < prepared.request.bars; ++bar) {
    // Free now, or a marked slot whose token, id and holders are re-verified here (PML-C).
    if (!SlotReuse::usable(engine, scene, prepared.firstLocalSlot + bar)) return false;
  }
  return true;
}

inline bool preparedTargetStillCommitSafe(
    MiniAcid& engine,
    const PreparedPhraseArrangement& prepared) {
  SceneManager& scenes = engine.sceneManager();
  const Scene& scene = scenes.currentScene();
  const auto revision = GroovePuterState::sceneRevisionSnapshot();
  if (revision.currentRevision != prepared.baseRevision ||
      engine.currentPageIndex() != prepared.request.pageIndex ||
      scenes.activeSongSlot() != prepared.songSlot ||
      !PhraseGenerator::songRowsAreAvailable(
          scene.songs[prepared.songSlot],
          prepared.request.songStart,
          prepared.request.bars) ||
      !exactPreparedSlotsRemainSafe(engine, scene, prepared)) {
    return false;
  }

  if (engine.isPlaying()) {
    if (!engine.songModeEnabled() ||
        engine.songPlaybackSlot() != prepared.songSlot ||
        engine.currentSongPosition() != prepared.audibleSongRow ||
        !GroovePuterRhythm::QuantizedGenerationDetail::targetStillActive(
            scenes, prepared.selectionTarget)) {
      return false;
    }
  }
  return true;
}

// PMB-P1 bounded COMMIT: deterministically replays the exact same
// per-bar materialization PREFLIGHT already proved would succeed (PMB-A1
// for P1R, PMB-A2 for legacy), one reused PhraseBar-sized scratch at a
// time, persisting each bar immediately instead of reading it out of an
// already-populated 8-bar array. `engine` and `scene` must be the same
// engine/scene PREPARE ran against -- this whole PREPARE->COMMIT sequence
// is one synchronous, lease-protected call with no yielding in between, so
// nothing can mutate the inputs a materializer reads between PREFLIGHT and
// COMMIT (see docs/contracts/0_9_9_PHRASE_PMB_P1_BOUNDED_PREPARE_COMMIT.md).
// D1-B: the common part of the unpublished origin candidate comes straight
// from PREPARE's owner data (never from the generated notes). Per-bar bass
// evidence is filled during COMMIT; nothing is visible to the engine until
// commitPrepared succeeds.
inline GroovePuterMaterial::GeneratedSynthAOriginCandidate
beginOriginCandidate(const PreparedPhraseArrangement& prepared) {
  GroovePuterMaterial::GeneratedSynthAOriginCandidate candidate{};
  if (!prepared.useP1RRoute) {
    candidate.failed = true;  // Legacy never claims P1R evidence
    return candidate;
  }
  auto& common = candidate.origin.common;
  common.phraseGenerationIdentity = prepared.p1rExecution.phraseGenerationIdentity;
  common.barCount = static_cast<uint8_t>(prepared.request.bars);
  common.rootPitchClass = prepared.p1rExecution.materialization.rootPitchClass;
  common.scaleTypeValue = prepared.p1rExecution.materialization.scaleTypeValue;
  common.progressionSource = prepared.p1rExecution.progressionSource;
  return candidate;
}

inline bool prepareGraphSongHarmonicState(
    MiniAcid& engine,
    const PreparedPhraseArrangement& prepared,
    const GroovePuterHarmony::PreparedGraphHarmony& graph,
    const GroovePuterHarmony::PreparedPhraseGraphMetadata& metadata,
    GroovePuterMaterial::MaterialIdReservation synthBReservation,
    const GraphContinuationContext& continuation,
    GroovePuterHarmony::SongHarmonicState& stateOut,
    const GroovePuterRhythm::PreparedPhraseExecution* secondSection = nullptr,
    int sectionBars = 0, bool useResident = false) {
  using namespace GroovePuterHarmony;
  using namespace GroovePuterMaterial;
  if (graph.authority != HarmonicAuthority::Graph ||
      prepared.genre.harmonicStrategy !=
          static_cast<uint8_t>(HarmonicStrategy::Graph) ||
      !prepared.synthAReservation.valid() || !synthBReservation.valid() ||
      graph.eventCount == 0 || prepared.request.bars == 0 ||
      prepared.request.bars > kMaxSongHarmonyParticipants / 2u) {
    return false;
  }

  SongHarmonicCandidate candidate{};
  candidate.songIdentity = GeneratedPhraseP1R::stableSongIdentity(
      engine.modeManager().generationSeed(), prepared.songSlot);
  candidate.songSlot = static_cast<uint8_t>(prepared.songSlot);
  candidate.startPosition = static_cast<uint8_t>(prepared.request.songStart);
  candidate.rowCount = prepared.request.bars;
  candidate.projectSeed = GeneratedPhraseP1R::stableProjectSeed(
      engine.modeManager().generationSeed());
  candidate.style = metadata.style;
  candidate.modelVersion = GeneratedCorpusPrior::kModelVersion;
  candidate.corpusChecksum = GeneratedCorpusPrior::kContentChecksum;
  candidate.genome = metadata.genome;
  candidate.home = metadata.home;
  candidate.homeTonal = metadata.homeTonal;
  candidate.harmony = graph;
  candidate.terminal = metadata.terminal;
  candidate.terminalTonal = metadata.terminalTonal;
  candidate.participantCount = static_cast<uint8_t>(candidate.rowCount * 2u);

  PhraseGenerator::PhraseBar scratch{};
  for (uint8_t bar = 0; bar < candidate.rowCount; ++bar) {
    const bool inSecond = secondSection != nullptr && bar >= sectionBars;
    const auto& execution = inSecond ? *secondSection : prepared.p1rExecution;
    const uint8_t sectionBar = static_cast<uint8_t>(
        inSecond ? bar - sectionBars : bar);
    const int localSlot = prepared.firstLocalSlot + bar;
    const int globalPattern = songPatternFromPageBankIndex(
        prepared.request.pageIndex,
        localSlot / Bank<SynthPattern>::kPatterns,
        localSlot % Bank<SynthPattern>::kPatterns);
    if (useResident) {
      const auto& scene = engine.sceneManager().currentScene();
      const int b = localSlot / Bank<SynthPattern>::kPatterns;
      const int i = localSlot % Bank<SynthPattern>::kPatterns;
      scratch.synthA = scene.synthABanks[b].patterns[i];
      scratch.synthB = scene.synthBBanks[b].patterns[i];
    } else if (!GeneratedPhraseP1R::materializeOneBar(
            engine, execution, sectionBar,
            static_cast<int16_t>(globalPattern), scratch, &graph)) {
      return false;
    }
    const uint8_t row = static_cast<uint8_t>(prepared.request.songStart + bar);
    candidate.participants[bar * 2u] = {
        0, row, 0, prepared.synthAReservation.idAt(bar),
        versionForPattern(scratch.synthA)};
    candidate.participants[bar * 2u + 1u] = {
        1, row, 0, synthBReservation.idAt(bar),
        versionForPattern(scratch.synthB)};
  }

  SongHarmonicState staged{};
  if (continuation.valid &&
      continuation.songIdentity == candidate.songIdentity) {
    staged.songIdentity = candidate.songIdentity;
    staged.recent = continuation.recent;
  }
  if (commitSongHarmonicCandidate(
          staged, candidate, prepared.synthAReservation.idAt(0).value) !=
      SongHarmonicCommitStatus::Committed) {
    return false;
  }
  stateOut = staged;
  return true;
}

inline bool loadPriorGraphSongHarmonicState(
    MiniAcid& engine,
    const Scene& scene,
    int songSlot,
    int nextStartPosition,
    uint32_t generationAttemptOrdinal,
    GroovePuterHarmony::SongHarmonicState& stateOut) {
  using namespace GroovePuterHarmony;
  if (songSlot < 0 || songSlot > 1 || nextStartPosition <= 0 ||
      nextStartPosition > 128 || GroovePuterRhythm::resolveGenreHarmony(
          scene.genre, static_cast<uint8_t>(scene.generatorParams.scale)).settings.harmonicStrategy !=
          static_cast<uint8_t>(HarmonicStrategy::Graph)) return false;
  HarmonicStyleId expectedStyle{};
  if (harmonicStyleFor(scene.genre, expectedStyle) != HarmonyStatus::Ready)
    return false;
  const uint32_t projectSeed = GeneratedPhraseP1R::stableProjectSeed(
      engine.modeManager().generationSeed());
  const uint32_t songIdentity =
      GeneratedPhraseP1R::stableSongIdentity(projectSeed, songSlot);
  const auto materialization = GeneratedPhraseP1R::materializationSettingsFor(
      scene, GroovePuterState::currentGenerationLevel(),
      generationAttemptOrdinal);
  const uint8_t scaleId =
      static_cast<uint8_t>(materialization.scaleTypeValue);
  const uint8_t rootPc = materialization.rootPitchClass;

  for (int rows = std::min<int>(8, nextStartPosition); rows >= 1; --rows) {
    const int start = nextStartPosition - rows;
    SongHarmonicParticipant participants[kMaxSongHarmonyParticipants]{};
    uint8_t participantCount = 0;
    if (!engine.tryCaptureSongHarmonicParticipants(
            static_cast<uint8_t>(songSlot), static_cast<uint8_t>(start),
            static_cast<uint8_t>(rows), participants,
            kMaxSongHarmonyParticipants, participantCount)) continue;
    SongHarmonicState prior{};
    if (PatternPagingService::loadSongHarmonicState(
            static_cast<uint8_t>(songSlot), static_cast<uint8_t>(start),
            participants, participantCount, prior) !=
        SongHarmonicStorageStatus::Ok) continue;
    if (prior.songIdentity != songIdentity ||
        prior.projectSeed != projectSeed || prior.songSlot != songSlot ||
        prior.startPosition + prior.rowCount != nextStartPosition ||
        prior.style != expectedStyle ||
        prior.modelVersion != GeneratedCorpusPrior::kModelVersion ||
        prior.corpusChecksum != GeneratedCorpusPrior::kContentChecksum ||
        prior.home.rootPc != rootPc ||
        prior.homeTonal.homeScaleId != scaleId ||
        prior.homeTonal.homeTonicPc != rootPc) continue;
    stateOut = prior;
    return true;
  }
  return false;
}

inline bool loadGraphSongHarmonicStateAt(
    MiniAcid& engine,
    const Scene& scene,
    int songSlot,
    int startPosition,
    int rowCount,
    GroovePuterHarmony::SongHarmonicState& stateOut) {
  using namespace GroovePuterHarmony;
  if (songSlot < 0 || songSlot > 1 || startPosition < 0 || rowCount <= 0 ||
      startPosition + rowCount > Song::kMaxPositions || rowCount > 8 ||
      GroovePuterRhythm::resolveGenreHarmony(
          scene.genre, static_cast<uint8_t>(scene.generatorParams.scale)).settings.harmonicStrategy != static_cast<uint8_t>(HarmonicStrategy::Graph)) {
    return false;
  }
  HarmonicStyleId expectedStyle{};
  if (harmonicStyleFor(scene.genre, expectedStyle) != HarmonyStatus::Ready)
    return false;

  SongHarmonicParticipant participants[kMaxSongHarmonyParticipants]{};
  uint8_t participantCount = 0;
  if (!engine.tryCaptureSongHarmonicParticipants(
          static_cast<uint8_t>(songSlot), static_cast<uint8_t>(startPosition),
          static_cast<uint8_t>(rowCount), participants,
          kMaxSongHarmonyParticipants, participantCount)) {
    return false;
  }
  SongHarmonicState stored{};
  if (PatternPagingService::loadSongHarmonicState(
          static_cast<uint8_t>(songSlot), static_cast<uint8_t>(startPosition),
          participants, participantCount, stored) != SongHarmonicStorageStatus::Ok)
    return false;

  const uint32_t projectSeed = GeneratedPhraseP1R::stableProjectSeed(
      engine.modeManager().generationSeed());
  const uint32_t songIdentity = GeneratedPhraseP1R::stableSongIdentity(
      projectSeed, songSlot);
  const auto materialization = GeneratedPhraseP1R::materializationSettingsFor(
      scene, GroovePuterState::currentGenerationLevel(), 0);
  if (stored.songIdentity != songIdentity || stored.projectSeed != projectSeed ||
      stored.songSlot != songSlot || stored.startPosition != startPosition ||
      stored.rowCount != rowCount || stored.style != expectedStyle ||
      stored.modelVersion != GeneratedCorpusPrior::kModelVersion ||
      stored.corpusChecksum != GeneratedCorpusPrior::kContentChecksum ||
      stored.home.rootPc != materialization.rootPitchClass ||
      stored.homeTonal.homeScaleId !=
          static_cast<uint8_t>(materialization.scaleTypeValue) ||
      stored.homeTonal.homeTonicPc != materialization.rootPitchClass) {
    return false;
  }
  stateOut = stored;
  return true;
}

// When `candidate` is non-null and the route is P1R, per-bar origin is filled
// from the exact evidence the materializer returned for that bar; any bar
// without valid evidence poisons the candidate (fail closed).
inline void applyPreparedPersistent(
    MiniAcid& engine,
    Scene& scene,
    const PreparedPhraseArrangement& prepared,
    GroovePuterMaterial::GeneratedSynthAOriginCandidate* candidate = nullptr,
    // P0 cycle: bars >= sectionBars come from `secondSection` (bar - sectionBars);
    // both sections are prepared from one recipe. Null keeps the single-execution shape.
    const GroovePuterRhythm::PreparedPhraseExecution* secondSection = nullptr,
    int sectionBars = 0,
    const GroovePuterHarmony::PreparedGraphHarmony* graphSource = nullptr,
    GroovePuterMaterial::MaterialIdReservation synthBReservation = {}) {
  Song& song = scene.songs[prepared.songSlot];
  PhraseGenerator::PhraseBar scratch{};
  for (int bar = 0; bar < prepared.request.bars; ++bar) {
    const bool inSecond = secondSection != nullptr && bar >= sectionBars;
    const GroovePuterRhythm::PreparedPhraseExecution& execution =
        inSecond ? *secondSection : prepared.p1rExecution;
    const int sectionBar = inSecond ? bar - sectionBars : bar;
    const int localSlot = prepared.firstLocalSlot + bar;
    const int bank = localSlot / Bank<SynthPattern>::kPatterns;
    const int index = localSlot % Bank<SynthPattern>::kPatterns;
    const int globalPattern = songPatternFromPageBankIndex(
        prepared.request.pageIndex, bank, index);

    GeneratedPhraseP1R::MaterializedSynthABarEvidence barEvidence{};
    if (prepared.useP1RRoute) {
      GeneratedPhraseP1R::materializeOneBar(
          engine, execution, static_cast<uint8_t>(sectionBar),
          static_cast<int16_t>(globalPattern), scratch, barEvidence,
          graphSource);
    } else {
      materializeLegacyBar(engine, scene, prepared, bar, scratch);
    }

    // PML-C: a slot taken through an "allow replacement" mark is emptied (patterns AND both
    // descriptors) and the mark ends; for a slot that was free this is a no-op.
    SlotReuse::reclaim(engine, scene, localSlot);
    scene.synthABanks[bank].patterns[index] = scratch.synthA;
    scene.synthBBanks[bank].patterns[index] = scratch.synthB;
    scene.drumBanks[bank].patterns[index] = scratch.drums;
    // Song playback reads Synth events from the derived runtime bank, not from the Pattern:
    // publish this slot's events together with the Pattern (inside the audio guard), or the
    // engine keeps playing whatever the slot held before.
    (void)engine.refreshPatternRuntimeEvents(0, bank, index);
    (void)engine.refreshPatternRuntimeEvents(1, bank, index);

    // Session ledger: this generator wrote the slot and left exactly this content (MAKE ROOM offers
    // only slots whose content still equals it).
    engine.generatedLedgerForReuseModule().set(
        localSlot, prepared.request.pageIndex,
        GroovePuterMaterial::slotContentToken(scene, localSlot));

    // D1-A Checkpoint A1: canonical Synth A Material identity publication
    GroovePuterMaterial::setResidentDescriptor(
        scene, 0, localSlot,
        GroovePuterMaterial::MaterialKind::Pattern,
        prepared.synthAReservation.idAt(static_cast<uint8_t>(bar)));
    if (prepared.genre.harmonicStrategy == static_cast<uint8_t>(
            GroovePuterHarmony::HarmonicStrategy::Graph)) {
      GroovePuterMaterial::setResidentDescriptor(
          scene, 1, localSlot,
          GroovePuterMaterial::MaterialKind::Pattern,
          synthBReservation.idAt(static_cast<uint8_t>(bar)));
    }

    if (candidate != nullptr && prepared.useP1RRoute) {
      const auto id = prepared.synthAReservation.idAt(static_cast<uint8_t>(bar));
      if (!barEvidence.valid || barEvidence.phraseBarOrdinal != sectionBar ||
          !id.valid()) {
        candidate->failed = true;
      } else {
        if (candidate->filledBars == 0) {
          candidate->origin.common.harmonicAuthority = barEvidence.harmonicAuthority;
          candidate->origin.common.idiomTemplate = barEvidence.idiomTemplate;
        } else if (candidate->origin.common.idiomTemplate != barEvidence.idiomTemplate) {
          // Phase 8: bars from different templates/levels have no single
          // template chord table; the partner falls back (no idiom chord).
          candidate->origin.common.idiomTemplate = 0xFF;
        }
        if (candidate->filledBars != 0 &&
            candidate->origin.common.harmonicAuthority != barEvidence.harmonicAuthority) {
          // A phrase whose bars were resolved by different owners has no
          // single truthful phrase-level harmonic authority.
          candidate->failed = true;
        }
        auto& entry = candidate->origin.bars[bar];
        entry.material = GroovePuterMaterial::MaterialReference{
            GroovePuterMaterial::MaterialAddress{
                0, static_cast<uint8_t>(globalPattern)},
            id};
        entry.originPatternVersion = GroovePuterMaterial::versionForPattern(
            scene.synthABanks[bank].patterns[index]);
        entry.bassRhythm = barEvidence.bassRhythm;
        entry.bassPitchClasses = barEvidence.bassPitchClasses;
        entry.harmonicRhythm = execution.harmonicClock.bars[sectionBar].harmonicRhythm;
        entry.phraseBarOrdinal = static_cast<uint8_t>(bar);
        ++candidate->filledBars;
      }
    }

    SongPosition& position =
        song.positions[prepared.request.songStart + bar];
    position.patterns[static_cast<int>(SongTrack::SynthA)] =
        static_cast<int16_t>(globalPattern);
    position.patterns[static_cast<int>(SongTrack::SynthB)] =
        static_cast<int16_t>(globalPattern);
    position.patterns[static_cast<int>(SongTrack::Drums)] =
        static_cast<int16_t>(globalPattern);
  }
  song.length = std::max(
      song.length,
      prepared.request.songStart + prepared.request.bars);
  if (prepared.request.forceSingleBarRows) scene.feel.patternBars = 1;
}

inline GroovePuterMaterial::GeneratedPhraseRecipe recipeFor(
    MiniAcid& engine,
    const PreparedPhraseArrangement& prepared) {
  GroovePuterMaterial::GeneratedPhraseRecipe recipe{};
  recipe.genre = prepared.p1rExecution.settings;
  recipe.materialization = prepared.p1rExecution.materialization;
  recipe.phraseGenerationIdentity = prepared.p1rExecution.phraseGenerationIdentity;
  recipe.contextFingerprint = GeneratedPhraseP1R::pitchSourceFingerprint(engine);
  recipe.pageIndex = static_cast<int16_t>(prepared.request.pageIndex);
  recipe.songSlot = prepared.songSlot;
  recipe.songStart = static_cast<int16_t>(prepared.request.songStart);
  recipe.firstLocalSlot = prepared.firstLocalSlot;
  recipe.bars = static_cast<uint8_t>(prepared.request.bars);
  return recipe;
}

inline GeneratedPhraseUndoPayload captureUndo(
    const Scene& scene,
    const PreparedPhraseArrangement& prepared) {
  GeneratedPhraseUndoPayload payload{};
  payload.beforeSong = scene.songs[prepared.songSlot];
  payload.pageIndex = static_cast<int16_t>(prepared.request.pageIndex);
  payload.songSlot = static_cast<int16_t>(prepared.songSlot);
  payload.songStart = static_cast<int16_t>(prepared.request.songStart);
  payload.firstLocalSlot = static_cast<int16_t>(prepared.firstLocalSlot);
  payload.bars = static_cast<int16_t>(prepared.request.bars);
  payload.previousPatternBars = static_cast<int16_t>(scene.feel.patternBars);
  return payload;
}

inline bool undoTargetAvailable(
    const SceneManager& scenes,
    const GeneratedPhraseUndoPayload& payload, uint8_t savedBars = 0) {
  if (payload.tag != kGeneratedPhraseUndoTag ||
      payload.pageIndex < 0 || payload.pageIndex >= kMaxPages ||
      payload.songSlot < 0 || payload.songSlot > 1 ||
      payload.songStart < 0 || payload.bars < 1 || payload.bars > 8 ||
      payload.songStart + (savedBars ? __builtin_popcount(savedBars) : payload.bars) > Song::kMaxPositions ||
      payload.firstLocalSlot < 0 ||
      payload.firstLocalSlot + payload.bars > kPatternsPerPage ||
      scenes.currentPageIndex() != payload.pageIndex) {
    return false;
  }

  const Scene& scene = scenes.currentScene();
  const Song& song = scene.songs[payload.songSlot];
  int position = payload.songStart;
  for (int bar = 0; bar < payload.bars; ++bar) {
    if (savedBars && !(savedBars & (1u << bar))) continue;
    const int localSlot = payload.firstLocalSlot + bar;
    const int bank = localSlot / Bank<SynthPattern>::kPatterns;
    const int index = localSlot % Bank<SynthPattern>::kPatterns;
    const int expected = songPatternFromPageBankIndex(
        payload.pageIndex, bank, index);
    const SongPosition& row = song.positions[position++];
    if (row.patterns[static_cast<int>(SongTrack::SynthA)] != expected ||
        row.patterns[static_cast<int>(SongTrack::SynthB)] != expected ||
        row.patterns[static_cast<int>(SongTrack::Drums)] != expected) {
      return false;
    }
  }
  return true;
}

inline void restoreUndo(
    SceneManager& scenes,
    const GeneratedPhraseUndoPayload& payload) {
  Scene& scene = scenes.currentScene();
  for (int bar = 0; bar < payload.bars; ++bar) {
    const int localSlot = payload.firstLocalSlot + bar;
    const int bank = localSlot / Bank<SynthPattern>::kPatterns;
    const int index = localSlot % Bank<SynthPattern>::kPatterns;
    scene.synthABanks[bank].patterns[index] = SynthPattern{};
    scene.synthBBanks[bank].patterns[index] = SynthPattern{};
    scene.drumBanks[bank].patterns[index] = DrumPatternSet{};
    GroovePuterMaterial::clearResidentDescriptor(scene, 0, localSlot);
    GroovePuterMaterial::clearResidentDescriptor(scene, 1, localSlot);
  }
  scene.songs[payload.songSlot] = payload.beforeSong;
  scene.feel.patternBars = payload.previousPatternBars;
  if (payload.priorRoot != 255) {
    scene.generatorParams.scaleRoot = payload.priorRoot;
    scene.generatorParams.scale = static_cast<ScaleType>(payload.priorScale);
  }
}

inline bool ownsCurrentUndoReceipt() {
  auto& owner = GroovePuterUndo::undoOwner();
  if (owner.kind() != GroovePuterUndo::UndoKind::Generation ||
      owner.payloadSize() != sizeof(GeneratedPhraseUndoPayload)) {
    return false;
  }
  GeneratedPhraseUndoPayload payload{};
  return owner.read(GroovePuterUndo::UndoKind::Generation, payload) &&
         payload.tag == kGeneratedPhraseUndoTag;
}

template <typename Guard>
GroovePuterUndo::UndoResult undoLastGeneratedPhrase(
    MiniAcid& engine,
    Guard&& guard) {
  auto& owner = GroovePuterUndo::undoOwner();
  if (!ownsCurrentUndoReceipt()) {
    return GroovePuterUndo::UndoResult::TargetUnavailable;
  }

  GeneratedPhraseUndoPayload current{};
  if (!owner.read(GroovePuterUndo::UndoKind::Generation, current)) {
    return GroovePuterUndo::UndoResult::TargetUnavailable;
  }

  const uint32_t committedRevision = owner.committedRevision();
  GroovePuterHarmony::SongHarmonicState graphSidecarToRemove{};
  bool hasGraphSidecarToRemove = false;
  if (const auto* recipe = engine.generatedPhraseRecipe()) {
    if (recipe->genre.harmonicStrategy ==
        static_cast<uint8_t>(GroovePuterHarmony::HarmonicStrategy::Graph)) {
      hasGraphSidecarToRemove = loadGraphSongHarmonicStateAt(
          engine, engine.sceneManager().currentScene(), current.songSlot,
          current.songStart, current.bars, graphSidecarToRemove);
      if (!hasGraphSidecarToRemove)
        return GroovePuterUndo::UndoResult::TargetUnavailable;
    }
  }
  const bool pending =
      GroovePuterRhythm::PhraseLiveArrangementDetail::
          hasPendingPhraseActivationForRevision(engine, committedRevision);
  const bool generatedTargetAudible = engine.isPlaying() &&
      engine.songModeEnabled() &&
      engine.songPlaybackSlot() == current.songSlot &&
      engine.currentSongPosition() >= current.songStart &&
      engine.currentSongPosition() < current.songStart + current.bars;
  if (generatedTargetAudible && !pending) {
    return GroovePuterUndo::UndoResult::TargetUnavailable;
  }

  auto&& applyGuard = guard;
  const auto result = owner.undoPrepared<GeneratedPhraseUndoPayload>(
      GroovePuterUndo::UndoKind::Generation,
      [&](const GeneratedPhraseUndoPayload& payload) {
        return undoTargetAvailable(engine.sceneManager(), payload, engine.savedTakeBars());
      },
      [&](const GeneratedPhraseUndoPayload& payload) {
        const PhraseRuntime::RuntimePatternEventBuffer silent{};
        const auto restore = [&]() {
          restoreUndo(engine.sceneManager(), payload);
          // Cleared slots must not keep playing the undone events.
          for (int bar = 0; bar < payload.bars; ++bar) {
            const int localSlot = payload.firstLocalSlot + bar;
            const int bank = localSlot / Bank<SynthPattern>::kPatterns;
            const int index = localSlot % Bank<SynthPattern>::kPatterns;
            (void)engine.publishPreparedPatternRuntimeEvents(0, bank, index, silent);
            (void)engine.publishPreparedPatternRuntimeEvents(1, bank, index, silent);
            engine.generatedLedgerForReuseModule().mask &= ~(1u << localSlot);
          }
        };
        applyGuard(restore);
      });

  if (result == GroovePuterUndo::UndoResult::Restored) {
    if (hasGraphSidecarToRemove) {
      for (uint8_t p = 0; p < graphSidecarToRemove.participantCount; ++p) {
        const auto& participant = graphSidecarToRemove.participants[p];
        if (participant.track == 0 && participant.songPosition == current.songStart) {
          (void)PatternPagingService::removeSongHarmonicState(
              graphSidecarToRemove.songSlot, graphSidecarToRemove.startPosition,
              participant.materialId, participant.version);
          break;
        }
      }
    }
    if (current.priorMutes != 0xffff)
      for (int t = 0; t < 10; ++t)
        engine.setTrackMuted(t, (current.priorMutes & (1u << t)) != 0);
    engine.setSavedTakeBars(0);
    // D1-B: the undone phrase is the latest generated one, i.e. the one the
    // sidecar describes. Fail closed to "no rich origin"; an older sidecar is
    // deliberately not restored (no ~300 B added to the Undo payload).
    engine.clearGeneratedSynthAOrigin();
    // P0: Undo of the phrase itself drops the recipe; Undo of the cycle keeps it so
    // the action can be repeated.
    if (const auto* recipe = engine.generatedPhraseRecipe()) {
      if (current.songStart == recipe->songStart) {
        engine.clearGeneratedPhraseRecipe();
      } else if (current.songStart == recipe->cycleSongStart) {
        engine.setGeneratedPhraseCycleStart(-1);
      }
    }
    (void)GroovePuterRhythm::PhraseLiveArrangementDetail::
        cancelPendingPhraseActivationForRevision(engine, committedRevision);
  }
  return result;
}

inline bool prepareWithGenerationAttempt(
    MiniAcid& engine,
    uint8_t bars,
    int songStart,
    uint32_t generationAttemptOrdinal,
    bool attemptAvailable,
    PreparedPhraseArrangement& prepared,
    GroovePuterHarmony::PreparedGraphHarmony* graphOut = nullptr,
    GroovePuterHarmony::PreparedPhraseGraphMetadata* metadataOut = nullptr,
    GraphContinuationContext* graphContinuationOut = nullptr) {
  SceneManager& scenes = engine.sceneManager();
  const Scene& scene = scenes.currentScene();

  prepared = PreparedPhraseArrangement{};
  prepared.request.bars = bars;
  prepared.request.songStart = songStart;
  prepared.request.pageIndex = engine.currentPageIndex();
  prepared.request.seed = phraseSeed(
      engine, prepared.request.pageIndex, songStart, bars);
  prepared.request.forceSingleBarRows = true;
  prepared.songSlot = std::clamp(scene.activeSongSlot, 0, 1);
  prepared.audibleSongRow = engine.currentSongPosition();
  prepared.baseRevision =
      GroovePuterState::sceneRevisionSnapshot().currentRevision;
  prepared.selectionTarget =
      GroovePuterRhythm::QuantizedGenerationDetail::captureTarget(scenes);

  prepared.result.bars = bars;
  prepared.result.songStart = songStart;

  if (!PhraseGenerator::isSupportedLength(bars)) {
    prepared.result.error = PhraseGenerator::PhraseError::UnsupportedLength;
    return false;
  }
  if (prepared.request.pageIndex < 0 ||
      prepared.request.pageIndex >= kMaxPages) {
    prepared.result.error = PhraseGenerator::PhraseError::InvalidPage;
    return false;
  }
  if (songStart < 0 || songStart + bars > Song::kMaxPositions) {
    prepared.result.error = PhraseGenerator::PhraseError::SongOutOfRange;
    return false;
  }
  if (!PhraseGenerator::songRowsAreAvailable(
          scene.songs[prepared.songSlot], songStart, bars)) {
    prepared.result.error = PhraseGenerator::PhraseError::SongRowsOccupied;
    return false;
  }

  prepared.firstLocalSlot = SlotReuse::findRun(
      engine, scene, prepared.request.pageIndex, bars);
  if (prepared.firstLocalSlot < 0) {
    prepared.result.error =
        PhraseGenerator::PhraseError::NoContiguousPatternSlots;
    return false;
  }

  const GenreSettings genre = GroovePuterRhythm::resolveGenreHarmony(
      scene.genre, static_cast<uint8_t>(scene.generatorParams.scale)).settings;
  prepared.genre = genre;
  GraphContinuationContext continuation{};
  if (graphContinuationOut != nullptr && songStart > 0 &&
      genre.harmonicStrategy == static_cast<uint8_t>(
          GroovePuterHarmony::HarmonicStrategy::Graph)) {
    GroovePuterHarmony::SongHarmonicState priorGraphState{};
    if (loadPriorGraphSongHarmonicState(
            engine, scene, prepared.songSlot, songStart,
            generationAttemptOrdinal, priorGraphState)) {
      continuation.valid = true;
      continuation.songIdentity = priorGraphState.songIdentity;
      continuation.current = priorGraphState.terminal;
      continuation.currentTonal = priorGraphState.terminalTonal;
      continuation.recent = priorGraphState.recent;
    }
  }
  if (graphContinuationOut != nullptr) {
    *graphContinuationOut = continuation;
  }
  const GroovePuterHarmony::PreparedGraphHarmony* graphSource = nullptr;
  if (genre.harmonicStrategy == static_cast<uint8_t>(
          GroovePuterHarmony::HarmonicStrategy::Graph)) {
    if (graphOut == nullptr || metadataOut == nullptr) {
      prepared.result.error = PhraseGenerator::PhraseError::GenerationFailed;
      return false;
    }
    GroovePuterRhythm::PhraseExecutionStatus graphFailure =
        GroovePuterRhythm::PhraseExecutionStatus::GraphSourceFailure;
    if (!GeneratedPhraseP1R::prepareGraphRoute(
            engine, scene, genre, bars, generationAttemptOrdinal,
            continuation.valid ? &continuation.current : nullptr,
            continuation.valid ? &continuation.currentTonal : nullptr,
            continuation.valid ? &continuation.recent : nullptr,
            *graphOut, *metadataOut, graphFailure)) {
      prepared.result.error = PhraseGenerator::PhraseError::GenerationFailed;
      prepared.p1r.usedP1r = true;
      prepared.p1r.executionStatus = graphFailure;
      return false;
    }
    graphSource = graphOut;
  }
  const auto p1rDisposition = GeneratedPhraseP1R::prepare(
      engine,
      scene,
      genre,
      bars,
      prepared.request.pageIndex,
      prepared.firstLocalSlot,
      generationAttemptOrdinal,
      attemptAvailable,
      prepared.p1rExecution,
      prepared.p1r,
      graphSource);
  if (p1rDisposition == GeneratedPhraseP1R::PreparationDisposition::Failed) {
    prepared.result.error = PhraseGenerator::PhraseError::GenerationFailed;
    return false;
  }
  if (p1rDisposition == GeneratedPhraseP1R::PreparationDisposition::Ready) {
    prepared.useP1RRoute = true;
    prepared.result.error = PhraseGenerator::PhraseError::None;
    prepared.result.firstLocalSlot = prepared.firstLocalSlot;
    prepared.result.firstGlobalPattern = songPatternFromPageBankIndex(
        prepared.request.pageIndex,
        prepared.firstLocalSlot / Bank<SynthPattern>::kPatterns,
        prepared.firstLocalSlot % Bank<SynthPattern>::kPatterns);
    return true;
  }

  // Legacy strong-rhythm routes retain the frozen D2 physical preparer exactly.
  // P1R-capable routes never silently fall back here after a typed execution
  // rejection/failure.
  auto& genreManager = engine.genreManager();
  prepared.useP1RRoute = false;
  prepared.legacyRecipe = genreManager.recipe();
  const GenerativeMode activeGenre = genreManager.generativeMode();
  prepared.legacyParams = genreManager.getCompiledGenerativeParams();
  prepared.legacyBehavior = genreManager.getBehavior();
  prepared.legacyMappedMode = GenreManager::grooveboxModeForRecipe(
      prepared.legacyRecipe, activeGenre);
  prepared.legacyFlavor = engine.modeManager().flavor();
  prepared.legacyBpm = engine.bpm();
  prepared.legacyAtlas = AtlasRuntime::hasRecipe(prepared.legacyRecipe) &&
      AtlasRuntime::variationCount(prepared.legacyRecipe) >= 3;

  // PREFLIGHT: prove every bar materializes before any physical destination
  // is touched. Bounded to one reused PhraseBar-sized scratch (no 8-bar
  // array) -- COMMIT (applyPreparedPersistent) later calls
  // materializeLegacyBar again, bar by bar, and PMB-A2 proved that replay is
  // byte-identical to this preflight.
  PhraseGenerator::PhraseBar preflightScratch{};
  for (int barIndex = 0; barIndex < bars; ++barIndex) {
    if (!materializeLegacyBar(engine, scene, prepared, barIndex, preflightScratch)) {
      prepared.result.error = PhraseGenerator::PhraseError::GenerationFailed;
      return false;
    }
  }

  prepared.result.error = PhraseGenerator::PhraseError::None;
  prepared.result.firstLocalSlot = prepared.firstLocalSlot;
  prepared.result.firstGlobalPattern = songPatternFromPageBankIndex(
      prepared.request.pageIndex,
      prepared.firstLocalSlot / Bank<SynthPattern>::kPatterns,
      prepared.firstLocalSlot % Bank<SynthPattern>::kPatterns);
  return true;
}

inline bool prepare(
    MiniAcid& engine,
    uint8_t bars,
    int songStart,
    PreparedPhraseArrangement& prepared) {
  return prepareWithGenerationAttempt(
      engine, bars, songStart, 0u, false, prepared);
}

template <typename Guard>
Result generate(
    MiniAcid& engine,
    uint8_t bars,
    int songStart,
    Guard&& guard) {
  if (!GroovePuterState::legacyGenerationAllowed()) return {};
  Result output{};
  output.phrase.bars = bars;
  output.phrase.songStart = songStart;

  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  const WriteLease lease = acquireWriteLease();
  if (lease.slot < 0) {
    output.status = LifecycleStatus::Busy;
    return output;
  }

  // PMB-P1: PreparedPhraseArrangement no longer holds an 8-bar physical
  // material array (see docs/contracts/0_9_9_PHRASE_PMB_P1_BOUNDED_PREPARE_
  // COMMIT.md), so it is small and bounded enough to live on the stack --
  // no heap allocation, and therefore no OutOfMemory path can be reached
  // here anymore. LifecycleStatus::OutOfMemory/statusText's "PHRASE PREPARE
  // OOM" case remain defined for API completeness (UI-P0 characterized
  // them), but nothing sets that status on this path any longer.
  PreparedPhraseArrangement preparedStorage{};
  PreparedPhraseArrangement* const prepared = &preparedStorage;
  GroovePuterHarmony::PreparedGraphHarmony graphSource{};
  GroovePuterHarmony::PreparedPhraseGraphMetadata graphMetadata{};
  GraphContinuationContext graphContinuation{};
  GroovePuterMaterial::MaterialIdReservation synthBReservation{};

  if (engine.isPlaying() &&
      (!engine.songModeEnabled() ||
       engine.songPlaybackSlot() !=
           std::clamp(engine.sceneManager().activeSongSlot(), 0, 1))) {
    releaseWriteSlot(lease.slot);
    output.status = LifecycleStatus::TargetChanged;
    return output;
  }

  uint32_t generationAttemptOrdinal = 0;
  bool attemptAvailable = false;
  const GenreSettings genre = engine.sceneManager().currentScene().genre;
  if (GroovePuterRhythm::selectStrongRhythmRoute(genre) !=
      GroovePuterRhythm::StrongRhythmRoute::Legacy) {
    const auto attempt = GroovePuterState::allocateGenerationAttempt(
        genre.generativeMode,
        genre.recipe,
        GroovePuterState::currentGenerationLevel(),
        GeneratedPhraseP1R::kLogicalPhraseAttemptChannel);
    if (!attempt.ok()) {
      releaseWriteSlot(lease.slot);
      output.p1r.usedP1r = true;
      output.p1r.executionStatus =
          GroovePuterRhythm::PhraseExecutionStatus::InvalidContext;
      output.status = LifecycleStatus::Failed;
      return output;
    }
    generationAttemptOrdinal = attempt.ordinal;
    attemptAvailable = true;
  }

  if (!prepareWithGenerationAttempt(
          engine,
          bars,
          songStart,
          generationAttemptOrdinal,
          attemptAvailable,
          *prepared,
          &graphSource,
          &graphMetadata,
          &graphContinuation)) {
    releaseWriteSlot(lease.slot);
    output.phrase = prepared->result;
    output.p1r = prepared->p1r;
    output.status = LifecycleStatus::Failed;
    return output;
  }
  output.phrase = prepared->result;
  output.p1r = prepared->p1r;

  if (!preparedTargetStillCommitSafe(engine, *prepared)) {
    releaseWriteSlot(lease.slot);
    output.status = LifecycleStatus::TargetChanged;
    return output;
  }

  // Pre-commit canonical MaterialId reservation:
  // Durable SD high-water update occurs OUTSIDE the audio publication critical section.
  const auto reservation =
      PatternPagingService::reserveMaterialIds(prepared->request.bars);
  if (!reservation.valid()) {
    releaseWriteSlot(lease.slot);
    output.status = LifecycleStatus::Failed;
    return output;
  }
  prepared->synthAReservation = reservation;
  if (graphSource.authority == GroovePuterHarmony::HarmonicAuthority::Graph) {
    synthBReservation =
        PatternPagingService::reserveMaterialIds(prepared->request.bars);
    if (!synthBReservation.valid()) {
      releaseWriteSlot(lease.slot);
      output.status = LifecycleStatus::Failed;
      return output;
    }
    graphSource.materialId = reservation.idAt(0).value;
  }

  if (graphSource.authority == GroovePuterHarmony::HarmonicAuthority::Graph) {
    GroovePuterHarmony::SongHarmonicState graphState{};
    if (!prepareGraphSongHarmonicState(
            engine, *prepared, graphSource, graphMetadata,
            synthBReservation, graphContinuation, graphState) ||
        PatternPagingService::saveSongHarmonicState(graphState) !=
            SongHarmonicStorageStatus::Ok) {
      releaseWriteSlot(lease.slot);
      output.status = LifecycleStatus::Failed;
      return output;
    }
  }

  // Sidecar preparation can involve SD I/O. Revalidate the exact target and
  // active transport boundary before entering the audio publication phase.
  if (!preparedTargetStillCommitSafe(engine, *prepared)) {
    releaseWriteSlot(lease.slot);
    output.status = LifecycleStatus::TargetChanged;
    return output;
  }

  GeneratedPhraseUndoPayload before = captureUndo(
      engine.sceneManager().currentScene(), *prepared);
  if (!engine.isPlaying() && before.bars == 4) {
    before.priorMutes = 0;
    for (int t = 0; t < 10; ++t)
      if (!engine.isTrackActive(t)) before.priorMutes |= 1u << t;
  }
  auto&& applyGuard = guard;
  // D1-B: unpublished origin candidate (stack, no heap); visible to the engine
  // only after commitPrepared succeeds below.
  GroovePuterMaterial::GeneratedSynthAOriginCandidate originCandidate =
      beginOriginCandidate(*prepared);

  if (engine.isPlaying()) {
    if (!GroovePuterRhythm::PhraseLiveArrangementDetail::armPhraseActivation(
            engine,
            lease.slot,
            prepared->selectionTarget,
            prepared->songSlot,
            prepared->request.songStart,
            prepared->request.bars,
            prepared->audibleSongRow)) {
      releaseWriteSlot(lease.slot);
      output.status = LifecycleStatus::TargetChanged;
      return output;
    }
  }

  const bool committed = GroovePuterUndo::undoOwner().commitPrepared(
      GroovePuterUndo::UndoKind::Generation,
      before,
      [&]() {
        const auto apply = [&]() {
          applyPreparedPersistent(
              engine, engine.sceneManager().currentScene(), *prepared,
              &originCandidate, nullptr, 0,
              graphSource.authority == GroovePuterHarmony::HarmonicAuthority::Graph
                  ? &graphSource
                  : nullptr,
              synthBReservation);
        };
        applyGuard(apply);
      }, GroovePuterUndo::Retention::Exclusive);

  if (!committed) {
    if (engine.isPlaying()) {
      GroovePuterRhythm::PhraseLiveArrangementDetail::abortPhraseActivation(
          lease.slot, GroovePuterRhythm::QuantizedGenerationStatus::Busy);
    } else {
      releaseWriteSlot(lease.slot);
    }
    output.status = LifecycleStatus::Busy;
    return output;
  }

  // D1-B: physical Material committed. Publish P1R origin only if every bar
  // carried valid owner evidence; a Legacy (or evidence-less) generation makes
  // "latest generated phrase" provenance-free, so the old sidecar is cleared
  // rather than left describing a phrase that is no longer the latest.
  if (!(prepared->useP1RRoute && engine.publishGeneratedSynthAOrigin(originCandidate))) {
    engine.clearGeneratedSynthAOrigin();
  }
  engine.setSavedTakeBars(0);
  // P0: the recipe of the latest generated phrase; Legacy has none.
  if (prepared->useP1RRoute) {
    engine.publishGeneratedPhraseRecipe(recipeFor(engine, *prepared));
  } else {
    engine.clearGeneratedPhraseRecipe();
  }

  if (!engine.isPlaying()) {
    releaseWriteSlot(lease.slot);
    engine.setSongMode(true);
    engine.setSongPlaybackSlot(prepared->songSlot);
    engine.setSongPosition(prepared->request.songStart);
    output.status = LifecycleStatus::CommittedNow;
    return output;
  }

  const uint32_t committedRevision =
      GroovePuterUndo::undoOwner().committedRevision();
  GroovePuterRhythm::PhraseLiveArrangementDetail::completePhraseActivation(
      lease.slot, committedRevision);
  output.status = LifecycleStatus::PendingNextBar;
  return output;
}

// ---------------------------------------------------------------------------
// P0: DEVELOP + BREAK cycle for the kept generated phrase.
//
// One engine action, no UI. Both 4-bar sections are prepared from the ONE stored recipe of
// the kept phrase (never from each other), verified (R0 replay of the kept phrase, R1
// context), and published as eight bars after it in a single Undo receipt. The kept phrase
// is not modified. See docs/0.9.14/P0_MUSICAL_PLAY_SPEC.md sections 2-3.
// ---------------------------------------------------------------------------
enum class CycleStatus : uint8_t {
  CommittedNow = 0,
  PendingNextBar,
  NoRecipe,             // no generated phrase known (never generated, Undone, Legacy, scene load)
  CycleAlreadyPublished,
  NothingToAdd,         // both requested sections would repeat the kept phrase
  NotAdmitted,          // the genre/rhythm archetype admits no evolution (for example Acid):
                        // another TAKE cannot help, another genre or rhythm can
  DepthNotP3,           // developing a P2 phrase would change law and depth at once
  ContextChanged,       // R1: genre, tonal or pitch-source context differs from the kept phrase
  EditedSinceGeneration,  // R0: the kept phrase no longer equals its rebuild
  NoSafeSlots,
  RowsOccupied,
  ReservationFailed,
  TargetChanged,
  Busy,
  Failed,
  NoTrajectory,         // admitted, but this TAKE's evolution found no plan: another TAKE may work
};

constexpr uint8_t kCycleSectionBars = 4;

struct CycleResult {
  CycleStatus status = CycleStatus::Failed;
  // The kept phrase's own law already is DevelopReturn (or SparseDrift): that section would
  // repeat it, so it is not published. `bars` is what was published (4 or 8).
  bool developSkipped = false;
  bool breakSkipped = false;
  uint8_t bars = 0;
  explicit operator bool() const {
    return status == CycleStatus::CommittedNow ||
           status == CycleStatus::PendingNextBar;
  }
};

inline bool sameGenre(const GenreSettings& a, const GenreSettings& b) {
  return a.generativeMode == b.generativeMode && a.recipe == b.recipe &&
         a.morphTarget == b.morphTarget && a.morphAmount == b.morphAmount &&
         a.rhythmSelectionMode == b.rhythmSelectionMode &&
         a.rhythmArchetypeId == b.rhythmArchetypeId &&
         a.harmonicStrategy == b.harmonicStrategy && a.harmonicAuto == b.harmonicAuto;
}

inline bool sameSettingsExceptOrdinal(
    const GroovePuterRhythm::PhraseExecutionMaterializationSettings& a,
    const GroovePuterRhythm::PhraseExecutionMaterializationSettings& b) {
  return a.level == b.level && a.feelProfile == b.feelProfile &&
         a.feelAmount == b.feelAmount &&
         a.tonalMaterializationEnabled == b.tonalMaterializationEnabled &&
         a.rootPitchClass == b.rootPitchClass &&
         a.scaleTypeValue == b.scaleTypeValue;
}

// R0: rebuild the kept phrase from the recipe (its original law) into `execution` and compare
// the canonical musical content of every lane of every bar with what the Song rows play now.
inline CycleStatus verifyKeptPhrase(
    MiniAcid& engine,
    const Scene& scene,
    const GroovePuterMaterial::GeneratedPhraseRecipe& recipe,
    GroovePuterRhythm::PreparedPhraseExecution& execution,
    const GroovePuterHarmony::PreparedGraphHarmony* graphSource = nullptr) {
  GroovePuterRhythm::PhraseExecutionScratch scratch{};
  if (GroovePuterRhythm::preparePhraseExecution(
          recipe.genre, recipe.materialization, recipe.phraseGenerationIdentity,
          recipe.bars, scratch, execution, graphSource) !=
      GroovePuterRhythm::PhraseExecutionStatus::Ready) {
    return CycleStatus::EditedSinceGeneration;
  }
  const Song& song = scene.songs[recipe.songSlot];
  PhraseGenerator::PhraseBar rebuilt{};
  for (uint8_t bar = 0; bar < recipe.bars; ++bar) {
    const int localSlot = recipe.firstLocalSlot + bar;
    const int bank = localSlot / Bank<SynthPattern>::kPatterns;
    const int index = localSlot % Bank<SynthPattern>::kPatterns;
    const int globalPattern =
        songPatternFromPageBankIndex(recipe.pageIndex, bank, index);
    const SongPosition& row = song.positions[recipe.songStart + bar];
    if (row.patterns[static_cast<int>(SongTrack::SynthA)] != globalPattern ||
        row.patterns[static_cast<int>(SongTrack::SynthB)] != globalPattern ||
        row.patterns[static_cast<int>(SongTrack::Drums)] != globalPattern) {
      return CycleStatus::EditedSinceGeneration;
    }
    if (!GeneratedPhraseP1R::materializeOneBar(
            engine, execution, bar, static_cast<int16_t>(globalPattern), rebuilt,
            graphSource)) {
      return CycleStatus::EditedSinceGeneration;
    }
    if (GeneratedPhraseP1R::canonicalBarHash(
            rebuilt.drums, rebuilt.synthA, rebuilt.synthB) !=
        GeneratedPhraseP1R::canonicalBarHash(
            scene.drumBanks[bank].patterns[index],
            scene.synthABanks[bank].patterns[index],
            scene.synthBBanks[bank].patterns[index])) {
      return CycleStatus::EditedSinceGeneration;
    }
  }
  return CycleStatus::CommittedNow;  // "verified"
}

inline CycleStatus statusForLaw(GroovePuterRhythm::PhraseLawApplyStatus status) {
  using S = GroovePuterRhythm::PhraseLawApplyStatus;
  switch (status) {
    case S::Applied: return CycleStatus::CommittedNow;
    case S::NotAdmitted: return CycleStatus::NotAdmitted;
    case S::NoEligibleTrajectory: return CycleStatus::NoTrajectory;
    case S::InvalidContext: return CycleStatus::Failed;
  }
  return CycleStatus::Failed;
}

inline CycleStatus prepareGraphCycleSection(
    MiniAcid& engine,
    const Scene& scene,
    const GroovePuterMaterial::GeneratedPhraseRecipe& recipe,
    GroovePuterHarmony::SectionIntent section,
    GroovePuterHarmony::HarmonicState current,
    GroovePuterHarmony::TonalContext currentTonal,
    const GroovePuterHarmony::RecentHarmonyMemory& recent,
    GroovePuterRhythm::PhraseEvolutionLawId law,
    GroovePuterHarmony::PreparedGraphHarmony& graph,
    GroovePuterHarmony::PreparedPhraseGraphMetadata& metadata,
    GroovePuterRhythm::PreparedPhraseExecution& execution) {
  GroovePuterRhythm::PhraseExecutionStatus failure =
      GroovePuterRhythm::PhraseExecutionStatus::GraphSourceFailure;
  if (!GeneratedPhraseP1R::prepareGraphRoute(
          engine, scene, recipe.genre, kCycleSectionBars,
          recipe.materialization.generationAttemptOrdinal,
          &current, &currentTonal, &recent, graph, metadata, failure, section)) {
    return CycleStatus::NoTrajectory;
  }
  GroovePuterRhythm::PhraseExecutionScratch scratch{};
  if (GroovePuterRhythm::preparePhraseExecution(
          recipe.genre, recipe.materialization,
          recipe.phraseGenerationIdentity, kCycleSectionBars,
          scratch, execution, &graph) !=
      GroovePuterRhythm::PhraseExecutionStatus::Ready) {
    return CycleStatus::Failed;
  }
  return statusForLaw(
      GroovePuterRhythm::applyPhraseLawToExecution(execution, law));
}

inline bool appendGraphRoute(
    GroovePuterHarmony::PreparedGraphHarmony& destination,
    const GroovePuterHarmony::PreparedGraphHarmony& source) {
  using namespace GroovePuterHarmony;
  if (source.authority != HarmonicAuthority::Graph || source.eventCount == 0 ||
      source.eventCount > kMaxPreparedGraphEvents ||
      destination.eventCount + source.eventCount > kMaxPreparedGraphEvents) {
    return false;
  }
  if (destination.authority == HarmonicAuthority::Unknown) {
    destination = source;
    return true;
  }
  if (destination.authority != HarmonicAuthority::Graph ||
      destination.modelVersion != source.modelVersion ||
      destination.materialId != source.materialId ||
      destination.publicationGeneration != source.publicationGeneration) {
    return false;
  }
  const uint8_t offset = destination.eventCount;
  for (uint8_t i = 0; i < source.eventCount; ++i) {
    destination.events[offset + i] = source.events[i];
    destination.events[offset + i].timingSlotOrdinal = static_cast<uint8_t>(
        destination.events[offset + i].timingSlotOrdinal + offset);
  }
  destination.eventCount = static_cast<uint8_t>(offset + source.eventCount);
  return true;
}

inline void offsetGraphExecutionOrdinals(
    GroovePuterRhythm::PreparedPhraseExecution& execution,
    uint8_t offset) {
  // The clock keeps eventRange.firstOrdinal == harmonicRhythm.phraseHarmonicPosition
  // (projectPhraseHarmonicClock), and the graph pattern projector checks that
  // equality. Moving only one of them made every idiom bar of the second cycle
  // section fail with GraphHarmonyProjectionFailed.
  for (uint8_t bar = 0; bar < execution.length.effectivePhraseBars; ++bar) {
    auto& clockBar = execution.harmonicClock.bars[bar];
    clockBar.eventRange.firstOrdinal += offset;
    clockBar.harmonicRhythm.phraseHarmonicPosition += offset;
  }
}

template <typename Guard>
CycleResult generateCycle(MiniAcid& engine, Guard&& guard) {
  if (!GroovePuterState::legacyGenerationAllowed()) return {};
  CycleResult output{};
  using namespace GroovePuterRhythm::QuantizedGenerationDetail;
  const WriteLease lease = acquireWriteLease();
  if (lease.slot < 0) {
    output.status = CycleStatus::Busy;
    return output;
  }
  const auto refuse = [&](CycleStatus status) {
    releaseWriteSlot(lease.slot);
    output.status = status;
    return output;
  };

  const auto* recipePtr = engine.generatedPhraseRecipe();
  if (recipePtr == nullptr) return refuse(CycleStatus::NoRecipe);
  const GroovePuterMaterial::GeneratedPhraseRecipe recipe = *recipePtr;
  if (recipe.cycleSongStart >= 0) return refuse(CycleStatus::CycleAlreadyPublished);

  SceneManager& scenes = engine.sceneManager();
  const Scene& scene = scenes.currentScene();
  if (engine.currentPageIndex() != recipe.pageIndex ||
      std::clamp(scene.activeSongSlot, 0, 1) != recipe.songSlot) {
    return refuse(CycleStatus::TargetChanged);
  }
  if (engine.isPlaying() &&
      (!engine.songModeEnabled() ||
       engine.songPlaybackSlot() != recipe.songSlot)) {
    return refuse(CycleStatus::TargetChanged);
  }

  if (recipe.materialization.level !=
      GroovePuterRhythm::RealizationLevel::P3Transformation) {
    return refuse(CycleStatus::DepthNotP3);
  }

  // R1: everything the rebuild reads that the recipe does not store.
  if (!sameGenre(GroovePuterRhythm::resolveGenreHarmony(scene.genre,
          static_cast<uint8_t>(scene.generatorParams.scale)).settings, recipe.genre) ||
      GeneratedPhraseP1R::pitchSourceFingerprint(engine) != recipe.contextFingerprint ||
      !sameSettingsExceptOrdinal(
          GeneratedPhraseP1R::materializationSettingsFor(
              scene, GroovePuterState::currentGenerationLevel(),
              recipe.materialization.generationAttemptOrdinal),
          recipe.materialization)) {
    return refuse(CycleStatus::ContextChanged);
  }

  PreparedPhraseArrangement preparedStorage{};
  PreparedPhraseArrangement* const prepared = &preparedStorage;
  GroovePuterRhythm::PreparedPhraseExecution breakExecution{};
  GroovePuterHarmony::SongHarmonicState keptGraphState{};
  const bool graphRequested = recipe.genre.harmonicStrategy ==
      static_cast<uint8_t>(GroovePuterHarmony::HarmonicStrategy::Graph);
  if (graphRequested && !loadGraphSongHarmonicStateAt(
          engine, scene, recipe.songSlot, recipe.songStart, recipe.bars,
          keptGraphState)) {
    // R1 above already refused every context change. The stored GRAPH state is keyed by
    // the kept rows' MaterialId + version, so a miss here means the kept phrase was edited
    // (or its rows re-pointed): the same R0 answer LEGACY gives, not "sound changed".
    return refuse(CycleStatus::EditedSinceGeneration);
  }

  // R0 uses the BREAK slot as scratch; it is rebuilt below.
  const CycleStatus verified = verifyKeptPhrase(
      engine, scene, recipe, breakExecution,
      graphRequested ? &keptGraphState.harmony : nullptr);
  if (verified != CycleStatus::CommittedNow) return refuse(verified);

  // The origin sidecar describes the LATEST generated phrase. It is evidence about A only while it
  // still describes A (same first slot). After a cycle it describes the cycle (more bars) and says
  // nothing against A; A's own contract (recipe + R0 above) is what decides.
  const auto* origin = engine.generatedSynthAOrigin();
  if (origin != nullptr && origin->common.barCount > 0) {
    const int keptFirstGlobal = songPatternFromPageBankIndex(
        recipe.pageIndex, recipe.firstLocalSlot / Bank<SynthPattern>::kPatterns,
        recipe.firstLocalSlot % Bank<SynthPattern>::kPatterns);
    const bool describesKept =
        origin->bars[0].material.address.globalSlot == static_cast<uint8_t>(keptFirstGlobal);
    if (describesKept &&
        (origin->common.phraseGenerationIdentity != recipe.phraseGenerationIdentity ||
         origin->common.barCount != recipe.bars)) {
      return refuse(CycleStatus::EditedSinceGeneration);
    }
  }

  // The kept phrase carries its OWN natural law (chosen from its identity, never assumed Loop).
  // `breakExecution` still holds the R0 rebuild of it: remember its programme, then reuse the slot.
  const auto naturalTrajectory = breakExecution.phraseTrajectory;

  // Both sections come from the same recipe; neither depends on the other. A section whose
  // programme equals the kept phrase's own would publish a copy of it, so it is skipped.
  GroovePuterRhythm::PhraseExecutionScratch scratch{};
  using Law = GroovePuterRhythm::PhraseEvolutionLawId;
  bool developSkipped = false;
  bool breakSkipped = false;
  GroovePuterHarmony::PreparedGraphHarmony cycleGraph{};
  GroovePuterHarmony::PreparedPhraseGraphMetadata cycleGraphMetadata{};
  if (graphRequested) {
    GroovePuterHarmony::PreparedGraphHarmony developGraph{};
    GroovePuterHarmony::PreparedPhraseGraphMetadata developMetadata{};
    GroovePuterHarmony::PreparedGraphHarmony breakGraph{};
    GroovePuterHarmony::PreparedPhraseGraphMetadata breakMetadata{};
    GroovePuterRhythm::PreparedPhraseExecution developExecution{};
    GroovePuterRhythm::PreparedPhraseExecution plannedBreakExecution{};
    // The trajectory selected by the source phrase is the authoritative skip test.
    developSkipped = naturalTrajectory ==
        GroovePuterRhythm::phraseTrajectoryForLaw(
            Law::DevelopReturn, recipe.materialization.level);
    CycleStatus graphSectionStatus = CycleStatus::CommittedNow;
    if (!developSkipped && (graphSectionStatus = prepareGraphCycleSection(
            engine, scene, recipe, GroovePuterHarmony::SectionIntent::Develop,
            keptGraphState.terminal, keptGraphState.terminalTonal,
            keptGraphState.recent, Law::DevelopReturn, developGraph,
            developMetadata, developExecution)) != CycleStatus::CommittedNow) {
      return refuse(graphSectionStatus);
    }
    GroovePuterHarmony::RecentHarmonyMemory breakRecent = keptGraphState.recent;
    GroovePuterHarmony::HarmonicState breakCurrent = keptGraphState.terminal;
    GroovePuterHarmony::TonalContext breakTonal = keptGraphState.terminalTonal;
    if (!developSkipped) {
      const GroovePuterHarmony::ResolvedRouteView developRoute{
          developGraph.events, developGraph.eventCount,
          keptGraphState.home, keptGraphState.homeTonal};
      if (GroovePuterHarmony::commitAcceptedRoute(breakRecent, developRoute) !=
          GroovePuterHarmony::HarmonyStatus::Ready) {
        return refuse(CycleStatus::Failed);
      }
      breakCurrent = developMetadata.terminal;
      breakTonal = developMetadata.terminalTonal;
    }
    graphSectionStatus = prepareGraphCycleSection(
            engine, scene, recipe, GroovePuterHarmony::SectionIntent::Break,
            breakCurrent, breakTonal, breakRecent, Law::SparseDrift,
            breakGraph, breakMetadata, plannedBreakExecution);
    if (graphSectionStatus != CycleStatus::CommittedNow) {
      return refuse(graphSectionStatus);
    }
    breakSkipped = plannedBreakExecution.phraseTrajectory == naturalTrajectory;
    if (!developSkipped && !appendGraphRoute(cycleGraph, developGraph))
      return refuse(CycleStatus::Failed);
    if (!breakSkipped && !appendGraphRoute(cycleGraph, breakGraph))
      return refuse(CycleStatus::Failed);
    if (developSkipped && breakSkipped) return refuse(CycleStatus::NothingToAdd);

    if (developSkipped) {
      prepared->p1rExecution = plannedBreakExecution;
      cycleGraphMetadata = breakMetadata;
    } else {
      prepared->p1rExecution = developExecution;
      cycleGraphMetadata = developMetadata;
      if (!breakSkipped) {
        offsetGraphExecutionOrdinals(plannedBreakExecution, developGraph.eventCount);
        breakExecution = plannedBreakExecution;
        cycleGraphMetadata.terminal = breakMetadata.terminal;
        cycleGraphMetadata.terminalTonal = breakMetadata.terminalTonal;
      }
    }
    cycleGraphMetadata.home = keptGraphState.home;
    cycleGraphMetadata.homeTonal = keptGraphState.homeTonal;
  } else {
    const auto build = [&](GroovePuterRhythm::PreparedPhraseExecution& execution,
                           GroovePuterRhythm::PhraseEvolutionLawId law) {
      if (GroovePuterRhythm::preparePhraseExecution(
              recipe.genre, recipe.materialization,
              recipe.phraseGenerationIdentity, kCycleSectionBars,
              scratch, execution) !=
          GroovePuterRhythm::PhraseExecutionStatus::Ready) {
        return CycleStatus::Failed;
      }
      return statusForLaw(
          GroovePuterRhythm::applyPhraseLawToExecution(execution, law));
    };
    CycleStatus built = build(prepared->p1rExecution, Law::DevelopReturn);
    if (built != CycleStatus::CommittedNow) return refuse(built);
    developSkipped = prepared->p1rExecution.phraseTrajectory == naturalTrajectory;
    GroovePuterRhythm::PreparedPhraseExecution* const breakSlot =
        developSkipped ? &prepared->p1rExecution : &breakExecution;
    built = build(*breakSlot, Law::SparseDrift);
    if (built != CycleStatus::CommittedNow) return refuse(built);
    breakSkipped = breakSlot->phraseTrajectory == naturalTrajectory;
  }
  if (developSkipped && breakSkipped) return refuse(CycleStatus::NothingToAdd);
  const bool twoSections = !developSkipped && !breakSkipped;
  const uint8_t kCycleBars = twoSections ? 2 * kCycleSectionBars : kCycleSectionBars;
  output.developSkipped = developSkipped;
  output.breakSkipped = breakSkipped;
  output.bars = kCycleBars;

  const int cycleStart = recipe.songStart + recipe.bars;
  prepared->request.bars = kCycleBars;
  prepared->request.songStart = cycleStart;
  prepared->request.pageIndex = recipe.pageIndex;
  prepared->request.forceSingleBarRows = true;
  prepared->songSlot = recipe.songSlot;
  prepared->audibleSongRow = engine.currentSongPosition();
  prepared->baseRevision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  prepared->selectionTarget = captureTarget(scenes);
  prepared->genre = recipe.genre;
  prepared->useP1RRoute = true;
  prepared->result.bars = kCycleBars;
  prepared->result.songStart = cycleStart;

  if (cycleStart + kCycleBars > Song::kMaxPositions ||
      !PhraseGenerator::songRowsAreAvailable(
          scene.songs[recipe.songSlot], cycleStart, kCycleBars)) {
    return refuse(CycleStatus::RowsOccupied);
  }
  prepared->firstLocalSlot = SlotReuse::findRun(
      engine, scene, recipe.pageIndex, kCycleBars);
  if (prepared->firstLocalSlot < 0) return refuse(CycleStatus::NoSafeSlots);

  // PREFLIGHT: prove all eight bars materialize before any destination is touched.
  {
    PhraseGenerator::PhraseBar preflightScratch{};
    for (uint8_t bar = 0; bar < kCycleBars; ++bar) {
      const bool second = twoSections && bar >= kCycleSectionBars;
      const int localSlot = prepared->firstLocalSlot + bar;
      const int globalPattern = songPatternFromPageBankIndex(
          recipe.pageIndex,
          localSlot / Bank<SynthPattern>::kPatterns,
          localSlot % Bank<SynthPattern>::kPatterns);
      if (!GeneratedPhraseP1R::materializeOneBar(
              engine, second ? breakExecution : prepared->p1rExecution,
              static_cast<uint8_t>(second ? bar - kCycleSectionBars : bar),
              static_cast<int16_t>(globalPattern), preflightScratch,
              graphRequested ? &cycleGraph : nullptr)) {
        return refuse(CycleStatus::Failed);
      }
    }
  }

  if (!preparedTargetStillCommitSafe(engine, *prepared)) {
    return refuse(CycleStatus::TargetChanged);
  }

  const auto reservation = PatternPagingService::reserveMaterialIds(kCycleBars);
  if (!reservation.valid()) return refuse(CycleStatus::ReservationFailed);
  prepared->synthAReservation = reservation;
  GroovePuterMaterial::MaterialIdReservation synthBReservation{};
  if (graphRequested) {
    synthBReservation = PatternPagingService::reserveMaterialIds(kCycleBars);
    if (!synthBReservation.valid()) return refuse(CycleStatus::ReservationFailed);
    cycleGraph.materialId = reservation.idAt(0).value;
    GraphContinuationContext continuation{};
    continuation.valid = true;
    continuation.songIdentity = keptGraphState.songIdentity;
    continuation.current = keptGraphState.terminal;
    continuation.currentTonal = keptGraphState.terminalTonal;
    continuation.recent = keptGraphState.recent;
    GroovePuterHarmony::SongHarmonicState cycleHarmonicState{};
    if (!prepareGraphSongHarmonicState(
            engine, *prepared, cycleGraph, cycleGraphMetadata,
            synthBReservation, continuation, cycleHarmonicState,
            twoSections ? &breakExecution : nullptr,
            twoSections ? kCycleSectionBars : 0) ||
        PatternPagingService::saveSongHarmonicState(cycleHarmonicState) !=
            SongHarmonicStorageStatus::Ok) {
      return refuse(CycleStatus::Failed);
    }
  }

  const GeneratedPhraseUndoPayload before = captureUndo(scene, *prepared);
  auto&& applyGuard = guard;
  GroovePuterMaterial::GeneratedSynthAOriginCandidate originCandidate =
      beginOriginCandidate(*prepared);

  if (engine.isPlaying()) {
    if (!GroovePuterRhythm::PhraseLiveArrangementDetail::armPhraseActivation(
            engine, lease.slot, prepared->selectionTarget, prepared->songSlot,
            cycleStart, kCycleBars, prepared->audibleSongRow)) {
      return refuse(CycleStatus::TargetChanged);
    }
  }

  const bool committed = GroovePuterUndo::undoOwner().commitPrepared(
      GroovePuterUndo::UndoKind::Generation,
      before,
      [&]() {
        const auto apply = [&]() {
          applyPreparedPersistent(
              engine, engine.sceneManager().currentScene(), *prepared,
              &originCandidate, twoSections ? &breakExecution : nullptr,
              kCycleSectionBars,
              graphRequested ? &cycleGraph : nullptr,
              synthBReservation);
        };
        applyGuard(apply);
      }, GroovePuterUndo::Retention::Exclusive);
  if (!committed) {
    if (engine.isPlaying()) {
      GroovePuterRhythm::PhraseLiveArrangementDetail::abortPhraseActivation(
          lease.slot, GroovePuterRhythm::QuantizedGenerationStatus::Busy);
      output.status = CycleStatus::Busy;
      return output;
    }
    return refuse(CycleStatus::Busy);
  }

  if (!engine.publishGeneratedSynthAOrigin(originCandidate)) {
    engine.clearGeneratedSynthAOrigin();
  }
  engine.setGeneratedPhraseCycleStart(static_cast<int16_t>(cycleStart));

  if (!engine.isPlaying()) {
    releaseWriteSlot(lease.slot);
    engine.setSongMode(true);
    engine.setSongPlaybackSlot(prepared->songSlot);
    engine.setSongPosition(cycleStart);
    output.status = CycleStatus::CommittedNow;
    return output;
  }
  GroovePuterRhythm::PhraseLiveArrangementDetail::completePhraseActivation(
      lease.slot, GroovePuterUndo::undoOwner().committedRevision());
  output.status = CycleStatus::PendingNextBar;
  return output;
}

inline std::size_t preparedPhraseArrangementSize() {
  return sizeof(PreparedPhraseArrangement);
}

inline std::size_t generatedPhraseUndoPayloadSize() {
  return sizeof(GeneratedPhraseUndoPayload);
}

inline TakeRerollStatus beginTakeReroll(
    MiniAcid& engine, GroovePuterMaterial::TakeRerollSession& session) {
  session = GroovePuterMaterial::TakeRerollSession{};
  const Scene& scene = engine.sceneManager().currentScene();
  const GenreSettings resolvedGenre = GroovePuterRhythm::resolveGenreHarmony(
      scene.genre, static_cast<uint8_t>(scene.generatorParams.scale)).settings;
  if (GroovePuterRhythm::selectStrongRhythmRoute(resolvedGenre) ==
      GroovePuterRhythm::StrongRhythmRoute::Legacy)
    return TakeRerollStatus::LegacyRoute;
  const auto* recipe = engine.generatedPhraseRecipe();
  if (recipe == nullptr || recipe->bars != 4 || recipe->cycleSongStart >= 0 ||
      recipe->pageIndex != engine.currentPageIndex() ||
      recipe->songSlot != std::clamp(engine.sceneManager().currentScene().activeSongSlot, 0, 1))
    return TakeRerollStatus::TargetChanged;
  if (GroovePuterRhythm::selectStrongRhythmRoute(recipe->genre) ==
      GroovePuterRhythm::StrongRhythmRoute::Legacy)
    return TakeRerollStatus::LegacyRoute;
  if (!ownsCurrentUndoReceipt()) return TakeRerollStatus::StaleUndo;
  GeneratedPhraseUndoPayload receipt{};
  if (!GroovePuterUndo::undoOwner().read(
          GroovePuterUndo::UndoKind::Generation, receipt) ||
      receipt.pageIndex != recipe->pageIndex || receipt.songSlot != recipe->songSlot ||
      receipt.songStart != recipe->songStart || receipt.firstLocalSlot != recipe->firstLocalSlot ||
      receipt.bars != recipe->bars) return TakeRerollStatus::StaleUndo;
  session.recipe = *recipe;
  session.sceneRevision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  session.active = true;
  return TakeRerollStatus::Applied;
}

namespace TakeRerollDetail {
inline bool slotHasExternalSongReference(const Scene& scene,
                                         const GroovePuterMaterial::GeneratedPhraseRecipe& recipe,
                                         int localSlot) {
  const int bank = localSlot / Bank<SynthPattern>::kPatterns;
  const int index = localSlot % Bank<SynthPattern>::kPatterns;
  const int global = songPatternFromPageBankIndex(recipe.pageIndex, bank, index);
  for (int songIndex = 0; songIndex < 2; ++songIndex) {
    const Song& song = scene.songs[songIndex];
    for (int row = 0; row < song.length && row < Song::kMaxPositions; ++row) {
      if (recipe.songStart >= 0 && songIndex == recipe.songSlot && row >= recipe.songStart &&
          row < recipe.songStart + recipe.bars) continue;
      for (int track = 0; track < 3; ++track)
        if (song.positions[row].patterns[track] == global) return true;
    }
  }
  return false;
}
inline GenreSettings barGenre(const GenreSettings& common,
                              const GroovePuterMaterial::TakeBarSettings& bar) {
  auto settings = common;
  if (bar.recipe) settings.recipe = bar.recipe - 1;
  if (bar.rhythmSet) {
    settings.rhythmSelectionMode = static_cast<uint8_t>(bar.rhythmId
        ? GroovePuterRhythm::RhythmSelectionMode::Manual
        : GroovePuterRhythm::RhythmSelectionMode::Auto);
    settings.rhythmArchetypeId = bar.rhythmId;
  }
  return settings;
}

inline bool selectBar(const GroovePuterMaterial::GeneratedPhraseRecipe& r,
                      const GenreSettings& settings,
                      GroovePuterRhythm::StrongRhythmFrozenSelection& selection) {
  using namespace GroovePuterRhythm;
  if (!isRecipeAvailable(static_cast<GenerativeMode>(r.genre.generativeMode), settings.recipe) ||
      (settings.rhythmSelectionMode == static_cast<uint8_t>(RhythmSelectionMode::Manual) &&
       !isRhythmCompatible(settings, settings.rhythmArchetypeId))) return false;
  StrongRhythmMigrationContext context{};
  context.level = r.materialization.level;
  context.generationAttemptOrdinal = r.materialization.generationAttemptOrdinal;
  context.feelProfile = r.materialization.feelProfile;
  context.feelAmount = r.materialization.feelAmount;
  context.tonalMaterializationEnabled = r.materialization.tonalMaterializationEnabled;
  context.rootPitchClass = r.materialization.rootPitchClass;
  context.scaleTypeValue = r.materialization.scaleTypeValue;
  PhraseLengthRequestResult length{};
  return resolveStrongRhythmFrozenSelectionForPhraseBars(settings, context,
      r.phraseGenerationIdentity, r.bars, length, selection).status ==
          StrongRhythmMigrationStatus::Applied && length.effectivePhraseBars == r.bars;
}

// The bar consumes the TAKE's exact progression and clock. Test membership
// in the recipe's supported pool, not a fresh random draw from that pool.
inline bool compatibleRecipe(const GroovePuterMaterial::GeneratedPhraseRecipe& r,
    uint8_t bar, const GroovePuterMaterial::TakeBarSettings& overrides) {
  using namespace GroovePuterRhythm;
  if (bar >= 4 || r.bars != 4) return false;
  const auto settings = barGenre(r.genre, overrides);
  StrongRhythmFrozenSelection candidate{};
  if (!selectBar(r, settings, candidate)) return false;
  if (settings.recipe == r.genre.recipe) return true;
  if (r.genre.harmonicStrategy == 1)
    return GroovePuterHarmony::graphRouteCapability(settings, r.materialization.scaleTypeValue)
        == GroovePuterHarmony::PhraseGraphRouteBuildStatus::Ready;
  StrongRhythmFrozenSelection original{};
  if (!selectBar(r, r.genre, original)) return false;
  const auto pool = generationProfileFor(settings).progressions;
  for (int i = 0; i < pool.count; ++i)
    if (pool.candidates[i].weight && pool.candidates[i].id ==
        static_cast<uint8_t>(original.composition.progression)) return true;
  return false;
}

// Score audible attacks. Ignore accent, timing and velocity-only changes.
// Silence shared by two drum patterns contributes nothing to either count.
inline int contrast(const PhraseGenerator::PhraseBar& prior,
                    const PhraseGenerator::PhraseBar& next, int lane, uint8_t voicing = 0) {
  int changed = 0;
  if (lane) {
    const auto& a = lane == 1 ? prior.synthA : prior.synthB;
    const auto& b = lane == 1 ? next.synthA : next.synthB;
    const int start = voicing >= GenreIdiom::lead_register::LowerEnd
        ? GenreIdiom::lead_register::lastAttack(a) : 0;
    const int delta = GenreIdiom::lead_register::delta(voicing);
    for (int i = 0; i < SynthPattern::kSteps; ++i) {
      const int note = a.steps[i].note;
      const int written = note >= 0 && i >= start ? note - delta : note;
      changed += written != b.steps[i].note;
    }
    return changed * 100 / SynthPattern::kSteps;
  }
  int hits = 0;
  for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
    for (int i = 0; i < DrumPattern::kSteps; ++i) {
      const bool a = prior.drums.voices[v].steps[i].hit;
      const bool b = next.drums.voices[v].steps[i].hit;
      hits += a || b;
      changed += a != b;
    }
  }
  return hits ? (changed * 100 + hits - 1) / hits : 0;
}

// A transient view of a single lead bar. A tied step extends the attack,
// while two independent strikes of the same pitch remain two attacks.
struct LeadFigure {
  uint8_t count = 0;
  uint8_t onset[SynthPattern::kSteps]{}, length[SynthPattern::kSteps]{};
  int8_t pitch[SynthPattern::kSteps]{};
};

inline LeadFigure leadFigure(const SynthPattern& pattern, uint8_t voicing = 0) {
  LeadFigure line{};
  const int start = voicing >= GenreIdiom::lead_register::LowerEnd
      ? GenreIdiom::lead_register::lastAttack(pattern) : 0;
  const int delta = GenreIdiom::lead_register::delta(voicing);
  const auto attacks = GenreIdiom::genre_lab::cells::onsetMask(pattern);
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    if (attacks & (1u << s)) {
      const auto i = line.count++;
      line.onset[i] = s;
      line.length[i] = 1;
      line.pitch[i] = MiniAcid::legacyLeadRegisterNote(pattern.steps[s].note - (s >= start ? delta : 0));
    } else if (line.count && pattern.steps[s].note != -1) {
      const auto last = line.count - 1;
      if (line.onset[last] + line.length[last] == s) ++line.length[last];
    }
  }
  return line;
}

inline int interval(const LeadFigure& line, int i) {
  return line.pitch[i] - line.pitch[i - 1];
}

// Rank a new line by its audible motion. Use the old grid contrast (0..100)
// to break ties within a musical preference, never to outrank that preference.
constexpr int kLeadBand = 101;
constexpr int kNewLead = 3 * kLeadBand;
inline int leadContrast(const LeadFigure& prior, const LeadFigure& next,
                        const LeadFigure& opening, uint8_t bar, int movement) {
  if (!next.count) return 0;
  // Grid contrast only compares pitch. An independent attack in place of
  // a same-pitch slide changes the rhythm even with an identical pitch grid.
  if (!movement && prior.count == next.count &&
      std::equal(next.onset, next.onset + next.count, prior.onset)) return 0;
  if (!prior.count) return kNewLead + movement;
  if (next.count == 1) {
    const bool changed = prior.count == 1 && next.pitch[0] != prior.pitch[0];
    return (changed ? 3 : 1) * kLeadBand + movement;
  }
  bool melody = prior.count != next.count;
  bool pulse = melody;
  for (int i = 1; i < std::min(prior.count, next.count); ++i) {
    melody |= interval(prior, i) != interval(next, i);
    pulse |= prior.onset[i] - prior.onset[i - 1] != next.onset[i] - next.onset[i - 1] ||
             prior.length[i - 1] != next.length[i - 1];
  }
  // When two fresh B3 lines move equally far on the grid, prefer one that
  // echoes the actual B1. KEEP must not force B3 to repeat its last line.
  if (melody && bar == 2 && opening.count == next.count) {
    bool echoes = true;
    for (int i = 1; i < next.count; ++i) {
      const int a = interval(opening, i), b = interval(next, i);
      if (a != b && (a * b <= 0 || std::abs(a - b) > 2)) echoes = false;
    }
    if (echoes) return kNewLead + movement + 1;
  }
  return (melody ? 3 : pulse ? 2 : 1) * kLeadBand + movement;
}

inline bool transpose(SynthPattern& pattern,
    const GroovePuterRhythm::PhraseExecutionMaterializationSettings& from,
    const GroovePuterRhythm::PhraseExecutionMaterializationSettings& to) {
  const auto oldScale = GroovePuterRhythm::scaleDefinitionFor(from.scaleTypeValue);
  const auto newScale = GroovePuterRhythm::scaleDefinitionFor(to.scaleTypeValue);
  for (auto& step : pattern.steps) {
    if (step.note < 0) continue;
    // Include the next tonic. A tie belongs to the lower degree, so a
    // chromatic passing tone keeps its signed displacement from that degree.
    const int interval = (step.note + 12 - from.rootPitchClass) % 12;
    int degree = 0, offset = interval;
    for (int i = 1; i <= oldScale.count; ++i) {
      const int delta = interval - (i == oldScale.count ? 12 : oldScale.intervals[i]);
      if (std::abs(delta) < std::abs(offset)) {
        degree = i;
        offset = delta;
      }
    }
    // Shorter scales saturate at the final degree of this octave.
    const int mapped = degree == oldScale.count ? 12 :
        newScale.intervals[std::min(degree, int(newScale.count) - 1)];
    const int pitch = step.note - from.rootPitchClass - interval +
                      to.rootPitchClass + mapped + offset;
    // Refuse a tonic shift beyond MIDI range. A mode's accidental can
    // otherwise push a boundary note one semitone past the endpoint.
    const int shifted = step.note - from.rootPitchClass + to.rootPitchClass;
    if (shifted < 0 || shifted > 127) return false;
    step.note = std::clamp(pitch, 0, 127);
  }
  return true;
}
}  // namespace TakeRerollDetail

inline bool copyTakeCells(MiniAcid& engine,
    GroovePuterMaterial::TakeRerollSession& session, int bar, int row) {
  session.clipboard = {};
  if (!session.active || bar < 0 || bar >= 4 || row < 0 || row > 3 ||
      !(session.onBars & (1u << bar)) || session.recipe.pageIndex != engine.currentPageIndex() ||
      (!session.draft && (!ownsCurrentUndoReceipt() ||
       session.sceneRevision != GroovePuterUndo::undoOwner().committedRevision() ||
       session.sceneRevision != GroovePuterState::sceneRevisionSnapshot().currentRevision)))
    return false;
  session.clipboard = {true, static_cast<uint8_t>(bar), static_cast<uint8_t>(row)};
  return true;
}

// allowPlayback is set only by the key change, which stages every prepared
// buffer before it publishes anything. Every other draft edit still refuses
// while the transport runs.
inline TakeRerollStatus validateTakeEdit(MiniAcid& engine,
    const GroovePuterMaterial::TakeRerollSession& session, uint16_t openMask,
    bool allowPlayback = false) {
  if (!session.active) return TakeRerollStatus::InactiveSession;
  openMask &= session.enabledCells();
  if (openMask == 0) return TakeRerollStatus::NoOpenCells;
  if (!allowPlayback && engine.isPlaying()) return TakeRerollStatus::TargetChanged;
  const auto& recipe = session.recipe;
  Scene& scene = engine.sceneManager().currentScene();
  if ((session.draft && session.sceneGeneration != SceneManager::replaceGeneration()) ||
      recipe.pageIndex != engine.currentPageIndex() || recipe.songSlot != engine.activeSongSlot() ||
      recipe.firstLocalSlot < 0 || recipe.firstLocalSlot + 4 > kPatternsPerPage ||
      recipe.bars != 4) return TakeRerollStatus::TargetChanged;
  for (int bar = 0; bar < 4; ++bar)
    if ((openMask & (0x111u << bar)) && TakeRerollDetail::slotHasExternalSongReference(
            scene, recipe, recipe.firstLocalSlot + bar)) return TakeRerollStatus::SharedSlot;
  if (session.draft) return TakeRerollStatus::Applied;
  const auto revision = GroovePuterState::sceneRevisionSnapshot();
  auto& owner = GroovePuterUndo::undoOwner();
  if (!ownsCurrentUndoReceipt() || owner.committedRevision() != revision.currentRevision ||
      session.sceneRevision != revision.currentRevision)
    return TakeRerollStatus::StaleUndo;

  GeneratedPhraseUndoPayload targetReceipt{};
  if (!owner.read(GroovePuterUndo::UndoKind::Generation, targetReceipt))
    return TakeRerollStatus::StaleUndo;
  if (targetReceipt.pageIndex != recipe.pageIndex ||
      targetReceipt.songSlot != recipe.songSlot ||
      targetReceipt.songStart != recipe.songStart ||
      targetReceipt.firstLocalSlot != recipe.firstLocalSlot ||
      targetReceipt.bars != recipe.bars)
    return TakeRerollStatus::StaleUndo;
  if (engine.currentPageIndex() != recipe.pageIndex ||
      std::clamp(scene.activeSongSlot, 0, 1) != recipe.songSlot || recipe.bars != 4 ||
      !undoTargetAvailable(engine.sceneManager(), targetReceipt))
    return TakeRerollStatus::TargetChanged;
  return TakeRerollStatus::Applied;
}

// Draft edits are transient. Already placed phrases also update their durable
// participant versions and live Undo receipt.
template<class Rebuild, class Guard>
TakeRerollStatus publishTakeCells(MiniAcid& engine,
    GroovePuterMaterial::TakeRerollSession& session, uint16_t effectiveMask,
    GroovePuterHarmony::SongHarmonicState& storedGraphState,
    PhraseGenerator::PhraseBar& scratch,
    PhraseRuntime::RuntimePatternEventBuffer& runtimeA,
    PhraseRuntime::RuntimePatternEventBuffer& runtimeB, Rebuild& rebuildBar, Guard& guard) {
  const auto& recipe = session.recipe;
  auto& scene = engine.sceneManager().currentScene();
  auto& owner = GroovePuterUndo::undoOwner();
  const bool graphRoute = !session.draft && recipe.genre.harmonicStrategy == 1;
  // Rollback needs only the participant versions this reroll changes, not a second state copy.
  GroovePuterMaterial::MaterialVersionToken oldVersions[
      GroovePuterHarmony::kMaxSongHarmonyParticipants]{};
  for (uint8_t p = 0; p < storedGraphState.participantCount; ++p)
    oldVersions[p] = storedGraphState.participants[p].version;
  GroovePuterMaterial::MaterialId oldGraphAnchor{};
  GroovePuterMaterial::MaterialVersionToken oldGraphAnchorVersion{};
  bool graphStateStaged = false;
  if (graphRoute && (effectiveMask & 0x0FF0u)) {
    for (uint8_t p = 0; p < storedGraphState.participantCount; ++p) {
      const auto& anchor = storedGraphState.participants[p];
      if (anchor.track == 0 && anchor.songPosition == storedGraphState.startPosition) {
        oldGraphAnchor = anchor.materialId;
        oldGraphAnchorVersion = anchor.version;
        break;
      }
    }
    // Rebuild each prepared bar outside the guard and derive the participant
    // versions from exactly the patterns that will be copied at commit.
    for (uint8_t bar = 0; bar < 4; ++bar) {
      if (!rebuildBar(bar, true)) return TakeRerollStatus::PreparationFailed;
      for (uint8_t p = 0; p < storedGraphState.participantCount; ++p) {
        auto& participant = storedGraphState.participants[p];
        if (participant.songPosition != recipe.songStart + bar || participant.track > 1)
          continue;
        const uint16_t bit = static_cast<uint16_t>(1u << ((participant.track + 1u) * 4u + bar));
        if (!(effectiveMask & bit)) continue;
        const SynthPattern& pattern = participant.track == 0 ? scratch.synthA : scratch.synthB;
        participant.version = GroovePuterMaterial::versionForPattern(pattern);
      }
    }
    bool hasNewAnchor = false;
    for (uint8_t p = 0; p < storedGraphState.participantCount; ++p) {
      const auto& anchor = storedGraphState.participants[p];
      hasNewAnchor |= anchor.track == 0 && anchor.songPosition == storedGraphState.startPosition;
    }
    if (!hasNewAnchor || PatternPagingService::saveSongHarmonicState(
            storedGraphState, true) != SongHarmonicStorageStatus::Ok)
      return TakeRerollStatus::GraphStateUnavailable;
    graphStateStaged = true;
  }

  auto publish = [&] {
    for (uint8_t bar = 0; bar < 4; ++bar) {
      if (!(effectiveMask & (0x111u << bar))) continue;
      if (!rebuildBar(bar, true)) continue; // deterministic preflight above
      const int local = recipe.firstLocalSlot + bar;
      const int bank = local / Bank<SynthPattern>::kPatterns;
      const int index = local % Bank<SynthPattern>::kPatterns;
      const uint16_t barMask = static_cast<uint16_t>(0x111u << bar);
      const uint64_t ledgerToken = !session.draft
          ? GroovePuterMaterial::slotContentToken(
                scratch.drums, scratch.synthA, scratch.synthB)
          : 0;
      auto&& applyGuard = guard;
      applyGuard([&]() {
        if (effectiveMask & (1u << bar)) scene.drumBanks[bank].patterns[index] = scratch.drums;
        if (effectiveMask & (1u << (4u + bar))) {
          scene.synthABanks[bank].patterns[index] = scratch.synthA;
          (void)engine.publishPreparedPatternRuntimeEvents(0, bank, index, runtimeA);
        }
        if (effectiveMask & (1u << (8u + bar))) {
          scene.synthBBanks[bank].patterns[index] = scratch.synthB;
          (void)engine.publishPreparedPatternRuntimeEvents(1, bank, index, runtimeB);
        }
        if (!session.draft && (effectiveMask & barMask))
          engine.generatedLedgerForReuseModule().set(local, recipe.pageIndex, ledgerToken);
      });
    }
    if (session.draft) return;
    auto&& applyGuard = guard;
    applyGuard([&]() {
      if (effectiveMask & 0x0F0u) engine.clearGeneratedSynthAOrigin();
      engine.clearGeneratedPatternHarmony();
    });
  };
  if (session.draft) {
    publish();
    return TakeRerollStatus::Applied;
  }
  const bool committed = owner.amendPrepared<GeneratedPhraseUndoPayload>(
      GroovePuterUndo::UndoKind::Generation, publish);
  if (!committed) {
    if (graphStateStaged) {
      for (uint8_t p = 0; p < storedGraphState.participantCount; ++p) {
        const auto& anchor = storedGraphState.participants[p];
        if (anchor.track == 0 && anchor.songPosition == storedGraphState.startPosition &&
            (anchor.materialId != oldGraphAnchor || anchor.version != oldGraphAnchorVersion))
          (void)PatternPagingService::removeSongHarmonicState(storedGraphState.songSlot,
              storedGraphState.startPosition, anchor.materialId, anchor.version);
      }
      for (uint8_t p = 0; p < storedGraphState.participantCount; ++p)
        storedGraphState.participants[p].version = oldVersions[p];
      (void)PatternPagingService::saveSongHarmonicState(storedGraphState, true);
    }
    return TakeRerollStatus::StaleUndo;
  }
  if (graphStateStaged) {
    for (uint8_t p = 0; p < storedGraphState.participantCount; ++p) {
      const auto& anchor = storedGraphState.participants[p];
      if (anchor.track == 0 && anchor.songPosition == storedGraphState.startPosition &&
          (anchor.materialId != oldGraphAnchor || anchor.version != oldGraphAnchorVersion))
        (void)PatternPagingService::removeSongHarmonicState(
            storedGraphState.songSlot, storedGraphState.startPosition,
            oldGraphAnchor, oldGraphAnchorVersion);
    }
  }
  session.sceneRevision = owner.committedRevision();
  return TakeRerollStatus::Applied;
}

template<class Guard>
TakeRerollStatus pasteTakeCells(MiniAcid& engine,
    GroovePuterMaterial::TakeRerollSession& session, int destination, Guard&& guard) {
  const auto clip = session.clipboard;
  session.clipboard.armed = false;
  if (!clip.armed || destination < 0 || destination >= 4 || clip.source >= 4 ||
      clip.row > 3 || !(session.onBars & (1u << clip.source)) ||
      !(session.onBars & (1u << destination))) return TakeRerollStatus::TargetChanged;
  const uint16_t mask = clip.maskAt(destination);
  const auto status = validateTakeEdit(engine, session, mask | clip.maskAt(clip.source));
  if (status != TakeRerollStatus::Applied) return status;
  const auto& r = session.recipe;
  const auto& scene = engine.sceneManager().currentScene();
  GroovePuterHarmony::SongHarmonicState graph{};
  if (!session.draft && r.genre.harmonicStrategy == 1 && (mask & 0xff0) &&
      !loadGraphSongHarmonicStateAt(engine, scene, r.songSlot, r.songStart, 4, graph))
    return TakeRerollStatus::GraphStateUnavailable;
  const int from = r.firstLocalSlot + clip.source;
  const int to = r.firstLocalSlot + destination;
  constexpr int n = Bank<SynthPattern>::kPatterns;
  PhraseGenerator::PhraseBar result{};
  const int a = mask & 0xf0 ? from : to;
  const int b = mask & 0xf00 ? from : to;
  const int drums = mask & 15 ? from : to;
  result.synthA = scene.synthABanks[a/n].patterns[a%n];
  result.synthB = scene.synthBBanks[b/n].patterns[b%n];
  result.drums = scene.drumBanks[drums/n].patterns[drums%n];
  PhraseRuntime::RuntimePatternEventBuffer ra{}, rb{};
  if (((mask & 0xf0) && !engine.preparePatternRuntimeEvents(0, result.synthA, ra)) ||
      ((mask & 0xf00) && !engine.preparePatternRuntimeEvents(1, result.synthB, rb)))
    return TakeRerollStatus::PreparationFailed;
  auto ready = [](int, bool) { return true; };
  const auto pasted = publishTakeCells(engine, session, mask, graph, result, ra, rb, ready, guard);
  if (pasted == TakeRerollStatus::Applied && (mask & 0xf00))
    session.bars[destination].leadVoicing = session.bars[clip.source].leadVoicing;
  return pasted;
}

// A draft has no persistent GRAPH participants until placement. Stage both
// voices for every enabled bar before publishing any part of the new key.
template<class Guard>
TakeRerollStatus transposeTakeDraft(MiniAcid& engine,
    GroovePuterMaterial::TakeRerollSession& session, uint8_t root, uint8_t scale,
    Guard&& guard) {
  using Status = TakeRerollStatus;
  if (!session.draft) return Status::InactiveSession;
  const auto status = validateTakeEdit(engine, session, session.enabledCells() & 0xff0u,
      /*allowPlayback=*/true);
  if (status != Status::Applied) return status;
  if (root >= 12 || !GroovePuterRhythm::isCatalogScaleTypeValue(scale))
    return Status::TransposeFailed;
  auto& applied = session.recipe.materialization;
  if (applied.rootPitchClass == root && applied.scaleTypeValue == scale)
    return Status::Applied;
  auto next = applied;
  next.rootPitchClass = root;
  next.scaleTypeValue = scale;
  auto harmony = GroovePuterRhythm::resolveGenreHarmony(session.recipe.genre, scale);
  if (harmony.graphCapability != GroovePuterHarmony::PhraseGraphRouteBuildStatus::Ready)
    harmony.settings.harmonicStrategy = 0;

  struct Voice {
    SynthPattern pattern;
    PhraseRuntime::RuntimePatternEventBuffer events;
  } staged[4][2]{};
  auto& scene = engine.sceneManager().currentScene();
  constexpr int n = Bank<SynthPattern>::kPatterns;
  for (int bar = 0; bar < 4; ++bar) {
    if (!(session.onBars & (1u << bar))) continue;
    const int slot = session.recipe.firstLocalSlot + bar;
    for (int v = 0; v < 2; ++v) {
      auto& voice = staged[bar][v];
      voice.pattern = (v ? scene.synthBBanks : scene.synthABanks)[slot/n].patterns[slot%n];
      if (!TakeRerollDetail::transpose(voice.pattern, applied, next))
        return Status::TransposeFailed;
      if (!engine.preparePatternRuntimeEvents(v, voice.pattern, voice.events))
        return Status::PreparationFailed;
      // Refuse before the guard if the publish would be refused, so that no
      // partial publication can happen.
      if (!engine.canPublishPreparedPatternRuntimeEvents(v, slot/n, slot%n))
        return Status::PreparationFailed;
    }
  }
  bool published = true;
  guard([&] {
    for (int bar = 0; bar < 4; ++bar) {
      if (!(session.onBars & (1u << bar))) continue;
      const int slot = session.recipe.firstLocalSlot + bar;
      for (int v = 0; v < 2; ++v) {
        const auto& voice = staged[bar][v];
        (v ? scene.synthBBanks : scene.synthABanks)[slot/n].patterns[slot%n] = voice.pattern;
        published = engine.publishPreparedPatternRuntimeEvents(
                        v, slot/n, slot%n, voice.events) && published;
      }
    }
    scene.generatorParams.scaleRoot = root;
    scene.generatorParams.scale = static_cast<ScaleType>(scale);
  });
  if (!published) return Status::PreparationFailed;
  applied = next;
  session.recipe.genre = harmony.settings;
  session.clipboard.armed = false;
  return Status::Applied;
}

template <typename Guard>
TakeRerollStatus rerollOpenTakeCells(
    MiniAcid& engine, GroovePuterMaterial::TakeRerollSession& session,
    uint16_t openMask, Guard&& guard, const GenreSettings* pending = nullptr,
    bool* fixedDrums = nullptr) {
  if (!GroovePuterState::legacyGenerationAllowed()) return TakeRerollStatus::InactiveSession;
  if (fixedDrums) *fixedDrums = false;
  session.clipboard.armed = false;
  auto recipe = session.recipe;
  Scene& scene = engine.sceneManager().currentScene();
  if (session.draft) {
    recipe.genre = GroovePuterRhythm::resolveGenreHarmony(
        pending ? *pending : session.recipe.genre,
        static_cast<uint8_t>(scene.generatorParams.scale)).settings;
    recipe.materialization = GeneratedPhraseP1R::materializationSettingsFor(
        scene, GroovePuterState::currentGenerationLevel(),
        recipe.materialization.generationAttemptOrdinal);
    const auto& old = session.recipe.materialization;
    if (old.rootPitchClass != recipe.materialization.rootPitchClass ||
        old.scaleTypeValue != recipe.materialization.scaleTypeValue) {
      return TakeRerollStatus::ContextChanged;
    }
  }
  openMask &= session.enabledCells();
  const auto status = validateTakeEdit(engine, session, openMask);
  if (status != TakeRerollStatus::Applied) return status;
  if (GroovePuterRhythm::selectStrongRhythmRoute(recipe.genre) ==
      GroovePuterRhythm::StrongRhythmRoute::Legacy)
    return TakeRerollStatus::LegacyRoute;
  const bool graphRoute = recipe.genre.harmonicStrategy ==
      static_cast<uint8_t>(GroovePuterHarmony::HarmonicStrategy::Graph);

  if (!session.draft && (GeneratedPhraseP1R::pitchSourceFingerprint(engine) != recipe.contextFingerprint ||
      !sameGenre(GroovePuterRhythm::resolveGenreHarmony(
          scene.genre, static_cast<uint8_t>(scene.generatorParams.scale)).settings,
          recipe.genre) ||
      !sameSettingsExceptOrdinal(
          GeneratedPhraseP1R::materializationSettingsFor(
              scene, GroovePuterState::currentGenerationLevel(),
              recipe.materialization.generationAttemptOrdinal),
          recipe.materialization))) return TakeRerollStatus::ContextChanged;

  GroovePuterHarmony::SongHarmonicState storedGraphState{};
  // The graph route is read in place from the stored state and
  // the execution scratch lives only while the phrase is prepared.
  if (graphRoute) {
    if (session.draft) {
      GroovePuterHarmony::PreparedPhraseGraphMetadata metadata{};
      GroovePuterRhythm::PhraseExecutionStatus failure{};
      if (!GeneratedPhraseP1R::prepareGraphRoute(engine, scene, recipe.genre, 4,
              recipe.materialization.generationAttemptOrdinal, nullptr, nullptr, nullptr,
              storedGraphState.harmony, metadata, failure))
        return TakeRerollStatus::PreparationFailed;
    } else if (!loadGraphSongHarmonicStateAt(engine, scene, recipe.songSlot,
            recipe.songStart, recipe.bars, storedGraphState))
      return TakeRerollStatus::GraphStateUnavailable;
  }
  GroovePuterRhythm::PreparedPhraseExecution execution{};
  const GroovePuterHarmony::PreparedGraphHarmony* const graphSource =
      graphRoute ? &storedGraphState.harmony : nullptr;
  {
    GroovePuterRhythm::PhraseExecutionScratch executionScratch{};
    if (GroovePuterRhythm::preparePhraseExecution(
            recipe.genre, recipe.materialization, recipe.phraseGenerationIdentity,
            recipe.bars, executionScratch, execution, graphSource) !=
        GroovePuterRhythm::PhraseExecutionStatus::Ready)
      return TakeRerollStatus::PreparationFailed;
  }
  PhraseGenerator::PhraseBar scratch{};
  PhraseGenerator::PhraseBar laneScratch{};
  PhraseRuntime::RuntimePatternEventBuffer runtimeA{}, runtimeB{};
  uint16_t effectiveMask = 0;
  const auto commonSelection = execution.selection;
  const auto commonTrajectory = execution.phraseTrajectory;
  // Initial creation retains the original draw. Audition alternatives only
  // for subsequent draft G presses, and replay just the chosen index.
  const bool vary = session.draft && engine.draftFirstSlot() >= 0;
  constexpr int kMaxDraws = 20;
  constexpr int kIdeaDeck = 10;  // Eight ideas and two weighted slots.
  uint8_t choice[12]{};
  auto levelFor = [&](uint8_t bar) {
    return session.bars[bar].level
        ? static_cast<GroovePuterRhythm::RealizationLevel>(session.bars[bar].level - 1)
        : recipe.materialization.level;
  };
  auto densityFor = [&](uint8_t bar) {
    return session.bars[bar].lively
        ? static_cast<GroovePuterState::GenerationLiveliness>(session.bars[bar].lively - 1)
        : GroovePuterState::generationLiveliness();
  };
  auto scoreLead = [&](uint8_t bar) {
    const auto id = session.bars[bar].recipe ? session.bars[bar].recipe - 1 : recipe.genre.recipe;
    return GenreIdiom::writesPairedGroove(recipe.genre.generativeMode, id) &&
        densityFor(bar) == GroovePuterState::GenerationLiveliness::Normal &&
        levelFor(bar) != GroovePuterRhythm::RealizationLevel::P1Canonical;
  };
  TakeRerollDetail::LeadFigure opening{};
  const bool useOpening = vary && (openMask & (1u << 10)) && (session.onBars & 1u) && scoreLead(2);
  if (useOpening && !(openMask & (1u << 8))) {
    const int slot = recipe.firstLocalSlot;
    constexpr int slots = Bank<SynthPattern>::kPatterns;
    opening = TakeRerollDetail::leadFigure(scene.synthBBanks[slot / slots].patterns[slot % slots],
                                            session.bars[0].leadVoicing);
  }
  bool incompatible = false;
  static_assert(GenreIdiom::lead_register::high == MiniAcid::kLegacyLeadCeiling);
  const auto mode = static_cast<GenerativeMode>(recipe.genre.generativeMode);
  const bool join = session.draft && (openMask & 0xf00u) &&
      (mode == GenerativeMode::House || mode == GenerativeMode::Electro ||
       mode == GenerativeMode::UkGarage);
  // UK Garage carries the two-note pickup in bars 1 and 3. House and
  // Electro keep those openings fixed and fit the replies around them.
  const bool garage = mode == GenerativeMode::UkGarage;
  GenreIdiom::lead_register::Edges anchors[4]{};
  uint8_t voicing[4]{};
  if (join) {
    constexpr int slots = Bank<SynthPattern>::kPatterns;
    for (int bar = 0; bar < 4; ++bar) {
      if (!(session.onBars & (1u << bar))) continue;
      const int slot = recipe.firstLocalSlot + bar;
      anchors[bar] = GenreIdiom::lead_register::edges(
          scene.synthBBanks[slot / slots].patterns[slot % slots]);
    }
  }
  auto rebuildBar = [&](uint8_t bar, bool replay) -> bool {
    const uint16_t mask = replay ? effectiveMask : openMask;
    const uint8_t laneMask = static_cast<uint8_t>(
        ((mask >> bar) & 1u) | (((mask >> (4u + bar)) & 1u) << 1u) |
        (((mask >> (8u + bar)) & 1u) << 2u));
    if (!laneMask) return true;
    // Only replace the realization inputs. The TAKE owns the harmonic
    // source, event clock and phrase plan, including on deterministic replay.
    const auto& overrides = session.bars[bar];
    execution.settings = recipe.genre;
    execution.selection = commonSelection;
    execution.phraseTrajectory = commonTrajectory;
    if (overrides.recipe || overrides.rhythmSet) {
      execution.settings = TakeRerollDetail::barGenre(recipe.genre, overrides);
      if ((!replay && !TakeRerollDetail::compatibleRecipe(recipe, bar, overrides)) ||
          !TakeRerollDetail::selectBar(recipe, execution.settings, execution.selection)) {
        incompatible = true;
        return false;
      }
      execution.selection.composition.progression = commonSelection.composition.progression;
      // An evolved mask from another archetype would hide the chosen rhythm.
      if (!vary && execution.selection.composition.rhythmArchetypeId !=
          commonSelection.composition.rhythmArchetypeId)
        execution.phraseTrajectory = GroovePuterRhythm::kNoTrajectoryId;
    }
    execution.materialization.level = levelFor(bar);
    const int local = recipe.firstLocalSlot + bar;
    const int bank = local / Bank<SynthPattern>::kPatterns;
    const int index = local % Bank<SynthPattern>::kPatterns;
    scratch.drums = scene.drumBanks[bank].patterns[index];
    scratch.synthA = scene.synthABanks[bank].patterns[index];
    scratch.synthB = scene.synthBBanks[bank].patterns[index];
    const uint64_t priorDrums = GroovePuterMaterial::drumContentToken(scratch.drums);
    const auto priorA = GroovePuterMaterial::versionForPattern(scratch.synthA);
    const auto priorB = GroovePuterMaterial::versionForPattern(scratch.synthB);
    for (uint8_t lane = 0; lane < 3; ++lane) {
      if (!(laneMask & (1u << lane))) continue;
      if (!(openMask & (1u << (4 * lane + bar)))) continue;
      const int cell = 4 * lane + bar;
      uint16_t bassMask = 0;
      for (uint8_t step = 0; step < SynthPattern::kSteps; ++step)
        if (scratch.synthA.steps[step].note >= 0)
          bassMask = static_cast<uint16_t>(bassMask | (1u << step));
      using GroovePuterRhythm::DraftVariation;
      auto draw = [&](int candidate) {
        laneScratch = scratch;
        const uint32_t ordinal = session.rerollOrdinal[cell] + 1u + candidate;
        // Stagger template returns across bars so the phrase doesn't
        // alternate wholesale between the template and profile voices.
        auto variation = DraftVariation::None;
        if (vary) {
          variation = !lane ? DraftVariation::Drums :
              (ordinal + bar) % 4 ? DraftVariation::Profile : DraftVariation::Template;
        } else if (!session.draft && candidate >= kIdeaDeck &&
                   execution.selection.composition.rhythmSelectionMode ==
                       GroovePuterRhythm::RhythmSelectionMode::Auto &&
                   !GenreIdiom::writesPairedGroove(execution.settings.generativeMode,
                                                   execution.settings.recipe)) {
          // After a full unchanged deck, try other compatible AUTO rhythms.
          // Keep the recipe's own writer, including its kept-kick/bass rules.
          // Derive the same variation during the publication replay.
          variation = lane ? DraftVariation::Template : DraftVariation::Drums;
        }
        // The old bass belongs to a kept lane only when generating another
        // part. Pass the real kit but let Electro P3 answer its own new bass.
        const auto& genre = execution.settings;
        const bool electroAnswer =
            genre.generativeMode == static_cast<uint8_t>(GenerativeMode::Electro) &&
            (genre.recipe == kBaseRecipeId || genre.recipe == kElectroCorpusRecipeId) &&
            execution.materialization.level == GroovePuterRhythm::RealizationLevel::P3Transformation &&
            variation != DraftVariation::Profile;
        const bool writeBass = lane == 1 &&
            (electroAnswer || GenreIdiom::writesPairedGroove(genre.generativeMode, genre.recipe) ||
             GenreIdiom::writesOstinato(genre.generativeMode, genre.recipe));
        return GroovePuterRhythm::materializePreparedPhraseBar(
            execution, bar,
            static_cast<int16_t>(songPatternFromPageBankIndex(recipe.pageIndex, bank, index)),
            laneScratch.drums, laneScratch.synthA, laneScratch.synthB, graphSource,
            ordinal, &scratch.drums,
            writeBass ? nullptr : &bassMask,
            session.bars[bar].lively,
            variation).status ==
                GroovePuterRhythm::StrongRhythmMigrationStatus::Applied;
      };
      int drawn = -1;
      if (vary && !replay) {
        int best = -1;
        const bool houseLead = lane == 2 &&
            GenreIdiom::writesPairedGroove(execution.settings.generativeMode, execution.settings.recipe);
        const auto density = densityFor(bar);
        const bool compareLead = houseLead && scoreLead(bar);
        const auto priorLine = compareLead ? TakeRerollDetail::leadFigure(scratch.synthB, overrides.leadVoicing)
                                           : TakeRerollDetail::LeadFigure{};
        // If the first draws are identical, cross a whole idea deck
        // even when starting mid-cycle (8 ideas plus two weighted slots).
        for (int candidate = 0; candidate < kMaxDraws; ++candidate) {
          if (!compareLead && candidate >= (houseLead ? 13 : 8) && best > 0) break;
          drawn = -1;
          if (!draw(candidate)) continue;
          drawn = candidate;
          int score = TakeRerollDetail::contrast(scratch, laneScratch, lane,
              lane == 2 ? overrides.leadVoicing : 0);
          if (compareLead)
            score = TakeRerollDetail::leadContrast(priorLine,
                TakeRerollDetail::leadFigure(laneScratch.synthB), opening, bar, score);
          // Erasing every note can score as highly as a new hook. On LIVELY
          // keep that rest as a fallback below any changed, sounding reply.
          if (houseLead && density == GroovePuterState::GenerationLiveliness::Lively &&
              score > 0 && !GenreIdiom::genre_lab::cells::onsetMask(laneScratch.synthB))
            score = 1;
          if (score > best) {
            choice[cell] = candidate;
            best = score;
          }
          // Short House responses leave a deliberately sparse closing bar.
          // Seek six changed steps in the preceding answers when available.
          const bool reply = houseLead && bar != 3;
          const int target = reply ? 37 : 25;
          if (best >= target + (compareLead ? TakeRerollDetail::kNewLead : 0)) break;
        }
        if (best < 0) return false;
        if (!best) continue;
      }
      if (drawn != choice[cell] && !draw(choice[cell])) return false;
      if (lane == 0) scratch.drums = laneScratch.drums;
      else if (lane == 1) scratch.synthA = laneScratch.synthA;
      else {
        scratch.synthB = laneScratch.synthB;
        if (join && bool(bar & 1u) != garage && execution.settings.recipe != kUkGarageCorpusPlusRecipeId &&
            densityFor(bar) == GroovePuterState::GenerationLiveliness::Normal &&
            levelFor(bar) != GroovePuterRhythm::RealizationLevel::P1Canonical) {
          const int low = mode == GenerativeMode::Electro ? 48 : 53;
          voicing[bar] = GenreIdiom::lead_register::fitBetween(scratch.synthB, low, anchors, bar);
        }
      }
    }
    if ((laneMask & 2u) && !engine.preparePatternRuntimeEvents(0, scratch.synthA, runtimeA))
      return false;
    if ((laneMask & 4u) && !engine.preparePatternRuntimeEvents(1, scratch.synthB, runtimeB))
      return false;
    if (!replay) {
      if (join && (laneMask & 4u))
        anchors[bar] = GenreIdiom::lead_register::edges(scratch.synthB);
      if (!bar && useOpening && (laneMask & 4u))
        opening = TakeRerollDetail::leadFigure(scratch.synthB);
      if ((laneMask & 1u) && priorDrums !=
          GroovePuterMaterial::drumContentToken(scratch.drums))
        effectiveMask |= static_cast<uint16_t>(1u << bar);
      if ((laneMask & 2u) && priorA !=
          GroovePuterMaterial::versionForPattern(scratch.synthA))
        effectiveMask |= static_cast<uint16_t>(1u << (4u + bar));
      if ((laneMask & 4u) && priorB !=
          GroovePuterMaterial::versionForPattern(scratch.synthB))
        effectiveMask |= static_cast<uint16_t>(1u << (8u + bar));
      return true;
    }
    return true;
  };
  // A placed phrase can repeat the same realization. An unchanged draw
  // publishes nothing, so the next G would otherwise retry that exact draw.
  // Preserve the first successful ordinal and replay it at publication.
  const int limit = session.draft ? 1 : kMaxDraws;
  for (int attempt = 0; attempt < limit && !effectiveMask; ++attempt) {
    if (attempt) for (auto& offset : choice) offset = static_cast<uint8_t>(attempt);
    // Prepare anchors before resolving either answer. Replay can then use
    // the same edges in publication order, without an extra generation.
    for (uint8_t index = 0; index < 4; ++index) {
      constexpr uint8_t paired[] = {0, 2, 1, 3};
      const uint8_t bar = join ? (paired[index] ^ uint8_t(garage)) : index;
      if (rebuildBar(bar, false)) continue;
      if (incompatible) return TakeRerollStatus::IncompatibleRecipe;
      return TakeRerollStatus::PreparationFailed;
    }
  }
  const bool pinned = vary && (openMask & 15) && !(effectiveMask & 15);
  if (fixedDrums) *fixedDrums = pinned;
  if (!effectiveMask && pinned) return TakeRerollStatus::DrumsFixed;
  if (!effectiveMask) return TakeRerollStatus::NoVariation;
  const auto published = publishTakeCells(engine, session, effectiveMask, storedGraphState,
      scratch, runtimeA, runtimeB, rebuildBar, guard);
  if (published != TakeRerollStatus::Applied) return published;
  session.recipe = recipe;
  for (uint8_t bar = 0; bar < 4; ++bar)
    if (effectiveMask & (0x100u << bar)) session.bars[bar].leadVoicing = voicing[bar];
  for (uint8_t cell = 0; cell < 12; ++cell)
    if (effectiveMask & (1u << cell)) session.rerollOrdinal[cell] += 1u + choice[cell];
  return TakeRerollStatus::Applied;
}

// A draft borrows empty resident slots. It has no SONG position, descriptor,
// sidecar or durable receipt until the user confirms a destination.
template<class Guard>
TakeRerollStatus beginTakeDraft(MiniAcid& engine,
    GroovePuterMaterial::TakeRerollSession& session, const GenreSettings& genre, Guard&& guard) {
  if (!GroovePuterState::legacyGenerationAllowed()) return TakeRerollStatus::InactiveSession;
  if (engine.isPlaying()) return TakeRerollStatus::StopFirst;
  if (session.active || engine.draftFirstSlot() >= 0 || engine.isPageLoading()) return TakeRerollStatus::TargetChanged;
  auto& scene = engine.sceneManager().currentScene();
  const int page = engine.currentPageIndex();
  const int first = PhraseGenerator::findSafeContiguousEmptySlots(scene, page, 4);
  if (first < 0) return TakeRerollStatus::NoSlots;
  const auto attempt = GroovePuterState::allocateGenerationAttempt(
      genre.generativeMode, genre.recipe, GroovePuterState::currentGenerationLevel(),
      GeneratedPhraseP1R::kLogicalPhraseAttemptChannel);
  if (!attempt.ok()) return TakeRerollStatus::PreparationFailed;
  session = {};
  session.active = session.draft = true;
  session.sceneGeneration = SceneManager::replaceGeneration();
  session.priorRoot = scene.generatorParams.scaleRoot;
  session.priorScale = static_cast<uint8_t>(scene.generatorParams.scale);
  for (int t = 0; t < 10; ++t)
    if (!engine.isTrackActive(t)) session.priorMutes |= 1u << t;
  auto& r = session.recipe;
  r.pageIndex = page;
  r.songSlot = engine.activeSongSlot();
  r.firstLocalSlot = first;
  r.bars = 4;
  r.genre = genre;
  r.materialization = GeneratedPhraseP1R::materializationSettingsFor(
      scene, GroovePuterState::currentGenerationLevel(), attempt.ordinal);
  r.phraseGenerationIdentity = GeneratedPhraseP1R::phraseIdentityForAttempt(attempt.ordinal);
  const auto status = rerollOpenTakeCells(engine, session, 0xfff, guard, &genre);
  if (status != TakeRerollStatus::Applied) session = {};
  else guard([&] { engine.setDraftPreview(first, session.onBars); });
  return status;
}

template<class Guard>
void discardTakeDraft(MiniAcid& engine, GroovePuterMaterial::TakeRerollSession& session,
                      Guard&& guard) {
  if (!session.active || !session.draft) return;
  const auto& r = session.recipe;
  auto& scene = engine.sceneManager().currentScene();
  const PhraseGenerator::PhraseBar empty{};
  const PhraseRuntime::RuntimePatternEventBuffer silent{};
  guard([&] {
    engine.setDraftPreview(-1, 0);
    if (engine.currentPageIndex() != r.pageIndex ||
        session.sceneGeneration != SceneManager::replaceGeneration()) return;
    for (int bar = 0; bar < 4; ++bar) {
      const int slot = r.firstLocalSlot + bar;
      const int b = slot / Bank<SynthPattern>::kPatterns, i = slot % Bank<SynthPattern>::kPatterns;
      scene.drumBanks[b].patterns[i] = empty.drums;
      scene.synthABanks[b].patterns[i] = empty.synthA;
      scene.synthBBanks[b].patterns[i] = empty.synthB;
      for (int v = 0; v < 2; ++v)
        (void)engine.publishPreparedPatternRuntimeEvents(v, b, i, silent);
    }
    scene.generatorParams.scaleRoot = session.priorRoot;
    scene.generatorParams.scale = static_cast<ScaleType>(session.priorScale);
  });
  if (session.sceneGeneration == SceneManager::replaceGeneration())
    for (int t = 0; t < 10; ++t) engine.setTrackMuted(t, session.priorMutes & (1u << t));
  session = {};
}

inline bool stageDraftGraph(MiniAcid& engine, const GroovePuterMaterial::GeneratedPhraseRecipe& r,
    GroovePuterMaterial::MaterialIdReservation a, GroovePuterMaterial::MaterialIdReservation b,
    GroovePuterHarmony::SongHarmonicState& state) {
  GroovePuterHarmony::PreparedGraphHarmony graph{};
  GroovePuterHarmony::PreparedPhraseGraphMetadata metadata{};
  GroovePuterRhythm::PhraseExecutionStatus failure{};
  if (!GeneratedPhraseP1R::prepareGraphRoute(engine, engine.sceneManager().currentScene(),
          r.genre, 4, r.materialization.generationAttemptOrdinal, nullptr, nullptr, nullptr,
          graph, metadata, failure)) return false;
  graph.materialId = a.idAt(0).value;
  PreparedPhraseArrangement arrangement{};
  arrangement.request.pageIndex = r.pageIndex;
  arrangement.request.songStart = r.songStart;
  arrangement.request.bars = 4;
  arrangement.songSlot = r.songSlot;
  arrangement.firstLocalSlot = r.firstLocalSlot;
  arrangement.genre = r.genre;
  arrangement.synthAReservation = a;
  return prepareGraphSongHarmonicState(engine, arrangement, graph, metadata, b, {}, state,
      nullptr, 0, true) && PatternPagingService::saveSongHarmonicState(state) ==
          SongHarmonicStorageStatus::Ok;
}

inline bool takeRowOccupied(const Song& song, int row) {
  if (song.positions[row].dx) return true;
  for (auto ref : song.positions[row].patterns)
    if (ref != -1) return true;
  return song.stepsOverrideAt(0, row) || song.stepsOverrideAt(1, row);
}

inline TakeRerollStatus takePlacementStatus(const Song& song, int row, int count) {
  if (row < 0 || row > Song::kMaxPositions - count) return TakeRerollStatus::RowRange;
  for (int i = 0; i < count; ++i)
    if (takeRowOccupied(song, row + i)) return TakeRerollStatus::RowOccupied;
  return TakeRerollStatus::Applied;
}

template<class Guard>
TakeRerollStatus placeTakeDraft(MiniAcid& engine, GroovePuterMaterial::TakeRerollSession& session,
    uint16_t kept, int row, Guard&& guard, bool overwrite = false,
    bool preserveProjectPlayback = false) {
  if (!GroovePuterState::legacyGenerationAllowed()) return TakeRerollStatus::InactiveSession;
  using Status = TakeRerollStatus;
  if (!session.draft || !session.onBars || session.onBars > 15) return Status::InactiveSession;
  const auto valid = validateTakeEdit(engine, session, 0xfff);
  if (valid != Status::Applied) return valid;
  auto r = session.recipe;
  auto& scene = engine.sceneManager().currentScene();
  auto& song = scene.songs[r.songSlot];
  const int count = __builtin_popcount(session.onBars);
  const auto range = takePlacementStatus(song, row, count);
  if (range != Status::Applied && !(overwrite && range == Status::RowOccupied)) return range;
  const int end = row + count;
  r.songStart = row;
  kept &= session.enabledCells();
  GeneratedPhraseUndoPayload before{};
  before.beforeSong = song;
  before.pageIndex = r.pageIndex;
  before.songSlot = r.songSlot;
  before.songStart = row;
  before.firstLocalSlot = r.firstLocalSlot;
  before.bars = 4;
  before.previousPatternBars = scene.feel.patternBars;
  before.priorMutes = session.priorMutes;
  before.priorRoot = session.priorRoot;
  before.priorScale = session.priorScale;
  const auto ids = PatternPagingService::reserveMaterialIds(8);
  if (!ids.valid()) return Status::CommitFailed;
  const bool graph = r.genre.harmonicStrategy == 1 && (kept & 0xff0) == 0xff0 &&
      sameGenre(r.genre, GroovePuterRhythm::resolveGenreHarmony(
          scene.genre, r.materialization.scaleTypeValue).settings) &&
      scene.generatorParams.scaleRoot == r.materialization.rootPitchClass &&
      static_cast<uint8_t>(scene.generatorParams.scale) == r.materialization.scaleTypeValue;
  GroovePuterHarmony::SongHarmonicState staged{};
  auto bIds = ids;
  bIds.first.value += 4;
  bIds.count = 4;
  if (graph && !stageDraftGraph(engine, r, ids, bIds, staged)) return Status::GraphStateUnavailable;
  const PhraseGenerator::PhraseBar empty{};
  const PhraseRuntime::RuntimePatternEventBuffer silent{};
  auto ledger = engine.generatedLedgerForReuseModule();
  Song placed = song;
  placed.length = std::max(placed.length, end);
  int dest = row;
  constexpr int n = Bank<SynthPattern>::kPatterns;
  for (int bar = 0; bar < 4; ++bar) {
    const int slot = r.firstLocalSlot + bar;
    if (!(session.onBars & (1u << bar))) continue;
    const int b = slot / n, i = slot % n;
    // Replace the entire row, including any Voice or DX reference and STEPS
    // overrides. Only the borrowed draft slots are touched at commit.
    placed.positions[dest] = SongPosition{};
    placed.setStepsOverride(0, dest, false);
    placed.setStepsOverride(1, dest, false);
    for (int t = 0; t < 3; ++t)
      placed.positions[dest].patterns[t] = songPatternFromPageBankIndex(r.pageIndex, b, i);
    ++dest;
    ledger.set(slot, r.pageIndex, GroovePuterMaterial::slotContentToken(
        kept & (1u << bar) ? scene.drumBanks[b].patterns[i] : empty.drums,
        kept & (16u << bar) ? scene.synthABanks[b].patterns[i] : empty.synthA,
        kept & (256u << bar) ? scene.synthBBanks[b].patterns[i] : empty.synthB));
  }
  const bool committed = GroovePuterUndo::undoOwner().commitPrepared(
      GroovePuterUndo::UndoKind::Generation, before, [&] {
    guard([&] {
      for (int bar = 0; bar < 4; ++bar) {
        const int slot = r.firstLocalSlot + bar, b = slot / n, i = slot % n;
        if (!(kept & (1u << bar))) scene.drumBanks[b].patterns[i] = empty.drums;
        for (int v = 0; v < 2; ++v) {
          if (kept & (16u << (4 * v + bar))) {
            GroovePuterMaterial::setResidentDescriptor(scene, v, slot,
                GroovePuterMaterial::MaterialKind::Pattern, ids.idAt(4 * v + bar));
          } else {
            (v ? scene.synthBBanks[b] : scene.synthABanks[b]).patterns[i] = empty.synthA;
            (void)engine.publishPreparedPatternRuntimeEvents(v, b, i, silent);
          }
        }
      }
      song = placed;
      // JAM auditions mutes and uses a four-bar scratch loop. Placing it
      // must not change the duration or mixer of the rest of the arrangement.
      if (preserveProjectPlayback) {
        for (int t = 0; t < 10; ++t)
          engine.setTrackMuted(t, (session.priorMutes & (1u << t)) != 0);
      } else {
        scene.feel.patternBars = 1;
      }
      scene.generatorParams.scaleRoot = r.materialization.rootPitchClass;
      scene.generatorParams.scale = static_cast<ScaleType>(r.materialization.scaleTypeValue);
      engine.setSavedTakeBars(session.onBars);
      engine.generatedLedgerForReuseModule() = ledger;
      engine.clearGeneratedSynthAOrigin();
      engine.clearGeneratedPatternHarmony();
      if (graph) engine.publishGeneratedPhraseRecipe(r);
      else engine.clearGeneratedPhraseRecipe();
      engine.setDraftPreview(-1, 0);
    });
  }, GroovePuterUndo::Retention::Exclusive);
  if (!committed) {
    if (graph) (void)PatternPagingService::removeSongHarmonicState(
        r.songSlot, row, ids.idAt(0), staged.participants[0].version);
    return Status::CommitFailed;
  }
  session = {};
  return Status::Applied;
}

inline void finishTakeReroll(GroovePuterMaterial::TakeRerollSession& session) {
  session = GroovePuterMaterial::TakeRerollSession{};
}

// Compact the rows, never the pattern addresses. Undo retains all four original
// destinations and checks the surviving rows against their source slots.
template <typename Guard>
TakeRerollStatus saveTakeGrid(MiniAcid& engine,
    GroovePuterMaterial::TakeRerollSession& session, uint16_t kept, Guard&& guard) {
  if (!GroovePuterState::legacyGenerationAllowed()) return TakeRerollStatus::InactiveSession;
  using Status = TakeRerollStatus;
  using GroovePuterUndo::UndoKind;
  const auto& r = session.recipe;
  if (!session.active || !session.onBars || session.onBars > 15 || r.bars != 4)
    return Status::InactiveSession;
  auto& owner = GroovePuterUndo::undoOwner();
  GeneratedPhraseUndoPayload receipt{};
  if (!owner.read(UndoKind::Generation, receipt) ||
      owner.committedRevision() != session.sceneRevision ||
      session.sceneRevision != GroovePuterState::sceneRevisionSnapshot().currentRevision ||
      receipt.songStart != r.songStart || receipt.firstLocalSlot != r.firstLocalSlot ||
      receipt.pageIndex != r.pageIndex || receipt.songSlot != r.songSlot ||
      receipt.bars != 4) return Status::StaleUndo;
  if (engine.isPlaying() || engine.activeSongSlot() != r.songSlot ||
      !undoTargetAvailable(engine.sceneManager(), receipt)) return Status::TargetChanged;
  Scene& scene = engine.sceneManager().currentScene();
  Song& song = scene.songs[r.songSlot];
  const int end = r.songStart + 4;
  if (session.onBars != 15) {
    for (int row = end; row < song.length; ++row) {
      if (takeRowOccupied(song, row)) return Status::FollowingRows;
    }
  }
  kept &= session.enabledCells();
  if (kept == 0xfff) {
    finishTakeReroll(session);
    return Status::Applied;
  }
  Song compact = song;
  int dest = r.songStart;
  for (int bar = 0; bar < 4; ++bar) {
    if (TakeRerollDetail::slotHasExternalSongReference(scene, r, r.firstLocalSlot + bar))
      return Status::SharedSlot;
    const int row = r.songStart + bar;
    if (song.positions[row].patterns[3] != -1 ||
        (session.onBars != 15 && song.positions[row].dx)) return Status::FollowingRows;
    if (!(session.onBars & (1u << bar))) continue;
    compact.positions[dest] = song.positions[row];
    for (int v = 0; v < 2; ++v)
      compact.setStepsOverride(v, dest, song.stepsOverrideAt(v, row));
    ++dest;
  }
  for (int row = dest; row < end; ++row) {
    compact.positions[row] = SongPosition{};
    for (int v = 0; v < 2; ++v) compact.setStepsOverride(v, row, false);
  }
  if (dest < end) compact.length = dest;

  const SynthPattern emptySynth{};
  PhraseRuntime::RuntimePatternEventBuffer silent{};
  if (!engine.preparePatternRuntimeEvents(0, emptySynth, silent) || silent.count ||
      !engine.preparePatternRuntimeEvents(1, emptySynth, silent) || silent.count)
    return Status::PreparationFailed;

  // A partial phrase no longer represents the four-bar graph. Retire its
  // current anchor before publication and restore it if admission expires.
  GroovePuterHarmony::SongHarmonicState graph{};
  const bool retire = r.genre.harmonicStrategy ==
      static_cast<uint8_t>(GroovePuterHarmony::HarmonicStrategy::Graph) &&
      (kept & 0xff0u) != 0xff0u;
  if (retire) {
    if (!loadGraphSongHarmonicStateAt(engine, scene, r.songSlot, r.songStart, 4, graph))
      return Status::GraphStateUnavailable;
    bool removed = false;
    for (int i = 0; i < graph.participantCount; ++i) {
      const auto& a = graph.participants[i];
      if (a.track || a.songPosition != r.songStart) continue;
      removed = PatternPagingService::removeSongHarmonicState(
          r.songSlot, r.songStart, a.materialId, a.version) == SongHarmonicStorageStatus::Ok;
      break;
    }
    if (!removed) return Status::GraphStateUnavailable;
  }
  const DrumPatternSet emptyDrums{};
  auto ledger = engine.generatedLedgerForReuseModule();
  for (int bar = 0; bar < 4; ++bar) {
    const int local = r.firstLocalSlot + bar;
    const int b = local / Bank<SynthPattern>::kPatterns, i = local % Bank<SynthPattern>::kPatterns;
    if (!(session.onBars & (1u << bar))) {
      ledger.mask &= ~(1u << local);
      ledger.token[local] = 0;
    } else {
      ledger.set(local, r.pageIndex, GroovePuterMaterial::slotContentToken(
          kept & (1u << bar) ? scene.drumBanks[b].patterns[i] : emptyDrums,
          kept & (16u << bar) ? scene.synthABanks[b].patterns[i] : emptySynth,
          kept & (256u << bar) ? scene.synthBBanks[b].patterns[i] : emptySynth));
    }
  }
  if (!owner.amendPrepared<GeneratedPhraseUndoPayload>(UndoKind::Generation, [&] {
    guard([&] {
      for (int bar = 0; bar < 4; ++bar) {
        const int local = r.firstLocalSlot + bar;
        const int b = local / Bank<SynthPattern>::kPatterns, i = local % Bank<SynthPattern>::kPatterns;
        if (!(kept & (1u << bar))) scene.drumBanks[b].patterns[i] = emptyDrums;
        for (int v = 0; v < 2; ++v) {
          if (kept & (16u << (4 * v + bar))) continue;
          (v ? scene.synthBBanks[b] : scene.synthABanks[b]).patterns[i] = emptySynth;
          (void)engine.publishPreparedPatternRuntimeEvents(v, b, i, silent);
          GroovePuterMaterial::clearResidentDescriptor(scene, v, local);
        }
      }
      song = compact;
      engine.generatedLedgerForReuseModule() = ledger;
      engine.setSavedTakeBars(session.onBars);
      engine.clearGeneratedSynthAOrigin();
      engine.clearGeneratedPatternHarmony();
      if (retire || r.genre.harmonicStrategy == 0) engine.clearGeneratedPhraseRecipe();
    });
  })) {
    if (retire) (void)PatternPagingService::saveSongHarmonicState(graph, true);
    return Status::StaleUndo;
  }
  finishTakeReroll(session);
  return Status::Applied;
}

template <typename Guard>
GroovePuterUndo::UndoResult cancelTakeReroll(
    MiniAcid& engine, GroovePuterMaterial::TakeRerollSession& session,
    Guard&& guard) {
  if (!session.active) return GroovePuterUndo::UndoResult::TargetUnavailable;
  const auto result = undoLastGeneratedPhrase(engine, std::forward<Guard>(guard));
  if (result == GroovePuterUndo::UndoResult::Restored) finishTakeReroll(session);
  return result;
}

}  // namespace GeneratedPhraseSong
