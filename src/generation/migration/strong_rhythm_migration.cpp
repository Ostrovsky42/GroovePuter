#include "strong_rhythm_migration.h"


#include "graph_harmony_pattern_projector.h"
#include "../idiom/genre_idiom.h"
#include "step_chord_builder.h"
#include "../../state/generation_shape_state.h"
#include "../roles/bar_function_roles.h"

#include "../generation_context.h"
#include "../rhythm/rhythm_realizer.h"

namespace GroovePuterRhythm {
#ifdef GROOVEPUTER_M1_TEST_PROBE
namespace {
StrongRhythmMelodicRequestProbe* g_melodicRequestProbe = nullptr;
}

void setStrongRhythmMelodicRequestProbe(
    StrongRhythmMelodicRequestProbe* probe) {
  g_melodicRequestProbe = probe;
}

namespace {
StrongRhythmBassTonalPlanProbe* g_bassTonalPlanProbe = nullptr;
}

void setStrongRhythmBassTonalPlanProbe(StrongRhythmBassTonalPlanProbe* probe) {
  g_bassTonalPlanProbe = probe;
}
#endif
namespace {

uint32_t mixByte(uint32_t hash, uint8_t value) {
  return (hash ^ static_cast<uint32_t>(value)) * 16777619u;
}

uint32_t mix32(uint32_t value) {
  value ^= value >> 16u;
  value *= 0x7feb352du;
  value ^= value >> 15u;
  value *= 0x846ca68bu;
  value ^= value >> 16u;
  return value;
}

constexpr uint32_t kGenerationAttemptSalt = 0x4750524cu;  // "GPRL"

uint32_t projectSeedFor(const GenreSettings& requested,
                        StrongRhythmRoute route) {
  // A drums-only recipe (Rave 24) seeds like BASE (GenreCatalog::generationSeedRecipe); every
  // existing recipe keeps its legacy attempt-0 seed byte for byte.
  GenreSettings settings = requested;
  settings.recipe = GenreCatalog::generationSeedRecipe(requested.generativeMode, requested.recipe);
  uint32_t hash = 2166136261u;
  hash = mixByte(hash, settings.generativeMode);
  hash = mixByte(hash, settings.recipe);

  // F-02/F-07 migration: these two zero bytes intentionally occupy the exact
  // slots previously owned by morphTarget/morphAmount. A historical default
  // scene (morphTarget=0, morphAmount=0) therefore keeps the exact pre-migration
  // attempt-0 seed, while persisted MORPH state can no longer alter generation.
  hash = mixByte(hash, 0);
  hash = mixByte(hash, 0);
  hash = mixByte(hash, static_cast<uint8_t>(route));
  return hash;
}

uint32_t realizationSeedFor(uint32_t selectionSeed, uint32_t attemptOrdinal) {
  if (attemptOrdinal == 0) return selectionSeed;
  return mix32(selectionSeed ^
               mix32(attemptOrdinal ^ kGenerationAttemptSalt));
}

void applyFullMaterialRerollArticulation(uint32_t attemptOrdinal,
                                         DrumPatternSet& drums) {
  if (attemptOrdinal == 0) return;

  uint16_t hitCount = 0;
  for (int voice = 0; voice < DrumPatternSet::kVoices; ++voice) {
    for (int step = 0; step < DrumPattern::kSteps; ++step) {
      if (drums.voices[voice].steps[step].hit) ++hitCount;
    }
  }
  if (hitCount == 0) return;

  // Realization is intentionally bounded and can occasionally quantize two
  // adjacent RNG seeds to the same topology. Give every non-zero full-material
  // reroll a deterministic articulation within that topology. Attempt zero is
  // untouched for compatibility; selection/composition metadata is untouched.
  uint16_t target = static_cast<uint16_t>((attemptOrdinal - 1u) % hitCount);
  for (int voice = 0; voice < DrumPatternSet::kVoices; ++voice) {
    for (int step = 0; step < DrumPattern::kSteps; ++step) {
      DrumStep& event = drums.voices[voice].steps[step];
      if (!event.hit) continue;
      if (target != 0) {
        --target;
        continue;
      }
      event.accent = !event.accent;
      constexpr uint8_t kVelocityDelta = 9;
      event.velocity = event.velocity <= 127u - kVelocityDelta
          ? static_cast<uint8_t>(event.velocity + kVelocityDelta)
          : static_cast<uint8_t>(event.velocity - kVelocityDelta);
      return;
    }
  }
}

void applySynthRerollArticulation(uint32_t attemptOrdinal,
                                  SynthPattern& pattern) {
  if (attemptOrdinal == 0) return;

  uint8_t noteCount = 0;
  for (const SynthStep& event : pattern.steps) {
    if (event.note >= 0) ++noteCount;
  }
  if (noteCount == 0) return;

  uint8_t target = static_cast<uint8_t>((attemptOrdinal - 1u) % noteCount);
  for (SynthStep& event : pattern.steps) {
    if (event.note < 0) continue;
    if (target != 0) {
      --target;
      continue;
    }
    event.accent = !event.accent;
    constexpr uint8_t kVelocityDelta = 7;
    event.velocity = event.velocity <= 127u - kVelocityDelta
        ? static_cast<uint8_t>(event.velocity + kVelocityDelta)
        : static_cast<uint8_t>(event.velocity - kVelocityDelta);
    return;
  }
}

bool sameDrumMaterial(const DrumPatternSet& left,
                      const DrumPatternSet& right) {
  for (int voice = 0; voice < DrumPatternSet::kVoices; ++voice) {
    for (int step = 0; step < DrumPattern::kSteps; ++step) {
      const DrumStep& a = left.voices[voice].steps[step];
      const DrumStep& b = right.voices[voice].steps[step];
      if (a.hit != b.hit || a.accent != b.accent ||
          a.velocity != b.velocity || a.timing != b.timing ||
          a.fx != b.fx || a.fxParam != b.fxParam ||
          a.probability != b.probability) {
        return false;
      }
    }
  }
  return true;
}

bool sameSynthMaterial(const SynthPattern& left,
                       const SynthPattern& right) {
  for (int step = 0; step < SynthPattern::kSteps; ++step) {
    const SynthStep& a = left.steps[step];
    const SynthStep& b = right.steps[step];
    if (a.note != b.note || a.slide != b.slide || a.accent != b.accent ||
        a.ghost != b.ghost || a.velocity != b.velocity ||
        a.timing != b.timing || a.fx != b.fx ||
        a.fxParam != b.fxParam || a.probability != b.probability) {
      return false;
    }
  }
  return true;
}

bool validLevel(RealizationLevel level) {
  return static_cast<uint8_t>(level) < static_cast<uint8_t>(RealizationLevel::Count);
}

RhythmRoleMask deferredSynthRoles() {
  return static_cast<RhythmRoleMask>(
      rhythmRoleBit(RhythmRole::BassRhythm) |
      rhythmRoleBit(RhythmRole::ChordRhythm) |
      rhythmRoleBit(RhythmRole::MelodicRhythm));
}

StepMask roleOnsets(const RoleRhythmPlan& role) {
  return static_cast<StepMask>(role.structural | role.secondary | role.ghosts);
}

uint8_t onsetCount(StepMask mask) {
  uint8_t result = 0;
  while (mask != 0) {
    result = static_cast<uint8_t>(result + (mask & 1u));
    mask = static_cast<StepMask>(mask >> 1u);
  }
  return result;
}

StepMask protectedSpaceFor(const RhythmArchetype& archetype, RhythmRole role) {
  StepMask result = 0;
  const RhythmRoleMask roleBit = rhythmRoleBit(role);
  for (uint8_t index = 0; index < archetype.protectedSpaceCount; ++index) {
    const ProtectedSpace& space = archetype.protectedSpaces[index];
    if ((space.affectedRoles & roleBit) != 0)
      result = static_cast<StepMask>(result | space.steps);
  }
  return result;
}

bool sparseSemanticBarsAllowed(const GenreSettings& settings,
                               RhythmFamily family) {
  return family == RhythmFamily::DubPulse ||
         family == RhythmFamily::SparsePulse ||
         family == RhythmFamily::HipHopBackbeat ||
         settings.generativeMode == static_cast<uint8_t>(GenerativeMode::LoFi) ||
         settings.generativeMode == static_cast<uint8_t>(GenerativeMode::HipHop) ||
         settings.generativeMode == static_cast<uint8_t>(GenerativeMode::FunkSoul);
}

uint8_t semanticBarOrdinal(
    const GenreSettings& settings,
    const StrongRhythmMigrationContext& context) {
  if (context.phraseBarOrdinal != kUnspecifiedPhraseBarOrdinal) {
    return phraseVocabularyBarOrdinal(context.phraseBarOrdinal);
  }

  const bool useAddress =
      settings.generativeMode == static_cast<uint8_t>(GenerativeMode::LoFi) ||
      settings.generativeMode == static_cast<uint8_t>(GenerativeMode::HipHop) ||
      settings.generativeMode == static_cast<uint8_t>(GenerativeMode::FunkSoul);
  return useAddress
      ? static_cast<uint8_t>(context.patternAddress & 0xFF)
      : 0;
}

SemanticSynthBRole semanticSynthBRole(CompositionSecondaryRole role) {
  switch (role) {
    case CompositionSecondaryRole::Chord: return SemanticSynthBRole::Chord;
    case CompositionSecondaryRole::Melodic: return SemanticSynthBRole::Melodic;
    case CompositionSecondaryRole::ChordWithMelodicFill:
      return SemanticSynthBRole::ChordWithMelodicFill;
    case CompositionSecondaryRole::Count: break;
  }
  return SemanticSynthBRole::Melodic;
}

StepMask admittedMelodicContinuations(StepMask originalOnsets,
                                      StepMask originalContinuations,
                                      StepMask admittedOnsets,
                                      StepMask blocked) {
  StepMask result = 0;
  bool active = false;
  for (uint8_t step = 0; step < kStepsPerBar; ++step) {
    const StepMask bit = stepBit(step);
    if ((originalOnsets & bit) != 0) {
      active = (admittedOnsets & bit) != 0;
      continue;
    }
    if ((originalContinuations & bit) != 0 && active &&
        (blocked & bit) == 0) {
      result = static_cast<StepMask>(result | bit);
      continue;
    }
    active = false;
  }
  return result;
}

bool stage14BaseGenre(GenerativeMode mode) {
  switch (mode) {
    case GenerativeMode::House:
    case GenerativeMode::Techno:
    case GenerativeMode::HipHop:
    case GenerativeMode::FunkSoul:
    case GenerativeMode::UkGarage:
    case GenerativeMode::DrumAndBass:
    case GenerativeMode::LoFi:
      return true;
    default:
      return false;
  }
}

uint8_t profileDensityIntentCenter(const GenerationCorridor& corridor) {
  return static_cast<uint8_t>(
      (static_cast<uint16_t>(corridor.densityMin) +
       static_cast<uint16_t>(corridor.densityMax) + 1u) /
      2u);
}

bool freezeStructuralDensityIntent(
    const GenerationCompositionResult& composition,
    const ReferenceVocabulary::Definition& definition,
    StrongRhythmFrozenSelection& destination) {
  const RhythmArchetype* archetype =
      ReferenceVocabulary::archetypeFor(definition.key);
  if (archetype == nullptr) return false;
  destination.structuralDensityTarget = projectStructuralDensityTarget(
      *archetype, profileDensityIntentCenter(composition.corridor));
  return destination.structuralDensityTarget != kNoStructuralDensityTarget;
}

void copyCompositionToResult(const GenerationCompositionResult& composition,
                             StrongRhythmMigrationResult& result) {
  result.compositionStatus = composition.status;
  result.selectionMode = composition.rhythmSelectionMode;
  result.normalizedSelectionToAuto = composition.normalizedRhythmToAuto;
  result.suggestedFeel = composition.suggestedFeel;
  result.bassRhythmId = composition.bassRhythm;
  result.chordRhythmId = composition.chordRhythm;
  result.progressionId = composition.progression;
  result.melodicRhythmId = composition.melodicRhythm;
  result.motifShapeId = composition.motifShape;
  result.phraseLaw = composition.phraseLaw;
  result.phraseBars = composition.phraseBars;
  result.corridor = composition.corridor;
  result.synthBRole = semanticSynthBRole(composition.secondaryRole);
}

bool validMigrationContext(const StrongRhythmMigrationContext& context) {
  return context.patternAddress >= 0 &&
         context.patternAddress < kMaxGlobalPatterns &&
         validLevel(context.level) &&
         isSelectableFeelProfile(context.feelProfile) &&
         context.feelAmount <= 100;
}

}  // namespace

TrajectoryId phraseTrajectoryForLaw(PhraseEvolutionLawId law,
                                    RealizationLevel level) {
  // Shipped bar-function programmes, from reference_phrase_vocabulary.cpp:
  //   1  Statement x4
  //   5  Statement . Response . Repeat . Return
  //   6  Statement . Repeat . Reduction . Return          P2/P3
  //   7  Statement . Build . RepeatWithGhosts . Turnaround   P3
  //   8  Statement . RepeatWithGhosts . Break . Return       P3
  const bool transformation = level == RealizationLevel::P3Transformation;
  switch (law) {
    case PhraseEvolutionLawId::Loop:
      // Loop is the neutral: one statement repeated, i.e. today's behaviour.
      return kNoTrajectoryId;
    case PhraseEvolutionLawId::RepeatReply:
      return 5;
    case PhraseEvolutionLawId::DevelopReturn:
      return transformation ? 7 : 6;
    case PhraseEvolutionLawId::SparseDrift:
      return transformation ? 8 : 3;
    default:
      return kNoTrajectoryId;
  }
}

StrongRhythmRoute selectStrongRhythmRoute(const GenreSettings& settings) {
  if (settings.generativeMode >= kGenerativeModeCount)
    return StrongRhythmRoute::Legacy;

  const GenerativeMode mode = static_cast<GenerativeMode>(settings.generativeMode);
  switch (settings.recipe) {
    case 2:
      if (mode == GenerativeMode::Broken) return StrongRhythmRoute::DrumAndBass;
      break;
    case 5:
      if (mode == GenerativeMode::Reggae) return StrongRhythmRoute::DubTechno;
      break;
    case 6:
      if (mode == GenerativeMode::Acid) return StrongRhythmRoute::ChicagoJack;
      break;
    case 7:
      if (mode == GenerativeMode::Acid) return StrongRhythmRoute::RollingAcid;
      break;
    case 10:
      if (mode == GenerativeMode::Reggae) return StrongRhythmRoute::DeepChord;
      break;
    case 1:
    case 3:
    case 8:
    case 9:
      if (mode == GenerativeMode::Broken)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case 4:
      if (mode == GenerativeMode::Rave)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case 11:
      if (mode == GenerativeMode::Reggae)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kClassicChillRecipeId:
    case kDrunkenGrooveRecipeId:
    case kLoFiHouseRecipeId:
    case kMinimalSleepRecipeId:
      if (mode == GenerativeMode::LoFi)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kGoldenEraRecipeId:
    case kDustyJazzRecipeId:
      if (mode == GenerativeMode::HipHop)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kDnbAtmosRecipeId:
    case kDnbFunkRecipeId:
    case kDnbDanceRecipeId:
    case kDnbNeuroRecipeId:
      // P02: the DnB poles run the Stage-7 composition route so the DnB idiom
      // (bass, lead and drum grammar) is reached in migrateStrongRhythmMaterial.
      if (mode == GenerativeMode::DrumAndBass)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kHouseCorpusRecipeId:
      // Genre-lab House: same route as House BASE, so the House idiom writes the
      // drums from the profile header in migrateStrongRhythmMaterial.
      if (mode == GenerativeMode::House)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kTechnoCorpusRecipeId:
      // Genre-lab Techno: same route as Techno BASE (Stage 7), so the Techno idiom
      // writes the drums from the genre tables in migrateStrongRhythmMaterial.
      if (mode == GenerativeMode::Techno)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kElectroCorpusRecipeId:
      // Genre-lab Electro: same route as Electro BASE (Stage 7), so the Electro idiom
      // writes the drums from the genre tables in migrateStrongRhythmMaterial.
      if (mode == GenerativeMode::Electro)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kDnbCorpusRecipeId:
      // Genre-lab DnB: same route as DnB BASE (Stage 7), so the DnB idiom writes bass and lead
      // and the drums come from the genre tables in migrateStrongRhythmMaterial.
      if (mode == GenerativeMode::DrumAndBass)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kRaveCorpusRecipeId:
      // Genre-lab Rave: the Rave BASE route below (RaveBase); GenreIdiom::apply writes only
      // the drums from the genre tables.
      break;
    case kAcidCorpusRecipeId:
      // Genre-lab Acid: the Acid BASE route below (AcidBase); the Acid idioms write bass and
      // Synth B as for BASE, the drums come from the genre tables.
    case kDarksynthCorpusRecipeId:
      // Genre-lab Darksynth: the Darksynth BASE route below (TechnoBase); the Darksynth idiom
      // keeps bass and Synth B and writes the drums from the genre tables.
      break;
    case kOutrunCorpusPlusRecipeId:
    case kOutrunCorpusRecipeId:
      // Genre-lab Outrun Corpus: same route as Outrun BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::Outrun)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kReggaeCorpusRecipeId:
      // Genre-lab Reggae Corpus: same route as Reggae BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::Reggae)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kTripHopCorpusPlusRecipeId:
    case kTripHopCorpusRecipeId:
      // Genre-lab TripHop Corpus: same route as TripHop BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::TripHop)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kBrokenCorpusRecipeId:
      // Genre-lab Broken Corpus: same route as Broken BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::Broken)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kChipCorpusRecipeId:
      // Genre-lab Chip Corpus: same route as Chip BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::Chip)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kHipHopCorpusPlusRecipeId:
    case kHipHopCorpusRecipeId:
      // Genre-lab HipHop Corpus: same route as HipHop BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::HipHop)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kFunkSoulCorpusRecipeId:
      // Genre-lab FunkSoul Corpus: same route as FunkSoul BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::FunkSoul)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kUkGarageCorpusRecipeId:
      // Genre-lab UkGarage Corpus: same route as UkGarage BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::UkGarage)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kLoFiCorpusPlusRecipeId:
    case kLoFiCorpusRecipeId:
      // Genre-lab LoFi Corpus: same route as LoFi BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::LoFi)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kUkGarageCorpusPlusRecipeId:
      // Genre-lab UkGarage Corpus+: same route as UkGarage BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::UkGarage)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kChipCorpusPlusRecipeId:
      // Genre-lab Chip Corpus+: same route as Chip BASE (Stage 7), only in its own mode.
      if (mode == GenerativeMode::Chip)
        return StrongRhythmRoute::Stage7Composition;
      break;
    case kBaseRecipeId: break;
    default: return StrongRhythmRoute::Legacy;
  }

  switch (mode) {
    case GenerativeMode::Acid: return StrongRhythmRoute::AcidBase;
    case GenerativeMode::Darksynth: return StrongRhythmRoute::TechnoBase;
    case GenerativeMode::Rave: return StrongRhythmRoute::RaveBase;
    case GenerativeMode::Outrun:
    case GenerativeMode::Electro:
    case GenerativeMode::Reggae:
    case GenerativeMode::TripHop:
    case GenerativeMode::Broken:
    case GenerativeMode::Chip:
      return StrongRhythmRoute::Stage7Composition;
    default:
      return stage14BaseGenre(mode) ? StrongRhythmRoute::Stage7Composition
                                    : StrongRhythmRoute::Legacy;
  }
}

StrongRhythmMigrationResult resolveStrongRhythmFrozenSelection(
    const GenreSettings& settings,
    const StrongRhythmMigrationContext& context,
    uint16_t phraseGenerationIdentity,
    StrongRhythmFrozenSelection& destination) {
  StrongRhythmMigrationResult result{};
  destination = StrongRhythmFrozenSelection{};
  result.route = selectStrongRhythmRoute(settings);
  if (result.route == StrongRhythmRoute::Legacy) {
    result.status = StrongRhythmMigrationStatus::Legacy;
    return result;
  }
  if (!validMigrationContext(context) ||
      phraseGenerationIdentity == kUnspecifiedPhraseGenerationIdentity) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }

