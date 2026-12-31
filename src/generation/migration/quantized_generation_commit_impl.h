#ifndef GROOVEPUTER_QUANTIZED_GENERATION_COMMIT_IMPL_H
#define GROOVEPUTER_QUANTIZED_GENERATION_COMMIT_IMPL_H

#include <atomic>
#include "../../state/generation_access.h"
#include <cstdint>

#include "../../dsp/atlas_runtime.h"
#include "../../dsp/miniacid_engine.h"
#include "../../dsp/mode_manager.h"
#include "../../phrase/runtime_pattern_event_bank.h"
#include "../../state/generation_request_state.h"
#include "../../state/scene_revision.h"
#include "../idiom/genre_idiom.h"
#include "strong_rhythm_live_bridge.h"
#include "strong_rhythm_migration.h"

namespace GroovePuterRhythm {

enum class QuantizedGenerationResult : uint8_t {
  Failed = 0,
  CommittedNow,
  PendingNextBar,
  AttemptUnavailable,
  Busy,
};

enum class QuantizedGenerationStatus : uint8_t {
  Idle = 0,
  PendingNextBar,
  Committed,
  CancelledTargetChanged,
  Busy,
  AttemptUnavailable,
  Activated,
  CancelledRevisionChanged,
  CancelledExplicit,
};

enum class QuantizedGenerationScope : uint8_t {
  Full = 0,
  SynthA,
  SynthB,
};

namespace QuantizedGenerationDetail {

struct PatternTarget {
  int page = -1;
  int synthBank[2] = {-1, -1};
  int synthSlot[2] = {-1, -1};
  int drumBank = -1;
  int drumSlot = -1;
};

struct AuditionContext {
  const MiniAcid* owner = nullptr;
  PatternTarget target{};
  uint32_t revision = 0;
  int songSlot = -1;
  int songRow = -1;
  int drumAddress = -1;
  bool songMode = false;
};

struct PendingGeneration {
  MiniAcid* owner = nullptr;
  PatternTarget target{};
  GenreSettings genre{};
  GrooveboxMode mode = GrooveboxMode::Minimal;
  float bpm = 100.0f;
  uint8_t swingPct = 0;
  QuantizedGenerationScope scope = QuantizedGenerationScope::Full;
  SynthPattern synth[2]{};
  PhraseRuntime::RuntimePatternEventBuffer synthRuntime[2]{};
  DrumPatternSet drums{};
  GroovePuterMaterial::GeneratedPatternHarmonyOrigin patternHarmony{};
  uint32_t committedRevision = 0;
};

enum class SlotState : uint8_t {
  Empty = 0,
  Writing,
  Armed,
  Ready,
  Reading,
  AuditionReserved,
  AuditionReady,
  AuditionActive,
};

struct WriteLease {
  int slot = -1;
  bool hasPreviousPending = false;
};

// Double-buffer publication keeps the AudioTask completely out of control-side
// generation. The UI writes only a slot it exclusively owns, then atomically
// publishes its index. BAR_START atomically claims one immutable Ready slot and
// never waits for the writer. The second slot is fixed DRAM, not heap state.
inline PendingGeneration g_slots[2]{};
inline std::atomic<uint8_t> g_slotState[2]{
    static_cast<uint8_t>(SlotState::Empty),
    static_cast<uint8_t>(SlotState::Empty),
};
inline std::atomic<int8_t> g_publishedSlot{-1};
inline std::atomic<uint8_t> g_status{
    static_cast<uint8_t>(QuantizedGenerationStatus::Idle)};
inline std::atomic<uint32_t> g_commitSerial{0};
inline std::atomic<uint32_t> g_auditionSession{0};
inline std::atomic<bool> g_auditionInvalid{false};
inline std::atomic<bool> g_auditionCleanupPublished{false};
inline std::atomic<bool> g_auditionSoloRequested{false};
inline std::atomic<bool> g_auditionSoloActive{false};
// Immutable while a session is active; begin/end require audio quiescence.
inline AuditionContext g_auditionContext{};

// Control-side reservation only: no audition data or audio reader exists yet.
// Both slots must remain reserved until explicitly released by that control
// owner. Existing generation, Song and Phrase acquisitions then return Busy.
inline bool reserveAuditionSlots() {
  if (g_publishedSlot.load(std::memory_order_acquire) >= 0) return false;
  uint8_t empty = static_cast<uint8_t>(SlotState::Empty);
  if (!g_slotState[0].compare_exchange_strong(
          empty, static_cast<uint8_t>(SlotState::AuditionReserved),
          std::memory_order_acq_rel, std::memory_order_acquire)) return false;
  empty = static_cast<uint8_t>(SlotState::Empty);
  if (!g_slotState[1].compare_exchange_strong(
          empty, static_cast<uint8_t>(SlotState::AuditionReserved),
          std::memory_order_acq_rel, std::memory_order_acquire)) {
    g_slotState[0].store(static_cast<uint8_t>(SlotState::Empty),
                         std::memory_order_release);
    return false;
  }
  return true;
}

inline void releaseAuditionSlots() {
  if (g_auditionSession.load(std::memory_order_acquire) != 0) return;
  for (auto& state : g_slotState) {
    uint8_t reserved = static_cast<uint8_t>(SlotState::AuditionReserved);
    state.compare_exchange_strong(reserved, static_cast<uint8_t>(SlotState::Empty),
                                  std::memory_order_acq_rel,
                                  std::memory_order_acquire);
  }
}

// One control producer and one audio consumer. Session termination requires
// audio quiescence (the existing AudioMutationGate); no pointer returned by
// audibleAuditionDrums may survive an audio boundary or that termination.
inline uint32_t g_nextAuditionSession = 0;  // control thread only

inline uint32_t beginAuditionSession(const AuditionContext& context) {
  if (context.owner == nullptr || context.drumAddress < 0 ||
      (context.songMode && (context.songSlot < 0 || context.songRow < 0)) ||
      g_auditionSession.load(std::memory_order_acquire) != 0 ||
      !reserveAuditionSlots()) return 0;
  if (++g_nextAuditionSession == 0) ++g_nextAuditionSession;
  g_auditionContext = context;
  g_auditionInvalid.store(false, std::memory_order_release);
  g_auditionCleanupPublished.store(false, std::memory_order_release);
  g_auditionSoloRequested.store(false, std::memory_order_release);
  g_auditionSoloActive.store(false, std::memory_order_release);
  g_auditionSession.store(g_nextAuditionSession, std::memory_order_release);
  return g_nextAuditionSession;
}

// Audio consumer calls this after Song advancement and before using drums.
// Invalidating is one-way: the control owner must terminate under the gate.
inline bool validateAuditionContext(uint32_t session, const AuditionContext& now) {
  if (session == 0 || g_auditionSession.load(std::memory_order_acquire) != session ||
      g_auditionInvalid.load(std::memory_order_acquire)) return false;
  const auto& expected = g_auditionContext;
  const auto& a = expected.target;
  const auto& b = now.target;
  // During Song playback the preview follows resident drum rows. The original
  // context remains immutable for a future explicit destination check.
  const bool sameSelectors = expected.songMode ||
      (expected.songRow == now.songRow &&
       a.synthBank[0] == b.synthBank[0] && a.synthBank[1] == b.synthBank[1] &&
       a.synthSlot[0] == b.synthSlot[0] && a.synthSlot[1] == b.synthSlot[1]);
  const bool validDrums = expected.songMode
      ? now.songRow >= 0 && now.drumAddress >= 0 &&
            songPatternPage(now.drumAddress) == a.page
      : expected.drumAddress == now.drumAddress &&
            a.drumBank == b.drumBank && a.drumSlot == b.drumSlot;
  const bool same = expected.owner == now.owner && expected.revision == now.revision &&
      expected.songMode == now.songMode && expected.songSlot == now.songSlot &&
      sameSelectors && validDrums && a.page == b.page;
  if (!same) g_auditionInvalid.store(true, std::memory_order_release);
  return same;
}

inline bool stageAuditionCandidate(uint32_t session, const DrumPatternSet& drums,
                                   const DrumPatternSet& accepted) {
  if (session == 0 || g_auditionSession.load(std::memory_order_acquire) != session ||
      g_auditionInvalid.load(std::memory_order_acquire))
    return false;
  for (const auto& state : g_slotState) {
    if (state.load(std::memory_order_acquire) ==
        static_cast<uint8_t>(SlotState::AuditionReady)) return false;
  }
  for (int slot = 0; slot < 2; ++slot) {
    if (g_slotState[slot].load(std::memory_order_acquire) !=
        static_cast<uint8_t>(SlotState::AuditionReserved)) continue;
    g_slots[slot].drums = drums;
    for (int lane = 0; lane < DrumPatternSet::kMaxLanes; ++lane)
      g_slots[slot].drums.lanes[lane] = accepted.lanes[lane];
    g_slots[slot].drums.groove = accepted.groove;
    g_slotState[slot].store(static_cast<uint8_t>(SlotState::AuditionReady),
                            std::memory_order_release);
    return true;
  }
  return false;
}

inline const DrumPatternSet* audibleAuditionDrums(uint32_t session) {
  if (session == 0 || g_auditionSession.load(std::memory_order_acquire) != session ||
      g_auditionInvalid.load(std::memory_order_acquire))
    return nullptr;
  for (int slot = 0; slot < 2; ++slot) {
    if (g_slotState[slot].load(std::memory_order_acquire) ==
        static_cast<uint8_t>(SlotState::AuditionActive)) return &g_slots[slot].drums;
  }
  return nullptr;
}

// Audio thread only, at the existing BAR_START after target validation.
inline bool activateAuditionAtBar(uint32_t session) {
  if (session == 0 || g_auditionSession.load(std::memory_order_acquire) != session ||
      g_auditionInvalid.load(std::memory_order_acquire))
    return false;
  int ready = -1;
  int active = -1;
  for (int slot = 0; slot < 2; ++slot) {
    const auto state = static_cast<SlotState>(g_slotState[slot].load(std::memory_order_acquire));
    if (state == SlotState::AuditionReady) ready = slot;
    if (state == SlotState::AuditionActive) active = slot;
  }
  if (ready < 0) return false;
  g_slotState[ready].store(static_cast<uint8_t>(SlotState::AuditionActive),
                           std::memory_order_release);
  if (active >= 0) {
    g_slotState[active].store(static_cast<uint8_t>(SlotState::AuditionReserved),
                              std::memory_order_release);
  }
  return true;
}

// Control thread only, while audio is quiescent under AudioMutationGate.
inline bool endAuditionSession(uint32_t session) {
  if (session == 0 || g_auditionSession.load(std::memory_order_acquire) != session)
    return false;
  g_auditionSession.store(0, std::memory_order_release);
  for (auto& state : g_slotState) {
    state.store(static_cast<uint8_t>(SlotState::Empty), std::memory_order_release);
  }
  return true;
}

inline PatternTarget captureTarget(const SceneManager& scenes) {
  PatternTarget target{};
  target.page = scenes.currentPageIndex();
  target.synthBank[0] = scenes.getCurrentBankIndex(1);
  target.synthBank[1] = scenes.getCurrentBankIndex(2);
  target.synthSlot[0] = scenes.getCurrentSynthPatternIndex(0);
  target.synthSlot[1] = scenes.getCurrentSynthPatternIndex(1);
  target.drumBank = scenes.getCurrentBankIndex(0);
  target.drumSlot = scenes.getCurrentDrumPatternIndex();
  return target;
}

inline bool validBankSlot(int bank, int slot) {
  return bank >= 0 && bank < kBankCount &&
         slot >= 0 && slot < Bank<SynthPattern>::kPatterns;
}

inline bool targetValid(const PatternTarget& target) {
  return target.page >= 0 && target.page < kMaxPages &&
         validBankSlot(target.synthBank[0], target.synthSlot[0]) &&
         validBankSlot(target.synthBank[1], target.synthSlot[1]) &&
         validBankSlot(target.drumBank, target.drumSlot);
}

inline bool sameTarget(const PatternTarget& lhs, const PatternTarget& rhs) {
  return lhs.page == rhs.page &&
         lhs.synthBank[0] == rhs.synthBank[0] &&
         lhs.synthBank[1] == rhs.synthBank[1] &&
         lhs.synthSlot[0] == rhs.synthSlot[0] &&
         lhs.synthSlot[1] == rhs.synthSlot[1] &&
         lhs.drumBank == rhs.drumBank &&
         lhs.drumSlot == rhs.drumSlot;
}

inline int patternAddressFor(const PatternTarget& target) {
  return songPatternFromPageBankIndex(
      target.page, target.drumBank, target.drumSlot);
}

inline GroovePuterMaterial::GeneratedPatternHarmonyOrigin
patternHarmonyFromMigration(const PatternTarget& target,
                            const StrongRhythmMigrationResult& migration) {
  GroovePuterMaterial::GeneratedPatternHarmonyOrigin origin{};
  origin.address = {0, static_cast<uint8_t>(
      songPatternFromPageBankIndex(target.page, target.synthBank[0],
                                   target.synthSlot[0]))};
  origin.authority = migration.harmonicAuthority;
  origin.idiomTemplate = migration.idiomTemplate;
  origin.rootPitchClass = migration.harmonicRootPitchClass;
  origin.scaleTypeValue = migration.harmonicScaleTypeValue;
  origin.onsets = migration.harmonicPlan.onsets;
  origin.eventCount = migration.harmonicPlan.eventCount;
  if (origin.eventCount == migration.harmonicProgression.eventCount &&
      origin.eventCount <= GroovePuterRhythm::kMaxHarmonicEvents) {
    for (uint8_t i = 0; i < origin.eventCount; ++i)
      origin.events[i] = migration.harmonicProgression.events[i];
  } else {
    origin.eventCount = 0;
  }
  return origin;
}

inline bool targetStillActive(const SceneManager& scenes, const PatternTarget& target) {
  return sameTarget(captureTarget(scenes), target);
}

inline void retireReadySlot(int slot) {
  if (slot < 0 || slot > 1) return;
  uint8_t expected = static_cast<uint8_t>(SlotState::Ready);
  g_slotState[slot].compare_exchange_strong(
      expected,
      static_cast<uint8_t>(SlotState::Empty),
      std::memory_order_acq_rel,
      std::memory_order_acquire);
}

inline void clearPublished(QuantizedGenerationStatus status) {
  const int old = g_publishedSlot.exchange(-1, std::memory_order_acq_rel);
  retireReadySlot(old);
  g_status.store(static_cast<uint8_t>(status), std::memory_order_release);
}

inline WriteLease acquireWriteLease() {
  // 0.9.9-C policy: one pending audible activation, no hidden queue.
  // A second generation intent while an activation is Armed/Ready is rejected
  // before PREPARE/COMMIT. This deliberately replaces A-stage newest-wins
  // recycling with an explicit Busy policy.
  if (g_publishedSlot.load(std::memory_order_acquire) >= 0) {
    return WriteLease{};
  }

  for (int slot = 0; slot < 2; ++slot) {
    const auto state = static_cast<SlotState>(
        g_slotState[slot].load(std::memory_order_acquire));
    if (state != SlotState::Empty) return WriteLease{};
  }

  for (int slot = 0; slot < 2; ++slot) {
    uint8_t expected = static_cast<uint8_t>(SlotState::Empty);
    if (g_slotState[slot].compare_exchange_strong(
            expected,
            static_cast<uint8_t>(SlotState::Writing),
            std::memory_order_acq_rel,
            std::memory_order_acquire)) {
      return WriteLease{slot, false};
    }
  }
  return WriteLease{};
}

inline int acquireCompanionActivationSlot(int preparedSlot) {
  for (int slot = 0; slot < 2; ++slot) {
    if (slot == preparedSlot) continue;
    uint8_t expected = static_cast<uint8_t>(SlotState::Empty);
    if (g_slotState[slot].compare_exchange_strong(
            expected,
            static_cast<uint8_t>(SlotState::Writing),
            std::memory_order_acq_rel,
            std::memory_order_acquire)) {
      return slot;
    }
  }
  return -1;
}

inline void releaseWriteSlot(int slot) {
  if (slot < 0 || slot > 1) return;
  g_slotState[slot].store(
      static_cast<uint8_t>(SlotState::Empty), std::memory_order_release);
}

inline void publishWriteSlot(int slot) {
  g_slotState[slot].store(
      static_cast<uint8_t>(SlotState::Ready), std::memory_order_release);
  const int old = g_publishedSlot.exchange(
      static_cast<int8_t>(slot), std::memory_order_acq_rel);
  if (old >= 0 && old != slot) retireReadySlot(old);
  g_status.store(
      static_cast<uint8_t>(QuantizedGenerationStatus::PendingNextBar),
      std::memory_order_release);
}

inline StrongRhythmMigrationContext migrationContextFor(
    const Scene& scene,
    const PatternTarget& target) {
  StrongRhythmMigrationContext context{};
  context.patternAddress = static_cast<int16_t>(patternAddressFor(target));
  context.level = GroovePuterState::currentGenerationLevel();
  context.feelProfile = static_cast<FeelProfileId>(scene.feel.timingProfile);
  float feelAmount = scene.generatorParams.microTimingAmount;
  if (feelAmount < 0.0f) feelAmount = 0.0f;
  if (feelAmount > 1.0f) feelAmount = 1.0f;
  context.feelAmount = static_cast<uint8_t>(feelAmount * 100.0f + 0.5f);

  int root = scene.generatorParams.scaleRoot % 12;
  if (root < 0) root += 12;
  context.tonalMaterializationEnabled = true;
  context.rootPitchClass = static_cast<uint8_t>(root);
  context.scaleTypeValue =
      static_cast<ScaleTypeValue>(scene.generatorParams.scale);
  return context;
}

inline bool allocateAttemptFor(
    const GenreSettings& genre,
    RealizationLevel level,
    const PatternTarget& target,
    uint32_t& attemptOrdinal) {
  attemptOrdinal = 0;
  if (selectStrongRhythmRoute(genre) == StrongRhythmRoute::Legacy) return true;
  const auto allocation = GroovePuterState::allocateGenerationAttempt(
      genre.generativeMode, genre.recipe, level, patternAddressFor(target));
  if (!allocation.ok()) return false;
  attemptOrdinal = allocation.ordinal;
  return true;
}

inline void applyLegacyRoleSplit(
    GenerativeMode mode,
    GenreBehavior& bassBehavior,
    GenreBehavior& leadBehavior) {
  if (mode != GenerativeMode::Reggae) return;

  bassBehavior.stepMask = 0x1111;
  bassBehavior.motifLength = 2;
  bassBehavior.avoidClusters = true;
  bassBehavior.forceOctaveJump = false;

  // stepMask is bit = step (stepAllowed in mode_manager.cpp), unlike drum
  // templates where bit 15 = step 0. 0x4444 = steps 2/6/10/14 (offbeat 8ths).
  leadBehavior.stepMask = 0x4444;
  leadBehavior.motifLength = 4;
  leadBehavior.avoidClusters = false;
  leadBehavior.forceOctaveJump = false;
}

inline bool preparePlayingCandidate(
    MiniAcid& engine,
    const GenreSettings& requestedGenre,
    GrooveboxMode requestedMode,
    bool applyTempo,
    float requestedBpm,
    const PatternTarget& target,
    RealizationLevel requestLevel,
    uint32_t generationAttemptOrdinal,
    bool usePreviousPending,
    PendingGeneration& candidate,
    bool keepDrums = false) {
  SceneManager& scenes = engine.sceneManager();
  const Scene& scene = scenes.currentScene();
  if (!targetValid(target)) return false;

  const bool reusePriorMaterial = usePreviousPending &&
      candidate.owner == &engine &&
      sameTarget(candidate.target, target);

  candidate.owner = &engine;
  candidate.target = target;
  candidate.genre = requestedGenre;
  candidate.mode = requestedMode;
  candidate.bpm = applyTempo && requestedBpm > 0.0f
      ? requestedBpm
      : engine.bpm();
  candidate.swingPct = scene.feel.swingPct;
  candidate.scope = QuantizedGenerationScope::Full;
  candidate.patternHarmony = GroovePuterMaterial::GeneratedPatternHarmonyOrigin{};

  if (!reusePriorMaterial) {
    // Copy the exact captured target, not a second lookup through mutable current
    // indices. If Song/page ownership moves while preparation is running, the
    // final targetStillActive() gate rejects publication.
    candidate.synth[0] = scene.synthABanks[target.synthBank[0]]
        .patterns[target.synthSlot[0]];
    candidate.synth[1] = scene.synthBBanks[target.synthBank[1]]
        .patterns[target.synthSlot[1]];
    candidate.drums = scene.drumBanks[target.drumBank]
        .patterns[target.drumSlot];
  }

  AtlasRuntimeMetadata atlasMetadata{};
  const bool atlasBacked = AtlasRuntime::applyRecipe(
      requestedGenre.recipe,
      0,
      candidate.synth[0],
      candidate.synth[1],
      candidate.drums,
      &atlasMetadata);

  // GF2-I2: Atlas supplies the pattern material. Its recorded bpm/swingPercent
  // stay in atlasMetadata as corpus provenance and never overwrite the
  // resolved request tempo or the musician's FEEL swing.
  if (!atlasBacked) {
    const GenerativeParams genreParams =
        GenreCatalog::compiledGenerativeParams(requestedGenre);
    const GenreBehavior behavior = GenreCatalog::behavior(requestedGenre);
    GenreBehavior bassBehavior = behavior;
    GenreBehavior leadBehavior = behavior;
    applyLegacyRoleSplit(
        static_cast<GenerativeMode>(requestedGenre.generativeMode),
        bassBehavior,
        leadBehavior);

    // Use a private generator state so requested Genre mode affects the same
    // deterministic RNG domain without touching the live ModeManager observed
    // by AudioTask. Engine access from generation is read-only here.
    GrooveboxModeManager scratchMode(engine);
    scratchMode.setModeLocal(requestedMode);
    scratchMode.setFlavorLocal(engine.modeManager().flavor());
    scratchMode.setGenerationSeed(engine.modeManager().generationSeed());
    scratchMode.generatePattern(
        candidate.synth[0], candidate.bpm, genreParams, bassBehavior, 0);
    scratchMode.generatePattern(
        candidate.synth[1], candidate.bpm, genreParams, leadBehavior, 1);
    scratchMode.generateDrumPattern(candidate.drums, genreParams, behavior);
  }

  StrongRhythmMigrationContext context = migrationContextFor(scene, target);
  context.level = requestLevel;
  context.genreSteps = true;
  context.generationAttemptOrdinal = generationAttemptOrdinal;
  // GEN DRUMS KEEP (0.9.18): both synths are rebuilt against the drums the
  // slot already has, the way a synth-only G is; the drums stay as they are.
  if (keepDrums) {
    candidate.drums = scene.drumBanks[target.drumBank].patterns[target.drumSlot];
  }
  const StrongRhythmMigrationResult migration = keepDrums
      ? migrateStrongRhythmSynths(requestedGenre, context, candidate.drums,
                                  candidate.synth[0], candidate.synth[1])
      : migrateStrongRhythmMaterial(requestedGenre, context, candidate.drums,
                                    candidate.synth[0], candidate.synth[1]);
  if (migration.status == StrongRhythmMigrationStatus::Applied)
    candidate.patternHarmony = patternHarmonyFromMigration(target, migration);

  // The audio transport may advance Song/page ownership while generation runs.
  // Never publish a candidate for a target that is no longer the exact active
  // page/bank/slot tuple the user generated from.
  return migration.status == StrongRhythmMigrationStatus::Applied &&
         targetStillActive(scenes, target);
}

// Steps (bit s = step s) the Synth A that keeps playing attacks: its Melody when it plays one,
// otherwise `pattern`. `bar` picks one bar of a longer Melody; -1 joins all its bars, for a
// one-bar Synth B Pattern that loops under them. Read without the audio guard: the audio thread
// may be replacing the Melody (a Song row change), so count and length are taken once and bounded;
// the worst case is a step mask of mixed notes, never a read past the buffer.
inline uint16_t playingBassAttacks(const MiniAcid& engine, const SynthPattern& pattern, int bar) {
  const auto* melody = engine.readableWorkingMelody(0);
  if (melody == nullptr) return GenreIdiom::genre_lab::cells::onsetMask(pattern);
  constexpr unsigned kStepTicks = PhraseRuntime::kTicksPerBar / SynthPattern::kSteps;
  const unsigned storedCount = melody->count;
  const unsigned count =
      storedCount < PhraseRuntime::kMaxSynthEvents ? storedCount : PhraseRuntime::kMaxSynthEvents;
  const unsigned lengthTicks = melody->lengthTicks;
  const unsigned bars =
      lengthTicks < PhraseRuntime::kTicksPerBar ? 1u : lengthTicks / PhraseRuntime::kTicksPerBar;
  uint16_t mask = 0;
  for (unsigned i = 0; i < count; ++i) {
    // Swing puts an attack up to half a step late: round down, but let a note played slightly
    // early count for the step it leads into.
    const unsigned step = (melody->events[i].startTick + kStepTicks / 4) / kStepTicks;
    const unsigned noteBar = step / SynthPattern::kSteps % bars;
    if (bar >= 0 && noteBar != static_cast<unsigned>(bar) % bars) continue;
    mask = static_cast<uint16_t>(mask | (1u << (step % SynthPattern::kSteps)));
  }
  return mask;
}

inline bool prepareSynthCandidate(
    MiniAcid& engine,
    const GenreSettings& requestedGenre,
    const PatternTarget& target,
    int voice,
    RealizationLevel requestLevel,
    uint32_t generationAttemptOrdinal,
    PendingGeneration& candidate) {
  SceneManager& scenes = engine.sceneManager();
  const Scene& scene = scenes.currentScene();
  if (!targetValid(target) || voice < 0 || voice > 1) return false;

  candidate.owner = &engine;
  candidate.target = target;
  candidate.genre = requestedGenre;
  candidate.mode = engine.grooveboxMode();
  candidate.bpm = engine.bpm();
  candidate.swingPct = scene.feel.swingPct;
  candidate.scope = voice == 0
      ? QuantizedGenerationScope::SynthA
      : QuantizedGenerationScope::SynthB;
  candidate.patternHarmony = GroovePuterMaterial::GeneratedPatternHarmonyOrigin{};
  candidate.synth[0] = scene.synthABanks[target.synthBank[0]]
      .patterns[target.synthSlot[0]];
  candidate.synth[1] = scene.synthBBanks[target.synthBank[1]]
      .patterns[target.synthSlot[1]];
  candidate.drums = scene.drumBanks[target.drumBank]
      .patterns[target.drumSlot];

  // Synth-only rerolls must keep the exact full-material address used by GENRE
  // G. The address is part of phraseOrdinal and therefore composition/archetype
  // identity; voice isolation belongs only to commit scope, not seed identity.
  StrongRhythmMigrationContext context = migrationContextFor(scene, target);
  context.level = requestLevel;
  context.generationAttemptOrdinal = generationAttemptOrdinal;
  // Only Synth B is kept from this run: it steps around the bass that keeps
  // playing, not around the bass this run writes and throws away.
  uint16_t playingBass = 0;
  if (voice == 1) {
    playingBass = playingBassAttacks(
        engine, scene.synthABanks[target.synthBank[0]].patterns[target.synthSlot[0]], -1);
    context.idiomBassMask = &playingBass;
  }
  const StrongRhythmMigrationResult migration = migrateStrongRhythmSynths(
      requestedGenre,
      context,
      candidate.drums,
      candidate.synth[0],
      candidate.synth[1]);
  if (migration.status == StrongRhythmMigrationStatus::Applied && voice == 0)
    candidate.patternHarmony = patternHarmonyFromMigration(target, migration);
  return migration.status == StrongRhythmMigrationStatus::Applied &&
         targetStillActive(scenes, target);
}

}  // namespace QuantizedGenerationDetail

inline bool commitQuantizedGenerationAtBarStart(SceneManager& scenes) {
  using namespace QuantizedGenerationDetail;
  const int slot = g_publishedSlot.exchange(-1, std::memory_order_acq_rel);
  if (slot < 0 || slot > 1) return false;

  uint8_t expected = static_cast<uint8_t>(SlotState::Ready);
  if (!g_slotState[slot].compare_exchange_strong(
          expected,
          static_cast<uint8_t>(SlotState::Reading),
          std::memory_order_acq_rel,
          std::memory_order_acquire)) {
    return false;
  }

  const PendingGeneration& pending = g_slots[slot];
  MiniAcid* owner = pending.owner;
  if (owner == nullptr || &owner->sceneManager() != &scenes ||
      !targetValid(pending.target) ||
      !targetStillActive(scenes, pending.target)) {
    g_slotState[slot].store(
        static_cast<uint8_t>(SlotState::Empty), std::memory_order_release);
    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::CancelledTargetChanged),
        std::memory_order_release);
    return false;
  }

  Scene& scene = scenes.currentScene();
  if (pending.scope == QuantizedGenerationScope::Full) {
    scene.synthABanks[pending.target.synthBank[0]]
        .patterns[pending.target.synthSlot[0]] = pending.synth[0];
    scene.synthBBanks[pending.target.synthBank[1]]
        .patterns[pending.target.synthSlot[1]] = pending.synth[1];
    scene.drumBanks[pending.target.drumBank]
        .patterns[pending.target.drumSlot] = pending.drums;
    scene.genre = pending.genre;
    scene.feel.swingPct = pending.swingPct;
    owner->setGrooveboxMode(pending.mode);
    owner->setBpm(pending.bpm);
  } else {
    const int voice = pending.scope == QuantizedGenerationScope::SynthA ? 0 : 1;
    Bank<SynthPattern>& bank = voice == 0
        ? scene.synthABanks[pending.target.synthBank[0]]
        : scene.synthBBanks[pending.target.synthBank[1]];
    bank.patterns[pending.target.synthSlot[voice]] = pending.synth[voice];
  }

  g_slotState[slot].store(
      static_cast<uint8_t>(SlotState::Empty), std::memory_order_release);
  g_status.store(
      static_cast<uint8_t>(QuantizedGenerationStatus::Committed),
      std::memory_order_release);
  g_commitSerial.fetch_add(1, std::memory_order_release);
  GroovePuterState::markSceneMutated();
  return true;
}