  const uint32_t selectionSeed = projectSeedFor(settings, result.route);
  destination.route = result.route;
  destination.selectionGeneration.projectSeed = selectionSeed;
  destination.selectionGeneration.phraseOrdinal = phraseGenerationIdentity;
  destination.realizationGeneration.projectSeed = realizationSeedFor(
      selectionSeed, context.generationAttemptOrdinal);
  destination.realizationGeneration.phraseOrdinal = phraseGenerationIdentity;
  destination.phraseGenerationIdentity = phraseGenerationIdentity;
  destination.composition = resolveGenerationComposition(
      settings, destination.selectionGeneration);
  copyCompositionToResult(destination.composition, result);
  if (destination.composition.status != GenerationCompositionStatus::Ok) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  // GF2-I2: FEEL is arbitrated once, here, where the composition identity is
  // known and before any physical materialization.
  destination.resolvedFeel = resolveFeelProfile(
      context.feelProfile, destination.composition.suggestedFeel);
  result.resolvedFeel = destination.resolvedFeel;
  const ReferenceVocabulary::Definition* definition =
      ReferenceVocabulary::definitionForId(
          destination.composition.rhythmArchetypeId);
  if (definition == nullptr ||
      !freezeStructuralDensityIntent(
          destination.composition, *definition, destination)) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  result.archetype = definition->key;
  destination.resolved = true;
  result.status = StrongRhythmMigrationStatus::Applied;
  return result;
}

StrongRhythmMigrationResult resolveStrongRhythmFrozenSelectionForPhraseBars(
    const GenreSettings& settings,
    const StrongRhythmMigrationContext& context,
    uint16_t phraseGenerationIdentity,
    uint8_t requestedPhraseBars,
    PhraseLengthRequestResult& lengthResult,
    StrongRhythmFrozenSelection& destination) {
  StrongRhythmMigrationResult result{};
  destination = StrongRhythmFrozenSelection{};
  lengthResult = PhraseLengthRequestResult{};
  result.route = selectStrongRhythmRoute(settings);
  if (result.route == StrongRhythmRoute::Legacy) {
    result.status = StrongRhythmMigrationStatus::Legacy;
    return result;
  }
  if (!validMigrationContext(context) ||
      phraseGenerationIdentity == kUnspecifiedPhraseGenerationIdentity) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }

  const uint32_t selectionSeed = projectSeedFor(settings, result.route);
  destination.route = result.route;
  destination.selectionGeneration.projectSeed = selectionSeed;
  destination.selectionGeneration.phraseOrdinal = phraseGenerationIdentity;
  destination.realizationGeneration.projectSeed = realizationSeedFor(
      selectionSeed, context.generationAttemptOrdinal);
  destination.realizationGeneration.phraseOrdinal = phraseGenerationIdentity;
  destination.phraseGenerationIdentity = phraseGenerationIdentity;
  lengthResult = resolveGenerationCompositionForPhraseBars(
      settings, destination.selectionGeneration, requestedPhraseBars);
  destination.composition = lengthResult.composition;
  copyCompositionToResult(destination.composition, result);
  if (lengthResult.status != PhraseLengthRequestStatus::Accepted ||
      destination.composition.status != GenerationCompositionStatus::Ok) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  // GF2-I2: one FEEL resolution for the whole phrase, shared by every bar.
  destination.resolvedFeel = resolveFeelProfile(
      context.feelProfile, destination.composition.suggestedFeel);
  result.resolvedFeel = destination.resolvedFeel;
  const ReferenceVocabulary::Definition* definition =
      ReferenceVocabulary::definitionForId(
          destination.composition.rhythmArchetypeId);
  if (definition == nullptr ||
      !freezeStructuralDensityIntent(
          destination.composition, *definition, destination)) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  result.archetype = definition->key;
  destination.resolved = true;
  result.status = StrongRhythmMigrationStatus::Applied;
  return result;
}

StrongRhythmMigrationResult migrateStrongRhythmDrums(
    const GenreSettings& settings,
    const StrongRhythmMigrationContext& context,
    DrumPatternSet& destination) {
  StrongRhythmMigrationResult result{};
  StrongRhythmFrozenSelection compatibilitySelection{};
  const StrongRhythmFrozenSelection* selection = context.frozenSelection;
  if (selection == nullptr) {
    const StrongRhythmMigrationResult resolved =
        resolveStrongRhythmFrozenSelection(
            settings, context,
            static_cast<uint16_t>(context.patternAddress),
            compatibilitySelection);
    if (resolved.status != StrongRhythmMigrationStatus::Applied) return resolved;
    selection = &compatibilitySelection;
  }
  if (!validMigrationContext(context) || !selection->resolved ||
      selection->phraseGenerationIdentity ==
          kUnspecifiedPhraseGenerationIdentity) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  result.route = selection->route;
  copyCompositionToResult(selection->composition, result);
  // The frozen selection owns the arbitration; materialization never re-reads
  // the raw Scene selection mode.
  result.resolvedFeel = selection->resolvedFeel;
  if (!isValidFeelProfile(result.resolvedFeel)) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  const ReferenceVocabulary::Definition* definition =
      ReferenceVocabulary::definitionForId(
          selection->composition.rhythmArchetypeId);
  if (definition == nullptr) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  result.archetype = definition->key;

  RhythmRealizationRequest request{};
  request.catalog = &ReferenceVocabulary::catalog();
  request.archetypeId = definition->archetypeId;
  request.phraseBars = 1;
  request.level = context.level;
  request.generation = selection->realizationGeneration;
  request.structuralDensityTarget = selection->structuralDensityTarget;

  const RhythmRealizationResult realization = realizeRhythmPhrase(request);
  result.realizationStatus = realization.status;
  if (realization.status != RealizationStatus::Ok &&
      realization.status != RealizationStatus::ValidButSparse) {
    result.status = StrongRhythmMigrationStatus::RealizationFailed;
    return result;
  }

  // GF2-I3: the phrase owner evolves the whole bar-function programme once at
  // PREPARE and hands this bar's plan down through the existing execution
  // override. The shared migration keeps its one-bar contract and never owns
  // multi-bar vocabulary: it only accepts a plan someone else already realized.
  RhythmPhrasePlan plan = realization.plan;
  if (context.phraseExecutionOverride != nullptr &&
      context.phraseExecutionOverride->barPlan != nullptr) {
    // BarEvolution has already applied the bar function to the masks, so the
    // tag is normalized to Statement for the one-bar physical materializer,
    // exactly as the audition path does.
    result.phraseBarFunction = context.phraseExecutionOverride->barPlan->function;
    plan = RhythmPhrasePlan{};
    plan.barCount = 1;
    plan.level = realization.plan.level;
    plan.bars[0] = *context.phraseExecutionOverride->barPlan;
    plan.bars[0].function = BarFunction::Statement;
  }

  result.chordOnsets = roleOnsets(
      plan.bars[0].roles[static_cast<uint8_t>(RhythmRole::ChordRhythm)]);

  MaterializedPatterns candidate{};
  PatternMaterializationDiagnostics diagnostics{};
  const PatternMaterializerBinding binding =
      standardDrumPatternBinding(deferredSynthRoles());
  result.materializationStatus = materializeRhythmPattern(
      plan, binding, candidate, &diagnostics);
  if (result.materializationStatus != PatternMaterializeStatus::Ok) {
    result.status = StrongRhythmMigrationStatus::MaterializationFailed;
    return result;
  }
  result.feelStatus = applyFeelToMaterializedPattern(
      plan, binding, result.resolvedFeel, context.feelAmount,
      request.generation, candidate);
  if (result.feelStatus != FeelPatternApplyStatus::Ok) {
    result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
    return result;
  }

  DrumPatternSet next = destination;
  for (int voice = 0; voice < DrumPatternSet::kVoices; ++voice)
    next.voices[voice] = candidate.drums.voices[voice];
  destination = next;
  result.status = StrongRhythmMigrationStatus::Applied;
  return result;
}