inline QuantizedGenerationResult regenerateWithQuantizedCommit(
    MiniAcid& engine,
    const GenreSettings& requestedGenre,
    GrooveboxMode requestedMode,
    bool applyTempo,
    float requestedBpm) {
  if (!GroovePuterState::legacyGenerationAllowed()) return QuantizedGenerationResult::Failed;
  using namespace QuantizedGenerationDetail;

  SceneManager& scenes = engine.sceneManager();
  Scene& scene = scenes.currentScene();
  const PatternTarget target = captureTarget(scenes);
  if (!targetValid(target)) return QuantizedGenerationResult::Failed;
  const RealizationLevel requestLevel = GroovePuterState::currentGenerationLevel();

  // STOP remains the immediate-edit path. Allocate the request ordinal before
  // the first live mutation; a failed allocation therefore leaves Scene/DSP
  // untouched. The migration is performed directly with the assigned ordinal so
  // it cannot be allocated a second time by the generic live bridge.
  if (!engine.isPlaying()) {
    uint32_t attemptOrdinal = 0;
    if (!allocateAttemptFor(requestedGenre, requestLevel, target, attemptOrdinal)) {
      g_status.store(
          static_cast<uint8_t>(QuantizedGenerationStatus::AttemptUnavailable),
          std::memory_order_release);
      return QuantizedGenerationResult::AttemptUnavailable;
    }

    clearPublished(QuantizedGenerationStatus::Idle);
    scene.genre = requestedGenre;
    engine.setGrooveboxMode(requestedMode);
    if (applyTempo && requestedBpm > 0.0f) engine.setBpm(requestedBpm);

    engine.regeneratePatternsWithGenre();
    StrongRhythmMigrationContext context = migrationContextFor(scene, target);
    context.level = requestLevel;
    context.genreSteps = true;
    context.generationAttemptOrdinal = attemptOrdinal;
    const StrongRhythmMigrationResult migration = migrateStrongRhythmMaterial(
        scene.genre,
        context,
        scene.drumBanks[target.drumBank].patterns[target.drumSlot],
        scene.synthABanks[target.synthBank[0]].patterns[target.synthSlot[0]],
        scene.synthBBanks[target.synthBank[1]].patterns[target.synthSlot[1]]);
    if (migration.status != StrongRhythmMigrationStatus::Applied) {
      return QuantizedGenerationResult::Failed;
    }

    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::Committed),
        std::memory_order_release);
    g_commitSerial.fetch_add(1, std::memory_order_release);
    return QuantizedGenerationResult::CommittedNow;
  }

  // PLAY preparation is deliberately lock-free with respect to AudioTask. It
  // only reads live state and writes a slot exclusively leased to this caller.
  const WriteLease lease = acquireWriteLease();
  if (lease.slot < 0) {
    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::Busy),
        std::memory_order_release);
    return QuantizedGenerationResult::Busy;
  }

  uint32_t attemptOrdinal = 0;
  if (!allocateAttemptFor(requestedGenre, requestLevel, target, attemptOrdinal)) {
    releaseWriteSlot(lease.slot);
    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::AttemptUnavailable),
        std::memory_order_release);
    return QuantizedGenerationResult::AttemptUnavailable;
  }

  PendingGeneration& candidate = g_slots[lease.slot];
  if (!preparePlayingCandidate(
          engine,
          requestedGenre,
          requestedMode,
          applyTempo,
          requestedBpm,
          target,
          requestLevel,
          attemptOrdinal,
          lease.hasPreviousPending,
          candidate)) {
    releaseWriteSlot(lease.slot);
    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::CancelledTargetChanged),
        std::memory_order_release);
    return QuantizedGenerationResult::Failed;
  }

  publishWriteSlot(lease.slot);
  engine.genreManager().setPendingCommitHook(&commitQuantizedGenerationAtBarStart);
  return QuantizedGenerationResult::PendingNextBar;
}