namespace {

bool validTonalContext(const StrongRhythmMigrationContext& context) {
  return context.rootPitchClass <= 11 &&
         isValidScaleTypeValue(context.scaleTypeValue);
}

bool usableTonalResult(const TonalMaterializationResult& result) {
  return result.status == TonalMaterializationStatus::Ok ||
         result.status == TonalMaterializationStatus::ValidButEmpty;
}

TonalMaterializationResult materializeRole(
    const StrongRhythmMigrationContext& context,
    const TonalRegisterCorridor& corridor,
    const ChordProgressionPlan& progression,
    GroovePuterHarmony::HarmonicStrategy harmonicStrategy,
    StepMask harmonicEventOnsets,
    StepMask onsets,
    StepMask continuations,
    const int8_t* tonalOffsets,
    uint16_t semitoneOffsetOrdinals) {
  TonalMaterializationRequest request{};
  request.onsets = onsets;
  request.continuations = continuations;
  request.harmonicEventOnsets = harmonicEventOnsets;
  request.progression = progression;
  request.harmonicStrategy = harmonicStrategy;
  request.semitoneOffsetOrdinals = semitoneOffsetOrdinals;
  for (uint8_t ordinal = 0; ordinal < kStepsPerBar; ++ordinal)
    request.tonalOffsets[ordinal] = tonalOffsets == nullptr ? 0 : tonalOffsets[ordinal];
  request.rootPitchClass = context.rootPitchClass;
  request.scaleTypeValue = context.scaleTypeValue;
  request.minMidi = corridor.minMidi;
  request.maxMidi = corridor.maxMidi;
  request.maxAdjacentLeapSemitones = corridor.maxAdjacentLeapSemitones;
  return materializeTonalIntent(request);
}

uint8_t boundedMelodicOffsets(const MelodicPitchIntentPlan& plan,
                              StepMask admittedOnsets,
                              const ChordProgressionPlan& progression,
                              uint8_t rootPitchClass,
                              ScaleTypeValue scaleTypeValue,
                              const TonalRegisterCorridor& corridor,
                              int8_t* destination) {
  uint8_t output = 0;
  for (uint8_t ordinal = 0; ordinal < plan.onsetCount; ++ordinal) {
    if ((admittedOnsets & stepBit(plan.onsetSteps[ordinal])) == 0) continue;
    int offset = plan.degreeOffsets[ordinal];
    const uint8_t eventCount = progression.eventCount == 0
        ? 1
        : progression.eventCount;
    // Preserve the generated scale-degree contour where the harmonic root's
    // available MIDI anchors can represent it inside the role corridor.
    while (offset != 0) {
      bool fits = true;
      for (uint8_t eventIndex = 0; eventIndex < eventCount; ++eventIndex) {
        const HarmonicEvent event = progression.eventCount == 0
            ? HarmonicEvent{}
            : progression.events[eventIndex];
        const int eventDegree = event.degree;
        const int displacement =
            scaleDegreeToSemitone(scaleTypeValue, eventDegree + offset) -
            scaleDegreeToSemitone(scaleTypeValue, eventDegree);
        int eventRootPitchClass =
            static_cast<int>(rootPitchClass) +
            scaleDegreeToSemitone(scaleTypeValue, eventDegree) +
            event.rootOffsetSemitones;
        eventRootPitchClass %= 12;
        if (eventRootPitchClass < 0) eventRootPitchClass += 12;
        const int lowestAnchor = static_cast<int>(corridor.minMidi) +
            (eventRootPitchClass - static_cast<int>(corridor.minMidi % 12u) +
             12) % 12;
        const int highestAnchor = static_cast<int>(corridor.maxMidi) -
            (static_cast<int>(corridor.maxMidi % 12u) - eventRootPitchClass +
             12) % 12;
        const int positiveRoom = static_cast<int>(corridor.maxMidi) - lowestAnchor;
        const int negativeRoom = highestAnchor - static_cast<int>(corridor.minMidi);
        if (displacement > positiveRoom || displacement < -negativeRoom) {
          fits = false;
          break;
        }
      }
      if (fits) break;
      offset += offset > 0 ? -1 : 1;
    }
    destination[output++] = static_cast<int8_t>(offset);
  }
  return output;
}

}  // namespace

namespace {

// Attacks, held steps (same pitch, slid into) and the pitch class at each
// attack, read back from a committed bass pattern.
void rebuildBassEvidenceFromPattern(const SynthPattern& bass,
                                    StrongRhythmMigrationResult& result) {
  StepMask onsets = 0;
  StepMask continuations = 0;
  BassPitchClassWitness witness{};
  for (uint8_t step = 0; step < kStepsPerBar; ++step) {
    const SynthStep& event = bass.steps[step];
    if (event.note < 0) continue;
    const bool held = step > 0 && event.slide && bass.steps[step - 1].note == event.note;
    if (held) {
      continuations = static_cast<StepMask>(continuations | stepBit(step));
    } else {
      onsets = static_cast<StepMask>(onsets | stepBit(step));
      (void)witness.setPitchClass(step, static_cast<uint8_t>(event.note % 12));
    }
  }
  result.bassRhythmPlan.onsets = onsets;
  result.bassRhythmPlan.continuations = continuations;
  result.bassPitchClassWitness = witness;
  result.bassPitchClassWitnessAvailable = true;
}

// Genre-lab "Corpus+" synths: the chord of every step of this bar (step_chord_builder.h).
bool buildStepChords(const StrongRhythmMigrationContext& context,
                     GroovePuterHarmony::HarmonicStrategy strategy,
                     const HarmonicRhythmPlan& rhythm, const ChordProgressionPlan& progression,
                     uint8_t tonicPc, ScaleTypeValue scale, GenreIdiom::StepChords& out) {
  const GroovePuterHarmony::PreparedGraphHarmony* graph = nullptr;
  uint32_t firstOrdinal = 0;
  if (strategy == GroovePuterHarmony::HarmonicStrategy::Graph) {
    const StrongRhythmPhraseExecutionOverride* execution = context.phraseExecutionOverride;
    if (execution == nullptr || execution->harmonicSourceView == nullptr ||
        execution->harmonicSourceView->graphSource == nullptr) {
      out.valid = false;
      return false;
    }
    graph = execution->harmonicSourceView->graphSource;
    firstOrdinal = static_cast<uint32_t>(execution->firstGlobalHarmonicOrdinal);
  }
  return step_chords::build(graph, firstOrdinal, rhythm, progression, tonicPc, scale, out);
}

StrongRhythmMigrationResult migrateStrongRhythmMaterial(
    const GenreSettings& settings,
    const StrongRhythmMigrationContext& context,
    DrumPatternSet& drums,
    SynthPattern& synthA,
    SynthPattern& synthB,
    bool replaceDrums) {
  DrumPatternSet nextDrums = drums;
  StrongRhythmMigrationResult result =
      migrateStrongRhythmDrums(settings, context, nextDrums);
  if (result.status != StrongRhythmMigrationStatus::Applied) return result;
  // GF2-I2: every role of one musical decision hears the exact FEEL the frozen
  // selection arbitrated for the drums. No role re-resolves it.
  const FeelProfileId resolvedFeel = result.resolvedFeel;
  if (!replaceDrums) nextDrums = drums;
  if (context.tonalMaterializationEnabled && !validTonalContext(context)) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }

  const ReferenceVocabulary::Definition* definition =
      ReferenceVocabulary::definitionFor(result.archetype);
  const RhythmArchetype* archetype = definition == nullptr ? nullptr
      : ReferenceVocabulary::archetypeFor(result.archetype);
  if (definition == nullptr || archetype == nullptr) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }

  // A rest bar only makes sense inside a phrase; a single G on one slot that
  // comes out empty reads as a broken generator (0.9.18, LoFi on odd slots).
  const bool allowSparse =
      context.phraseBarOrdinal != kUnspecifiedPhraseBarOrdinal &&
      sparseSemanticBarsAllowed(settings, definition->family);
  const uint8_t barOrdinal = semanticBarOrdinal(settings, context);
  const TonalGenerationProfile tonalProfile =
      tonalGenerationProfileFor(settings);
  GenerationContext materializationGeneration{};
  if (context.frozenSelection != nullptr) {
    materializationGeneration = context.frozenSelection->realizationGeneration;
  } else {
    const uint32_t selectionSeed = projectSeedFor(settings, result.route);
    materializationGeneration.projectSeed = realizationSeedFor(
        selectionSeed, context.generationAttemptOrdinal);
    materializationGeneration.phraseOrdinal =
        static_cast<uint16_t>(context.patternAddress);
  }

  BassRhythmRequest bassRequest{};
  bassRequest.requestedId = result.bassRhythmId;
  bassRequest.family = definition->family;
  bassRequest.archetypeId = definition->archetypeId;
  for (uint8_t step = 0; step < kStepsPerBar; ++step) {
    if (nextDrums.voices[KICK].steps[step].hit)
      bassRequest.kickOnsets = static_cast<StepMask>(
          bassRequest.kickOnsets | stepBit(step));
  }
  bassRequest.protectedSpace =
      protectedSpaceFor(*archetype, RhythmRole::BassRhythm);
  bassRequest.generation = materializationGeneration;
  bassRequest.barOrdinal = barOrdinal;
  bassRequest.allowEmptyBar = allowSparse;
  const BassRhythmResult bassBase = realizeBassRhythm(bassRequest);
  // P0-B1: bass follows the phrase bar function. `bass` is the plan actually used to build
  // Synth A (and exported as origin evidence); `bassBase` keeps the pre-function attacks so
  // other roles are not given freed positions. Statement/Repeat/Return/Response: identical.
  BassRhythmResult bassEffective = bassBase;
  bassEffective.plan = BarFunctionRoles::applyToBassPlan(
      result.phraseBarFunction, bassBase.plan, bassRequest.kickOnsets, bassRequest.protectedSpace);
  const BassRhythmResult& bass = bassEffective;
  result.bassRhythmStatus = bass.status;
  result.bassRhythmId = bass.plan.id;
  if (bass.status != BassRhythmStatus::Ok &&
      bass.status != BassRhythmStatus::ValidButEmpty) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  result.bassRhythmPlan = bass.plan;
  result.bassRhythmPlanAvailable = true;

  BassPitchBehaviorResult bassPitch{};
  if (context.tonalMaterializationEnabled) {
    BassPitchBehaviorRequest pitchRequest{};
    pitchRequest.rhythmPlan = bass.plan;
    pitchRequest.archetypeId = definition->archetypeId;
    pitchRequest.generation = bassRequest.generation;
    pitchRequest.barOrdinal = barOrdinal;
    pitchRequest.policy = tonalProfile.bassPolicy;
    bassPitch = realizeBassPitchBehavior(pitchRequest);
    result.bassPitchBehaviorStatus = bassPitch.status;
    result.bassPitchContour = bassPitch.plan.contour;
    if (bassPitch.status != BassPitchBehaviorStatus::Ok &&
        bassPitch.status != BassPitchBehaviorStatus::ValidButEmpty) {
      result.status = StrongRhythmMigrationStatus::InvalidContext;
      return result;
    }
  }

  ChordRhythmRequest chordRequest{};
  chordRequest.requestedId = result.chordRhythmId;
  chordRequest.family = definition->family;
  chordRequest.archetypeId = definition->archetypeId;
  chordRequest.bassOnsets = bassBase.plan.onsets;
  chordRequest.protectedSpace =
      protectedSpaceFor(*archetype, RhythmRole::ChordRhythm);
  chordRequest.generation = bassRequest.generation;
  chordRequest.barOrdinal = barOrdinal;
  chordRequest.allowEmptyBar = allowSparse;
  const ChordRhythmResult chordBase = realizeChordRhythm(chordRequest);
  ChordRhythmResult chordEffective = chordBase;
  chordEffective.plan = BarFunctionRoles::applyToChordPlan(
      result.phraseBarFunction, chordBase.plan, bassBase.plan.onsets, chordRequest.protectedSpace);
  const ChordRhythmResult& chord = chordEffective;
  result.chordRhythmStatus = chord.status;
  result.chordRhythmId = chord.plan.id;
  result.chordOnsets = chord.plan.onsets;
  if (chord.status != ChordRhythmStatus::Ok &&
      chord.status != ChordRhythmStatus::ValidButEmpty) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }

  HarmonicRhythmResult harmonic{};
  ChordProgressionResult progression{};
  GroovePuterHarmony::HarmonicStrategy harmonicStrategy =
      GroovePuterHarmony::HarmonicStrategy::Legacy;
  if (context.phraseExecutionOverride == nullptr) {
    HarmonicRhythmRequest harmonicRequest{};
    harmonicRequest.progression = result.progressionId;
    harmonicRequest.phraseBarOrdinal =
        context.phraseBarOrdinal == kUnspecifiedPhraseBarOrdinal
            ? 0
            : context.phraseBarOrdinal;
    harmonic = realizeHarmonicRhythm(harmonicRequest);
    result.harmonicRhythmStatus = harmonic.status;
    result.harmonicEventOnsets = harmonic.plan.onsets;
    result.harmonicEventCount = harmonic.plan.eventCount;
    if (harmonic.status != HarmonicRhythmStatus::Ok) {
      result.status = StrongRhythmMigrationStatus::InvalidContext;
      return result;
    }

    ChordProgressionRequest progressionRequest{};
    progressionRequest.requestedId = result.progressionId;
    progressionRequest.family = definition->family;
    progressionRequest.generation = chordRequest.generation;
    progressionRequest.harmonicEventCount = harmonic.plan.eventCount;
    progressionRequest.phraseBars = 1;
    progression = realizeChordProgression(progressionRequest);
  } else {
    const StrongRhythmPhraseExecutionOverride& execution =
        *context.phraseExecutionOverride;
    const bool hasLegacySource = execution.progressionSource != nullptr;
    const bool hasTaggedSource = execution.harmonicSourceView != nullptr;
    if (execution.harmonicRhythm == nullptr ||
        hasLegacySource == hasTaggedSource ||
        (hasLegacySource && execution.progressionSource->period == 0) ||
        execution.harmonicRhythm->eventCount == 0 ||
        execution.harmonicRhythm->eventCount > kMaxHarmonicEvents) {
      result.status = StrongRhythmMigrationStatus::InvalidContext;
      return result;
    }
    if (hasTaggedSource) {
      const auto& view = *execution.harmonicSourceView;
      harmonicStrategy = view.strategy;
      if ((view.strategy == GroovePuterHarmony::HarmonicStrategy::Legacy &&
           (view.legacySource == nullptr || view.graphSource != nullptr ||
            view.legacySource->period == 0)) ||
          (view.strategy == GroovePuterHarmony::HarmonicStrategy::Graph &&
           (view.graphSource == nullptr || view.legacySource != nullptr)) ||
          static_cast<uint8_t>(view.strategy) >
              static_cast<uint8_t>(GroovePuterHarmony::HarmonicStrategy::Graph)) {
        result.status = StrongRhythmMigrationStatus::InvalidContext;
        return result;
      }
    }
    harmonic.status = HarmonicRhythmStatus::Ok;
    harmonic.plan = *execution.harmonicRhythm;
    progression.plan.id = hasLegacySource
        ? execution.progressionSource->id
        : harmonicStrategy == GroovePuterHarmony::HarmonicStrategy::Legacy
              ? execution.harmonicSourceView->legacySource->id
              : ProgressionId::Auto;
    progression.plan.eventCount = harmonic.plan.eventCount;
    for (uint8_t ordinal = 0; ordinal < harmonic.plan.eventCount; ++ordinal) {
      const uint32_t globalOrdinal =
          static_cast<uint32_t>(execution.firstGlobalHarmonicOrdinal + ordinal);
      const bool eventReady = hasTaggedSource
          ? GroovePuterHarmony::harmonicEventAt(
                *execution.harmonicSourceView, globalOrdinal,
                progression.plan.events[ordinal]) ==
                GroovePuterHarmony::HarmonyStatus::Ready
          : chordProgressionSourceEventAt(
                *execution.progressionSource, globalOrdinal,
                progression.plan.events[ordinal]);
      if (!eventReady) {
        result.status = StrongRhythmMigrationStatus::InvalidContext;
        return result;
      }
    }
    const uint8_t legacyPeriod = hasLegacySource
        ? execution.progressionSource->period
        : harmonicStrategy == GroovePuterHarmony::HarmonicStrategy::Legacy
              ? execution.harmonicSourceView->legacySource->period
              : 0;
    progression.status = legacyPeriod == 1
        ? ChordProgressionStatus::ValidButStatic
        : ChordProgressionStatus::Ok;
  }

  result.harmonicRhythmStatus = harmonic.status;
  result.harmonicEventOnsets = harmonic.plan.onsets;
  result.harmonicEventCount = harmonic.plan.eventCount;
  result.chordProgressionStatus = progression.status;
  result.progressionId = progression.plan.id;
  result.harmonicStrategy = harmonicStrategy;
  if (progression.status != ChordProgressionStatus::Ok &&
      progression.status != ChordProgressionStatus::ValidButStatic) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  if (progression.plan.eventCount != harmonic.plan.eventCount) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }
  result.harmonicPlan = harmonic.plan;
  result.harmonicProgression = progression.plan;
  result.harmonicRootPitchClass = context.rootPitchClass;
  result.harmonicScaleTypeValue = context.scaleTypeValue;

  MelodicMotifRequest melodicRequest{};
  melodicRequest.requestedRhythm = result.melodicRhythmId;
  melodicRequest.requestedShape = result.motifShapeId;
  melodicRequest.family = definition->family;
  melodicRequest.archetypeId = definition->archetypeId;
  melodicRequest.bassOnsets = bassBase.plan.onsets;
  melodicRequest.chordOnsets =
      result.synthBRole == SemanticSynthBRole::Melodic ? 0
                                                       : chordBase.plan.onsets;
  melodicRequest.protectedSpace =
      protectedSpaceFor(*archetype, RhythmRole::MelodicRhythm);
  melodicRequest.generation = bassRequest.generation;
  melodicRequest.barOrdinal = barOrdinal;
  melodicRequest.allowEmptyBar = allowSparse;