inline QuantizedGenerationResult regenerateSynthWithQuantizedCommit(
    MiniAcid& engine,
    int voice) {
  if (!GroovePuterState::legacyGenerationAllowed()) return QuantizedGenerationResult::Failed;
  using namespace QuantizedGenerationDetail;

  if (voice < 0 || voice > 1) return QuantizedGenerationResult::Failed;
  SceneManager& scenes = engine.sceneManager();
  const PatternTarget target = captureTarget(scenes);
  if (!targetValid(target)) return QuantizedGenerationResult::Failed;

  GenreSettings genre = scenes.currentScene().genre;
  genre.morphTarget = 0;
  genre.morphAmount = 0;
  const RealizationLevel requestLevel =
      GroovePuterState::currentGenerationLevel();

  const WriteLease lease = acquireWriteLease();
  if (lease.slot < 0) {
    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::Busy),
        std::memory_order_release);
    return QuantizedGenerationResult::Busy;
  }

  // Synth A/B rerolls consume the same tuple-local attempt stream as GENRE G.
  // This keeps realization progression coherent and prevents synth-bank/slot
  // addresses from creating a second composition identity domain.
  uint32_t attemptOrdinal = 0;
  if (!allocateAttemptFor(genre, requestLevel, target, attemptOrdinal)) {
    releaseWriteSlot(lease.slot);
    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::AttemptUnavailable),
        std::memory_order_release);
    return QuantizedGenerationResult::AttemptUnavailable;
  }

  PendingGeneration& candidate = g_slots[lease.slot];
  if (!prepareSynthCandidate(
          engine,
          genre,
          target,
          voice,
          requestLevel,
          attemptOrdinal,
          candidate)) {
    releaseWriteSlot(lease.slot);
    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::CancelledTargetChanged),
        std::memory_order_release);
    return QuantizedGenerationResult::Failed;
  }

  if (!engine.isPlaying()) {
    Scene& scene = scenes.currentScene();
    Bank<SynthPattern>& bank = voice == 0
        ? scene.synthABanks[target.synthBank[0]]
        : scene.synthBBanks[target.synthBank[1]];
    bank.patterns[target.synthSlot[voice]] = candidate.synth[voice];
    releaseWriteSlot(lease.slot);
    g_status.store(
        static_cast<uint8_t>(QuantizedGenerationStatus::Committed),
        std::memory_order_release);
    g_commitSerial.fetch_add(1, std::memory_order_release);
    return QuantizedGenerationResult::CommittedNow;
  }

  publishWriteSlot(lease.slot);
  engine.genreManager().setPendingCommitHook(
      &commitQuantizedGenerationAtBarStart);
  return QuantizedGenerationResult::PendingNextBar;
}

inline bool hasPendingQuantizedGeneration(const MiniAcid& engine) {
  (void)engine;
  return QuantizedGenerationDetail::g_publishedSlot.load(
      std::memory_order_acquire) >= 0;
}

inline QuantizedGenerationStatus quantizedGenerationStatus() {
  return static_cast<QuantizedGenerationStatus>(
      QuantizedGenerationDetail::g_status.load(std::memory_order_acquire));
}

inline uint32_t quantizedGenerationCommitSerial() {
  return QuantizedGenerationDetail::g_commitSerial.load(std::memory_order_acquire);
}

}  // namespace GroovePuterRhythm

#endif  // GROOVEPUTER_QUANTIZED_GENERATION_COMMIT_IMPL_H