#ifdef GROOVEPUTER_M1_TEST_PROBE
  if (g_melodicRequestProbe != nullptr) {
    g_melodicRequestProbe->request = melodicRequest;
    g_melodicRequestProbe->captured = true;
  }
#endif
  const MelodicMotifResult melodic = realizeMelodicMotif(melodicRequest);
  result.melodicMotifStatus = melodic.status;
  result.melodicRhythmId = melodic.plan.rhythmId;
  result.motifShapeId = melodic.plan.motif.shape;
  if (melodic.status != MelodicMotifStatus::Ok &&
      melodic.status != MelodicMotifStatus::ValidButEmpty) {
    result.status = StrongRhythmMigrationStatus::InvalidContext;
    return result;
  }

  MelodicPitchIntentResult melodicPitch{};
  if (context.tonalMaterializationEnabled) {
    MelodicPitchIntentRequest pitchRequest{};
    pitchRequest.rhythmPlan = melodic.plan;
    pitchRequest.archetypeId = definition->archetypeId;
    pitchRequest.generation = melodicRequest.generation;
    pitchRequest.barOrdinal = barOrdinal;
    pitchRequest.policy = tonalProfile.melodicPolicy;
    pitchRequest.allowedOnsetSteps = kAllSteps;
    pitchRequest.allowedContinuationSteps = kAllSteps;
    pitchRequest.allowEmptyBar = allowSparse;
    melodicPitch = realizeMelodicPitchIntent(pitchRequest);
    result.melodicPitchIntentStatus = melodicPitch.status;
    result.melodicPitchContour = melodicPitch.plan.contour;
    if (melodicPitch.status != MelodicPitchIntentStatus::Ok &&
        melodicPitch.status != MelodicPitchIntentStatus::ValidButEmpty) {
      result.status = StrongRhythmMigrationStatus::InvalidContext;
      return result;
    }
  }

  SynthPattern nextSynthA{};
  SynthPattern nextSynthB{};

  if (!context.tonalMaterializationEnabled) {
    result.bassProjectionStatus = projectLegacyPitchPattern(
        synthA, bass.plan.onsets, bass.plan.continuations, nextSynthA);
    if (result.bassProjectionStatus != SemanticPatternProjectStatus::Ok) {
      result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
      return result;
    }
    result.bassFeelStatus = applyFeelToSemanticPattern(
        RhythmRole::BassRhythm, bass.plan.onsets, resolvedFeel,
        context.feelAmount, bassRequest.generation, nextSynthA);
    if (result.bassFeelStatus != FeelInterpretStatus::Ok) {
      result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
      return result;
    }

    if (result.synthBRole == SemanticSynthBRole::Chord) {
      result.chordProjectionStatus = projectLegacyPitchPattern(
          synthB, chord.plan.onsets, chord.plan.continuations, nextSynthB);
      if (result.chordProjectionStatus != SemanticPatternProjectStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.chordFeelStatus = applyFeelToSemanticPattern(
          RhythmRole::ChordRhythm, chord.plan.onsets, resolvedFeel,
          context.feelAmount, chordRequest.generation, nextSynthB);
      if (result.chordFeelStatus != FeelInterpretStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }
      result.chordRhythmApplied = true;
    } else if (result.synthBRole == SemanticSynthBRole::Melodic) {
      result.melodicProjectionStatus = projectLegacyPitchPatternWithOrder(
          synthB, melodic.plan.onsets, melodic.plan.continuations,
          melodic.plan.motif.sourceOrder, melodic.plan.motif.sourceOrderCount,
          nextSynthB);
      if (result.melodicProjectionStatus != SemanticPatternProjectStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.melodicFeelStatus = applyFeelToSemanticPattern(
          RhythmRole::MelodicRhythm, melodic.plan.onsets, resolvedFeel,
          context.feelAmount, melodicRequest.generation, nextSynthB);
      if (result.melodicFeelStatus != FeelInterpretStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }
      result.melodicRhythmApplied = true;
    } else {
      SynthPattern chordPattern{};
      result.chordProjectionStatus = projectLegacyPitchPattern(
          synthB, chord.plan.onsets, chord.plan.continuations, chordPattern);
      if (result.chordProjectionStatus != SemanticPatternProjectStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.chordFeelStatus = applyFeelToSemanticPattern(
          RhythmRole::ChordRhythm, chord.plan.onsets, resolvedFeel,
          context.feelAmount, chordRequest.generation, chordPattern);
      if (result.chordFeelStatus != FeelInterpretStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }

      const StepMask chordOccupied = static_cast<StepMask>(
          chord.plan.onsets | chord.plan.continuations);
      const StepMask admittedOnsets = static_cast<StepMask>(
          melodic.plan.onsets & ~chordOccupied);
      const StepMask admittedContinuations = admittedMelodicContinuations(
          melodic.plan.onsets, melodic.plan.continuations,
          admittedOnsets, chordOccupied);

      SynthPattern melodicPattern{};
      result.melodicProjectionStatus = projectLegacyPitchPatternWithOrder(
          synthB, admittedOnsets, admittedContinuations,
          melodic.plan.motif.sourceOrder, melodic.plan.motif.sourceOrderCount,
          melodicPattern);
      if (result.melodicProjectionStatus != SemanticPatternProjectStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.melodicFeelStatus = applyFeelToSemanticPattern(
          RhythmRole::MelodicRhythm, admittedOnsets, resolvedFeel,
          context.feelAmount, melodicRequest.generation, melodicPattern);
      if (result.melodicFeelStatus != FeelInterpretStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }

      nextSynthB = chordPattern;
      for (uint8_t step = 0; step < kStepsPerBar; ++step) {
        const StepMask bit = stepBit(step);
        if ((chordOccupied & bit) == 0 &&
            melodicPattern.steps[step].note >= 0) {
          nextSynthB.steps[step] = melodicPattern.steps[step];
        }
      }
      result.melodicFillOnsets = admittedOnsets;
      result.chordRhythmApplied = true;
      result.melodicRhythmApplied = true;
    }
  } else {
    const TonalMaterializationResult bassTonal = materializeRole(
        context, tonalProfile.bassRegister, progression.plan, harmonicStrategy,
        harmonic.plan.onsets, bassPitch.plan.onsets,
        bassPitch.plan.continuations, bassPitch.plan.tonalOffsets,
        bassPitch.plan.semitoneOffsetOrdinals);
    result.bassTonalStatus = bassTonal.status;
    result.bassTonalProjectionStatus = bassTonal.projectionStatus;
    if (!usableTonalResult(bassTonal)) {
      result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
      return result;
    }
    result.bassTonalAdaptStatus = adaptTonalPlanToSynthPattern(
        synthA, bassTonal.plan, bassPitch.plan.accentOnsets,
        bassPitch.plan.slideIntoOnsets, nextSynthA);
    if (result.bassTonalAdaptStatus != TonalPatternAdaptStatus::Ok) {
      result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
      return result;
    }
#ifdef GROOVEPUTER_M1_TEST_PROBE
    if (g_bassTonalPlanProbe != nullptr) {
      g_bassTonalPlanProbe->plan = bassTonal.plan;
      g_bassTonalPlanProbe->captured = true;
    }
#endif
    // D1-B1: origin witness from the exact plan adapted into Synth A above.
    result.bassPitchClassWitnessAvailable = makeBassPitchClassWitness(
        bassTonal.plan, bass.plan.onsets, result.bassPitchClassWitness);
    result.bassFeelStatus = applyFeelToSemanticPattern(
        RhythmRole::BassRhythm, bassPitch.plan.onsets, resolvedFeel,
        context.feelAmount, bassRequest.generation, nextSynthA);
    if (result.bassFeelStatus != FeelInterpretStatus::Ok) {
      result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
      return result;
    }

    if (result.synthBRole == SemanticSynthBRole::Chord) {
      const TonalMaterializationResult chordTonal = materializeRole(
          context, tonalProfile.secondaryRegister, progression.plan,
          harmonicStrategy,
          harmonic.plan.onsets, chord.plan.onsets, chord.plan.continuations,
          nullptr, 0);
      result.chordTonalStatus = chordTonal.status;
      result.chordTonalProjectionStatus = chordTonal.projectionStatus;
      if (!usableTonalResult(chordTonal)) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.chordTonalAdaptStatus = adaptTonalPlanToSynthPattern(
          synthB, chordTonal.plan, 0, 0, nextSynthB);
      if (result.chordTonalAdaptStatus != TonalPatternAdaptStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.chordFeelStatus = applyFeelToSemanticPattern(
          RhythmRole::ChordRhythm, chord.plan.onsets, resolvedFeel,
          context.feelAmount, chordRequest.generation, nextSynthB);
      if (result.chordFeelStatus != FeelInterpretStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }
      result.chordRhythmApplied = true;
    } else if (result.synthBRole == SemanticSynthBRole::Melodic) {
      int8_t boundedOffsets[kStepsPerBar]{};
      const uint8_t boundedCount = boundedMelodicOffsets(
          melodicPitch.plan, melodicPitch.plan.onsets, progression.plan,
          context.rootPitchClass,
          context.scaleTypeValue, tonalProfile.secondaryRegister,
          boundedOffsets);
      if (boundedCount != onsetCount(melodicPitch.plan.onsets)) {
        result.status = StrongRhythmMigrationStatus::InvalidContext;
        return result;
      }
      const TonalMaterializationResult melodicTonal = materializeRole(
          context, tonalProfile.secondaryRegister, progression.plan,
          harmonicStrategy,
          harmonic.plan.onsets, melodicPitch.plan.onsets,
          melodicPitch.plan.continuations, boundedOffsets, 0);
      result.melodicTonalStatus = melodicTonal.status;
      result.melodicTonalProjectionStatus = melodicTonal.projectionStatus;
      if (!usableTonalResult(melodicTonal)) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.melodicTonalAdaptStatus = adaptTonalPlanToSynthPattern(
          synthB, melodicTonal.plan, 0, 0, nextSynthB,
          melodic.plan.motif.sourceOrder, melodic.plan.motif.sourceOrderCount);
      if (result.melodicTonalAdaptStatus != TonalPatternAdaptStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.melodicFeelStatus = applyFeelToSemanticPattern(
          RhythmRole::MelodicRhythm, melodicPitch.plan.onsets,
          resolvedFeel, context.feelAmount,
          melodicRequest.generation, nextSynthB);
      if (result.melodicFeelStatus != FeelInterpretStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }
      result.melodicRhythmApplied = true;
    } else {
      const TonalMaterializationResult chordTonal = materializeRole(
          context, tonalProfile.secondaryRegister, progression.plan,
          harmonicStrategy,
          harmonic.plan.onsets, chord.plan.onsets, chord.plan.continuations,
          nullptr, 0);
      result.chordTonalStatus = chordTonal.status;
      result.chordTonalProjectionStatus = chordTonal.projectionStatus;
      if (!usableTonalResult(chordTonal)) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }

      SynthPattern chordPattern{};
      result.chordTonalAdaptStatus = adaptTonalPlanToSynthPattern(
          synthB, chordTonal.plan, 0, 0, chordPattern);
      if (result.chordTonalAdaptStatus != TonalPatternAdaptStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.chordFeelStatus = applyFeelToSemanticPattern(
          RhythmRole::ChordRhythm, chord.plan.onsets, resolvedFeel,
          context.feelAmount, chordRequest.generation, chordPattern);
      if (result.chordFeelStatus != FeelInterpretStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }

      const StepMask chordOccupied = static_cast<StepMask>(
          chord.plan.onsets | chord.plan.continuations);
      const StepMask admittedOnsets = static_cast<StepMask>(
          melodicPitch.plan.onsets & ~chordOccupied);
      const StepMask admittedContinuations = admittedMelodicContinuations(
          melodicPitch.plan.onsets, melodicPitch.plan.continuations,
          admittedOnsets, chordOccupied);
      int8_t admittedOffsets[kStepsPerBar]{};
      const uint8_t admittedCount = boundedMelodicOffsets(
          melodicPitch.plan, admittedOnsets, progression.plan,
          context.rootPitchClass,
          context.scaleTypeValue, tonalProfile.secondaryRegister,
          admittedOffsets);
      if (admittedCount != onsetCount(admittedOnsets)) {
        result.status = StrongRhythmMigrationStatus::InvalidContext;
        return result;
      }

      const TonalMaterializationResult melodicTonal = materializeRole(
          context, tonalProfile.secondaryRegister, progression.plan,
          harmonicStrategy,
          harmonic.plan.onsets, admittedOnsets, admittedContinuations,
          admittedOffsets, 0);
      result.melodicTonalStatus = melodicTonal.status;
      result.melodicTonalProjectionStatus = melodicTonal.projectionStatus;
      if (!usableTonalResult(melodicTonal)) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }

      SynthPattern melodicPattern{};
      result.melodicTonalAdaptStatus = adaptTonalPlanToSynthPattern(
          synthB, melodicTonal.plan, 0, 0, melodicPattern,
          melodic.plan.motif.sourceOrder, melodic.plan.motif.sourceOrderCount);
      if (result.melodicTonalAdaptStatus != TonalPatternAdaptStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::CompatibilityBindingFailed;
        return result;
      }
      result.melodicFeelStatus = applyFeelToSemanticPattern(
          RhythmRole::MelodicRhythm, admittedOnsets, resolvedFeel,
          context.feelAmount, melodicRequest.generation, melodicPattern);
      if (result.melodicFeelStatus != FeelInterpretStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }

      nextSynthB = chordPattern;
      for (uint8_t step = 0; step < kStepsPerBar; ++step) {
        const StepMask bit = stepBit(step);
        if ((chordOccupied & bit) == 0 &&
            melodicPattern.steps[step].note >= 0) {
          nextSynthB.steps[step] = melodicPattern.steps[step];
        }
      }
      result.melodicFillOnsets = admittedOnsets;
      result.chordRhythmApplied = true;
      result.melodicRhythmApplied = true;
    }
    result.tonalMaterializationApplied = true;
  }

  bool idiomApplied = false;
  bool stepChordSynths = false;
  StepMask bassApproach = 0;
  // 0.9.18 genre idioms: for the genres that have one, bass and lead come from
  // a paired template instead of the role vocabulary (drums, harmony and feel
  // above are kept).
  {
    GenreIdiom::Request idiom{};
    idiom.generativeMode = settings.generativeMode;
    idiom.recipe = settings.recipe;
    if (context.tonalMaterializationEnabled) {
      idiom.rootPitchClass = context.rootPitchClass;
      idiom.scale = context.scaleTypeValue;
    }
    idiom.level = context.level == RealizationLevel::P1Canonical ? 0 : 1;
    const auto liveliness = GroovePuterState::generationLiveliness();
    if (liveliness == GroovePuterState::GenerationLiveliness::Calm) idiom.level = 2;
    if (liveliness == GroovePuterState::GenerationLiveliness::Lively) idiom.level = 1;
    idiom.liveliness = static_cast<uint8_t>(liveliness);
    if (GenreIdiom::writesMotifSynths(idiom.generativeMode, idiom.recipe)) {
      // Liveliness selects the cells independently of passing-note eligibility.
      idiom.level = context.level == RealizationLevel::P1Canonical ? 0 : 1;
    }
    idiom.barOrdinal = context.phraseBarOrdinal == kUnspecifiedPhraseBarOrdinal
        ? GenreIdiom::kNoBarOrdinal
        : context.phraseBarOrdinal;
    idiom.phraseBars = context.ideaPhraseBars;
    // A prepared phrase execution must not depend on where its bars are
    // written (the cycle and the kept phrase rebuild bars from the recipe), so
    // its deck follows the phrase identity, never the pattern address.
    const bool phraseExecution =
        context.ideaPress == 0 &&
        context.phraseGenerationIdentity != kUnspecifiedPhraseGenerationIdentity;
    const uint32_t place = phraseExecution
        ? static_cast<uint32_t>(context.phraseGenerationIdentity)
        : static_cast<uint32_t>(context.patternAddress);
    idiom.salt = place * 131u +
                 context.generationAttemptOrdinal * 977u +
                 context.ideaPress * 0x2545F491u;
    // Successive presses walk one idea deck: steps G counts attempts on its
    // slot, Melody G / TAKE bring their own press.
    idiom.press = context.ideaPress != 0 ? context.ideaPress : context.generationAttemptOrdinal;
    idiom.deckSeed = context.ideaPress != 0 ? 0u : place;
    // Genre-lab "Corpus+": the harmony of each step and, under DRUMS: KEEP, the kick of the
    // drums this G keeps.
    GenreIdiom::StepChords stepChords{};
    if (GenreIdiom::writesStepChordSynths(idiom.generativeMode, idiom.recipe)) {
      stepChordSynths = true;
      if (buildStepChords(context, harmonicStrategy, harmonic.plan, progression.plan,
                          idiom.rootPitchClass, idiom.scale, stepChords))
        idiom.chords = &stepChords;
      if (GenreIdiom::writesMotifSynths(idiom.generativeMode, idiom.recipe) &&
          harmonicStrategy == GroovePuterHarmony::HarmonicStrategy::Graph) {
        const auto& execution = *context.phraseExecutionOverride;
        const auto& graph = *execution.harmonicSourceView->graphSource;
        const uint32_t next = static_cast<uint32_t>(execution.firstGlobalHarmonicOrdinal) +
                              harmonic.plan.eventCount;
        if (next < graph.eventCount) {
          idiom.nextRootPc = graph.events[next].state.rootPc;
          // The approach anticipates the next event and may be outside this chord.
          bassApproach = stepBit(GenreIdiom::genre_lab::motif::kApproachStep);
        }
      }
      idiom.keptKickMask = GenreIdiom::genre_lab::cells::kickMaskOf(
          context.idiomKickSource != nullptr ? *context.idiomKickSource : drums);
      idiom.kickFromKept = context.idiomKickSource != nullptr;
      if (context.idiomBassMask != nullptr) {
        idiom.hasKeptBass = true;
        idiom.keptBassMask = *context.idiomBassMask;
      }
    }
    // DnB writes its drum grammar too, but only when this G replaces drums.
    idiomApplied = GenreIdiom::apply(idiom, nextSynthA, nextSynthB, nullptr,
                                     replaceDrums ? &nextDrums : nullptr);
    if (idiomApplied && replaceDrums &&
        settings.generativeMode ==
            static_cast<uint8_t>(GenerativeMode::DrumAndBass)) {
      // DnB writes its own drum topology after the initial materialization;
      // run the shared FEEL interpreter over those final hits so that write
      // does not erase their timing offsets.
      const PatternMaterializerBinding binding =
          standardDrumPatternBinding(deferredSynthRoles());
      result.feelStatus = applyFeelToMaterializedDrums(
          binding, resolvedFeel, context.feelAmount, materializationGeneration,
          nextDrums);
      if (result.feelStatus != FeelPatternApplyStatus::Ok) {
        result.status = StrongRhythmMigrationStatus::FeelApplyFailed;
        return result;
      }
    }
    // CALL/RESPONSE phase 8: which template and level wrote this bar, so the
    // partner can read the chord of a step from the template's stabs.
    if (idiomApplied) {
      result.idiomTemplate = GenreIdiom::packIdiomTemplate(
          GenreIdiom::idiomVariantIndex(GenreIdiom::variantForRequest(idiom)), idiom.level);
    }
  }

  if (replaceDrums) {
    const bool unchanged =
        sameDrumMaterial(nextDrums, drums) &&
        sameSynthMaterial(nextSynthA, synthA) &&
        sameSynthMaterial(nextSynthB, synthB);
    if (unchanged) {
      applyFullMaterialRerollArticulation(
          context.generationAttemptOrdinal, nextDrums);
    }
  } else {
    if (sameSynthMaterial(nextSynthA, synthA)) {
      applySynthRerollArticulation(
          context.generationAttemptOrdinal, nextSynthA);
    }
    if (sameSynthMaterial(nextSynthB, synthB)) {
      applySynthRerollArticulation(
          context.generationAttemptOrdinal, nextSynthB);
    }
  }
  // The idiom wrote Synth A after the role plan was exported: the origin
  // evidence (bass rhythm plan + pitch-class witness, read by DEVELOP's P0
  // preservation) must describe the bass that was actually committed.
  if (idiomApplied && harmonicStrategy ==
          GroovePuterHarmony::HarmonicStrategy::Graph) {
    const StrongRhythmPhraseExecutionOverride* execution =
        context.phraseExecutionOverride;
    if (execution == nullptr || execution->harmonicRhythm == nullptr ||
        execution->harmonicSourceView == nullptr ||
        execution->harmonicSourceView->graphSource == nullptr ||
        projectPatternToGraphHarmony(
            nextSynthA, *execution->harmonicRhythm,
            *execution->harmonicSourceView->graphSource,
            execution->firstGlobalHarmonicOrdinal,
            GroovePuterHarmony::HarmonicRole::Bass, 0, bassApproach) !=
            GroovePuterHarmony::HarmonyStatus::Ready ||
        projectPatternToGraphHarmony(
            nextSynthB, *execution->harmonicRhythm,
            *execution->harmonicSourceView->graphSource,
            execution->firstGlobalHarmonicOrdinal,
            GroovePuterHarmony::HarmonicRole::Lead) !=
            GroovePuterHarmony::HarmonyStatus::Ready) {
      result.status = StrongRhythmMigrationStatus::GraphHarmonyProjectionFailed;
      return result;
    }
  }
  if (idiomApplied) rebuildBassEvidenceFromPattern(nextSynthA, result);
  result.harmonicAuthority = harmonicStrategy ==
          GroovePuterHarmony::HarmonicStrategy::Graph
      ? GroovePuterHarmony::HarmonicAuthority::Graph
      : idiomApplied && !stepChordSynths
      ? GroovePuterHarmony::HarmonicAuthority::Idiom
      : result.tonalMaterializationApplied
          ? GroovePuterHarmony::HarmonicAuthority::Generic
          : GroovePuterHarmony::HarmonicAuthority::Unknown;
  // Publish only after every graph/idiom check. A late projection failure
  // must leave drums and both synth destinations as one unchanged transaction.
  if (replaceDrums) drums = nextDrums;
  synthA = nextSynthA;
  synthB = nextSynthB;
  return result;
}

}  // namespace

StrongRhythmMigrationResult migrateStrongRhythmMaterial(
    const GenreSettings& settings,
    const StrongRhythmMigrationContext& context,
    DrumPatternSet& drums,
    SynthPattern& synthA,
    SynthPattern& synthB) {
  return migrateStrongRhythmMaterial(
      settings, context, drums, synthA, synthB, true);
}

StrongRhythmMigrationResult migrateStrongRhythmSynths(
    const GenreSettings& settings,
    const StrongRhythmMigrationContext& context,
    DrumPatternSet& drums,
    SynthPattern& synthA,
    SynthPattern& synthB) {
  return migrateStrongRhythmMaterial(
      settings, context, drums, synthA, synthB, false);
}

StrongRhythmMigrationResult migrateStrongRhythmFrozenMaterial(
    const GenreSettings& settings,
    const StrongRhythmFrozenSelection& selection,
    const StrongRhythmMigrationContext& context,
    DrumPatternSet& drums,
    SynthPattern& synthA,
    SynthPattern& synthB) {
  StrongRhythmMigrationContext frozenContext = context;
  frozenContext.frozenSelection = &selection;
  frozenContext.phraseGenerationIdentity = selection.phraseGenerationIdentity;
  return migrateStrongRhythmMaterial(
      settings, frozenContext, drums, synthA, synthB, true);
}

}  // namespace GroovePuterRhythm
