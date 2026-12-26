#include "phrase_execution.h"
#include "../../dsp/mini_drumvoices.h"

#include "../composition/phrase_evolution_admission.h"
#include "../idiom/genre_idiom.h"
#include "../rhythm/bar_evolution.h"
#include "../rhythm/reference_phrase_vocabulary.h"

#include "../rhythm/reference_vocabulary.h"

namespace GroovePuterRhythm {
namespace {

bool usableProgressionSourceStatus(ChordProgressionStatus status) {
  return status == ChordProgressionStatus::Ok ||
         status == ChordProgressionStatus::ValidButStatic;
}

StrongRhythmMigrationContext makeExecutionContext(
    const PreparedPhraseExecution& prepared,
    uint8_t phraseBarOrdinal,
    int16_t physicalPatternAddress,
    uint32_t rerollOrdinal = 0) {
  StrongRhythmMigrationContext context{};
  context.patternAddress = physicalPatternAddress;
  context.level = prepared.materialization.level;
  context.generationAttemptOrdinal =
      prepared.materialization.generationAttemptOrdinal;
  context.rerollOrdinal = rerollOrdinal;
  context.phraseBarOrdinal = phraseBarOrdinal;
  context.evolutionOrdinal =
      phraseTemporalCoordinatesForBar(phraseBarOrdinal).evolutionOrdinal;
  context.phraseGenerationIdentity = prepared.phraseGenerationIdentity;
  context.frozenSelection = &prepared.selection;
  context.feelProfile = prepared.materialization.feelProfile;
  context.feelAmount = prepared.materialization.feelAmount;
  context.tonalMaterializationEnabled =
      prepared.materialization.tonalMaterializationEnabled;
  context.rootPitchClass = prepared.materialization.rootPitchClass;
  context.scaleTypeValue = prepared.materialization.scaleTypeValue;
  // House and motif recipes distinguish a two-bar answer from a longer phrase.
  if (prepared.settings.generativeMode == static_cast<uint8_t>(GenerativeMode::House) ||
      GenreIdiom::writesMotifSynths(prepared.settings.generativeMode, prepared.settings.recipe))
    context.ideaPhraseBars = prepared.length.effectivePhraseBars;
  return context;
}

void resetSemanticProbeScratch(PhraseExecutionScratch& scratch) {
  scratch = PhraseExecutionScratch{};

  // The legacy semantic projector requires a real pitch source. Preparation
  // therefore supplies a deterministic local source instead of weakening the
  // production contract or inventing a test-only bypass. The resulting physical
  // material is discarded after each bar.
  for (uint8_t step = 0; step < SynthPattern::kSteps; ++step) {
    SynthStep& a = scratch.synthA.steps[step];
    SynthStep& b = scratch.synthB.steps[step];
    a.note = static_cast<int8_t>(36 + (step % 12u));
    b.note = static_cast<int8_t>(60 + (step % 12u));
    a.velocity = 100;
    b.velocity = 100;
    a.probability = 100;
    b.probability = 100;
  }
}

// GF2-I3: a declared law only takes effect where the archetype is admitted to
// phrase evolution and the trajectory it maps to is eligible at this level.
// Anything else leaves the phrase on its established per-bar realization.
TrajectoryId admittedPhraseTrajectory(const GenreSettings& genre,
                                      RhythmArchetypeId archetypeId,
                                      PhraseEvolutionLawId law,
                                      RealizationLevel level,
                                      uint8_t phraseBars) {
  if (phraseBars <= 1) return kNoTrajectoryId;
  const TrajectoryId requested = phraseTrajectoryForLaw(law, level);
  if (requested == kNoTrajectoryId) return kNoTrajectoryId;

  const ReferenceVocabulary::Definition* definition =
      ReferenceVocabulary::definitionForId(archetypeId);
  if (definition == nullptr ||
      !phraseEvolutionAdmitted(genre, definition->key)) {
    return kNoTrajectoryId;
  }

  const RhythmCatalogView& catalog =
      ReferenceVocabulary::phraseEvolutionCatalog();
  const RealizationLevelMask levelBit = realizationLevelBit(level);
  for (uint16_t index = 0; index < catalog.archetypeCount; ++index) {
    const RhythmArchetype& archetype = catalog.archetypes[index];
    if (archetype.id != archetypeId) continue;
    for (uint8_t ref = 0; ref < archetype.trajectoryCount; ++ref) {
      if (archetype.trajectories[ref].id != requested) continue;
      return (archetype.trajectories[ref].allowedLevels & levelBit) != 0
          ? requested
          : kNoTrajectoryId;
    }
    return kNoTrajectoryId;
  }
  return kNoTrajectoryId;
}

// Retain the exact one-bar anchor masks validated for this rhythm. Only the
// final House writers interpret the section's functions, so a break cannot
// silently lose its shape when Club Groove replaces the generic kit.
PhraseLawApplyStatus prepareAnchoredCycle(PreparedPhraseExecution& execution,
                                      PhraseEvolutionLawId law) {
  if (execution.length.effectivePhraseBars != 4 ||
      execution.materialization.level != RealizationLevel::P3Transformation ||
      (law != PhraseEvolutionLawId::DevelopReturn && law != PhraseEvolutionLawId::SparseDrift))
    return PhraseLawApplyStatus::NotAdmitted;
  const auto id = phraseTrajectoryForLaw(law, execution.materialization.level);
  const auto& catalog = ReferenceVocabulary::phraseEvolutionCatalog();
  for (uint8_t i = 0; i < catalog.trajectoryCount; ++i) {
    const auto& trajectory = catalog.trajectories[i];
    if (trajectory.id != id || trajectory.barCount != 4) continue;
    RhythmRealizationRequest request{};
    request.catalog = &ReferenceVocabulary::catalog();
    request.archetypeId = execution.selection.composition.rhythmArchetypeId;
    request.phraseBars = 1;
    request.level = execution.materialization.level;
    request.generation = execution.selection.realizationGeneration;
    request.structuralDensityTarget = execution.selection.structuralDensityTarget;
    const auto base = realizeRhythmPhrase(request);
    if (base.status != RealizationStatus::Ok && base.status != RealizationStatus::ValidButSparse)
      return PhraseLawApplyStatus::NoEligibleTrajectory;
    execution.phrasePlan = base.plan;
    execution.phrasePlan.barCount = trajectory.barCount;
    execution.phrasePlan.trajectoryId = id;
    for (uint8_t bar = 0; bar < trajectory.barCount; ++bar) {
      execution.phrasePlan.bars[bar] = base.plan.bars[0];
      execution.phrasePlan.bars[bar].function = trajectory.bars[bar];
    }
    execution.phraseTrajectory = id;
    execution.selection.composition.phraseLaw = law;
    return PhraseLawApplyStatus::Applied;
  }
  return PhraseLawApplyStatus::NoEligibleTrajectory;
}

void shapeAnchoredCycleDrums(BarFunction function, DrumPatternSet& drums) {
  // Leave the quarter pulse and backbeat intact. The break clears the upper
  // voices, with one quiet pickup before the return.
  if (function == BarFunction::Break) {
    for (int voice = 0; voice < DrumPatternSet::kVoices; ++voice) {
      if (voice == KICK || voice == SNARE || voice == CLAP) continue;
      for (auto& step : drums.voices[voice].steps) step = DrumStep{};
    }
  } else if (function != BarFunction::Build && function != BarFunction::Turnaround) {
    return;
  }
  const int pickup = function == BarFunction::Build ? 11 : 15;
  drums.voices[OPEN_HAT].steps[pickup] = DrumStep{};
  auto& hit = drums.voices[CLOSED_HAT].steps[pickup];
  hit = DrumStep{};
  hit.hit = 1;
  hit.velocity = function == BarFunction::Break ? 68 : 84;
  hit.probability = 100;
}

StrongRhythmMigrationResult invalidMaterializationResult() {
  StrongRhythmMigrationResult result{};
  result.status = StrongRhythmMigrationStatus::InvalidContext;
  return result;
}

}  // namespace

PhraseExecutionStatus preparePhraseExecution(
    const GenreSettings& settings,
    const PhraseExecutionMaterializationSettings& materialization,
    uint16_t phraseGenerationIdentity,
    uint8_t requestedPhraseBars,
    PhraseExecutionScratch& scratch,
    PreparedPhraseExecution& destination,
    const GroovePuterHarmony::PreparedGraphHarmony* graphSource) {
  destination = PreparedPhraseExecution{};
  destination.settings = settings;
  destination.materialization = materialization;
  destination.phraseGenerationIdentity = phraseGenerationIdentity;

  if (settings.harmonicStrategy > 1 ||
      (settings.harmonicStrategy == 1 && graphSource == nullptr) ||
      (settings.harmonicStrategy == 0 && graphSource != nullptr)) {
    destination.status = settings.harmonicStrategy == 1
        ? PhraseExecutionStatus::GraphSourceFailure
        : PhraseExecutionStatus::InvalidContext;
    return destination.status;
  }

  StrongRhythmMigrationContext selectionContext{};
  selectionContext.patternAddress = 0;
  selectionContext.level = materialization.level;
  selectionContext.generationAttemptOrdinal =
      materialization.generationAttemptOrdinal;
  selectionContext.feelProfile = materialization.feelProfile;
  selectionContext.feelAmount = materialization.feelAmount;
  selectionContext.tonalMaterializationEnabled =
      materialization.tonalMaterializationEnabled;
  selectionContext.rootPitchClass = materialization.rootPitchClass;
  selectionContext.scaleTypeValue = materialization.scaleTypeValue;

  const StrongRhythmMigrationResult selectionResult =
      resolveStrongRhythmFrozenSelectionForPhraseBars(
          settings, selectionContext, phraseGenerationIdentity,
          requestedPhraseBars, destination.length, destination.selection);
  if (destination.length.status != PhraseLengthRequestStatus::Accepted) {
    destination.status = PhraseExecutionStatus::Rejected;
    return destination.status;
  }
  if (selectionResult.status != StrongRhythmMigrationStatus::Applied ||
      !destination.selection.resolved ||
      destination.length.effectivePhraseBars != requestedPhraseBars) {
    destination.status = PhraseExecutionStatus::InvalidContext;
    return destination.status;
  }

  const ReferenceVocabulary::Definition* definition =
      ReferenceVocabulary::definitionForId(
          destination.selection.composition.rhythmArchetypeId);
  if (definition == nullptr) {
    destination.status = PhraseExecutionStatus::InvalidContext;
    return destination.status;
  }

  // G4-I3: Phrase is the first causal owner of multi-bar development. A
  // selected non-Loop label is truthful only when this exact archetype, level
  // and length admit the trajectory it names. Otherwise retain the selected
  // Phrase length but normalize the semantic law to the neutral Loop instead
  // of advertising development that cannot causally reach production.
  const PhraseEvolutionLawId selectedPhraseLaw =
      destination.selection.composition.phraseLaw;
  destination.phraseTrajectory = admittedPhraseTrajectory(
      settings, destination.selection.composition.rhythmArchetypeId,
      selectedPhraseLaw, materialization.level,
      destination.length.effectivePhraseBars);
  if (selectedPhraseLaw != PhraseEvolutionLawId::Loop &&
      destination.phraseTrajectory == kNoTrajectoryId) {
    destination.selection.composition.phraseLaw = PhraseEvolutionLawId::Loop;
  }

  if (destination.phraseTrajectory != kNoTrajectoryId) {
    BarEvolutionRequest evolution{};
    evolution.catalog = &ReferenceVocabulary::phraseEvolutionCatalog();
    evolution.archetypeId = definition->archetypeId;
    evolution.phraseBars = destination.length.effectivePhraseBars > kMaxPhraseBars
        ? kMaxPhraseBars
        : destination.length.effectivePhraseBars;
    evolution.level = materialization.level;
    evolution.generation = destination.selection.realizationGeneration;
    // GF2-I4: this value was projected exactly once when the frozen selection
    // was prepared. Phrase-law changes bar function only; it never re-arbitrates
    // the profile activity intent per bar.
    evolution.structuralDensityTarget =
        destination.selection.structuralDensityTarget;
    evolution.requestedTrajectoryId = destination.phraseTrajectory;

    const BarEvolutionResult evolved = evolveRhythmPhrase(evolution);
    if (evolved.status != BarEvolutionStatus::Ok || evolved.plan.barCount == 0) {
      // A programme that still cannot be realized must not leave a false
      // non-Loop semantic label behind. Preserve Phrase and fall back to Loop.
      destination.phraseTrajectory = kNoTrajectoryId;
      destination.selection.composition.phraseLaw = PhraseEvolutionLawId::Loop;
    } else {
      destination.phrasePlan = evolved.plan;
    }
  }

  ChordProgressionSourceRequest sourceRequest{};
  sourceRequest.requestedId = destination.selection.composition.progression;
  sourceRequest.family = definition->family;
  sourceRequest.generation = destination.selection.realizationGeneration;
  sourceRequest.phraseBars = destination.length.effectivePhraseBars;
  const ChordProgressionSourceResult source =
      realizeChordProgressionSource(sourceRequest);
  if (!usableProgressionSourceStatus(source.status) ||
      source.source.id != destination.selection.composition.progression ||
      source.source.period == 0) {
    destination.status = PhraseExecutionStatus::ProgressionSourceFailure;
    return destination.status;
  }
  destination.progressionSource = source.source;

  destination.harmonicClock = projectPhraseHarmonicClock(
      destination.length.effectivePhraseBars,
      destination.selection.composition.progression);
  if (destination.harmonicClock.status !=
          PhraseHarmonicClockProjectionStatus::Ok ||
      destination.harmonicClock.harmonicRhythmRealizationCount !=
          destination.length.effectivePhraseBars) {
    destination.status = PhraseExecutionStatus::HarmonicProjectionFailure;
    return destination.status;
  }

  MelodicMotifStatus melodicStatus[kMaxSemanticPhraseBars]{};
  MelodicCrossBarLifetime melodicLifetime[kMaxSemanticPhraseBars]{};

  for (uint8_t bar = 0; bar < destination.length.effectivePhraseBars; ++bar) {
    resetSemanticProbeScratch(scratch);

    StrongRhythmMigrationContext barContext =
        makeExecutionContext(destination, bar, 0);
    StrongRhythmPhraseExecutionOverride execution{};
    execution.harmonicRhythm =
        &destination.harmonicClock.bars[bar].harmonicRhythm;
    const GroovePuterHarmony::HarmonicSourceView harmonicSource =
        settings.harmonicStrategy == 1
            ? GroovePuterHarmony::HarmonicSourceView{
                  GroovePuterHarmony::HarmonicStrategy::Graph, nullptr,
                  graphSource}
            : GroovePuterHarmony::HarmonicSourceView{
                  GroovePuterHarmony::HarmonicStrategy::Legacy,
                  &destination.progressionSource, nullptr};
    execution.harmonicSourceView = &harmonicSource;
    execution.firstGlobalHarmonicOrdinal =
        destination.harmonicClock.bars[bar].eventRange.firstOrdinal;
    if (destination.phraseTrajectory != kNoTrajectoryId) {
      execution.barPlan = &destination.phrasePlan.bars[
          bar % destination.phrasePlan.barCount];
    }
    barContext.phraseExecutionOverride = &execution;

    const StrongRhythmMigrationResult realized =
        migrateStrongRhythmFrozenMaterial(
            settings, destination.selection, barContext,
            scratch.drums, scratch.synthA, scratch.synthB);
    if (realized.status != StrongRhythmMigrationStatus::Applied) {
      resetSemanticProbeScratch(scratch);
      destination.status = PhraseExecutionStatus::SemanticProbeFailure;
      return destination.status;
    }
    melodicStatus[bar] = realized.melodicMotifStatus;
    // P1R deliberately has no non-trivial cross-bar lifetime producer yet.
    // The fixed-capacity carrier remains present and all-false.
    melodicLifetime[bar] = MelodicCrossBarLifetime{};
  }

  resetSemanticProbeScratch(scratch);
  destination.semantic = makePhraseSemanticResult(
      phraseGenerationIdentity, destination.length,
      destination.harmonicClock.timeline, melodicStatus, melodicLifetime);
  if (destination.semantic.status != PhraseSemanticContractStatus::Ready) {
    destination.status = PhraseExecutionStatus::SemanticContractFailure;
    return destination.status;
  }

  destination.status = PhraseExecutionStatus::Ready;
  return destination.status;
}

PhraseLawApplyStatus applyPhraseLawToExecution(PreparedPhraseExecution& execution,
                                               PhraseEvolutionLawId law) {
  if (execution.status != PhraseExecutionStatus::Ready) {
    return PhraseLawApplyStatus::InvalidContext;
  }
  const ReferenceVocabulary::Definition* definition =
      ReferenceVocabulary::definitionForId(
          execution.selection.composition.rhythmArchetypeId);
  if (definition == nullptr) return PhraseLawApplyStatus::InvalidContext;

  execution.phraseTrajectory = kNoTrajectoryId;
  execution.phrasePlan = RhythmPhrasePlan{};
  execution.selection.composition.phraseLaw = PhraseEvolutionLawId::Loop;
  if (law == PhraseEvolutionLawId::Loop) return PhraseLawApplyStatus::Applied;

  if (anchoredCycleAdmitted(execution.settings, definition->key))
    return prepareAnchoredCycle(execution, law);

  const uint8_t bars = execution.length.effectivePhraseBars;
  const TrajectoryId requested = admittedPhraseTrajectory(
      execution.settings, execution.selection.composition.rhythmArchetypeId,
      law, execution.materialization.level, bars);
  if (requested == kNoTrajectoryId) return PhraseLawApplyStatus::NotAdmitted;

  BarEvolutionRequest evolution{};
  evolution.catalog = &ReferenceVocabulary::phraseEvolutionCatalog();
  evolution.archetypeId = definition->archetypeId;
  evolution.phraseBars = bars > kMaxPhraseBars ? kMaxPhraseBars : bars;
  evolution.level = execution.materialization.level;
  evolution.generation = execution.selection.realizationGeneration;
  evolution.structuralDensityTarget = execution.selection.structuralDensityTarget;
  evolution.requestedTrajectoryId = requested;
  const BarEvolutionResult evolved = evolveRhythmPhrase(evolution);
  if (evolved.status != BarEvolutionStatus::Ok || evolved.plan.barCount == 0) {
    return PhraseLawApplyStatus::NoEligibleTrajectory;
  }
  execution.phraseTrajectory = requested;
  execution.phrasePlan = evolved.plan;
  execution.selection.composition.phraseLaw = law;
  return PhraseLawApplyStatus::Applied;
}

StrongRhythmMigrationResult materializePreparedPhraseBar(
    const PreparedPhraseExecution& prepared,
    uint8_t phraseBarOrdinal,
    int16_t physicalPatternAddress,
    DrumPatternSet& drums,
    SynthPattern& synthA,
    SynthPattern& synthB,
    const GroovePuterHarmony::PreparedGraphHarmony* graphSource,
    uint32_t rerollOrdinal,
    const DrumPatternSet* idiomKickSource,
    const uint16_t* idiomBassMask, uint8_t livelyOverride,
    DraftVariation draftVariation) {
  if (prepared.status != PhraseExecutionStatus::Ready ||
      prepared.semantic.status != PhraseSemanticContractStatus::Ready ||
      !prepared.selection.resolved ||
      phraseBarOrdinal >= prepared.length.effectivePhraseBars ||
      physicalPatternAddress < 0 ||
      physicalPatternAddress >= kMaxGlobalPatterns ||
      (prepared.settings.harmonicStrategy == 1 && graphSource == nullptr) ||
      (prepared.settings.harmonicStrategy == 0 && graphSource != nullptr) ||
      prepared.settings.harmonicStrategy > 1) {
    return invalidMaterializationResult();
  }

  StrongRhythmMigrationContext context =
      makeExecutionContext(prepared, phraseBarOrdinal, physicalPatternAddress,
                           rerollOrdinal);
  // Drum realization consumes the frozen selection directly. Give rerolls a
  // separate realization seed there as well; ordinal zero remains byte-for-byte
  // the original frozen selection.
  StrongRhythmFrozenSelection rerolledSelection{};
  if (rerollOrdinal != 0) {
    rerolledSelection = prepared.selection;
    rerolledSelection.realizationGeneration.projectSeed = GenreIdiom::mix(
        rerolledSelection.realizationGeneration.projectSeed ^
        (rerollOrdinal * 0x9E3779B9u));
    if (draftVariation != DraftVariation::None) {
      context.draftVariation = draftVariation;
      context.livelyOverride = livelyOverride;
      auto generation = prepared.selection.selectionGeneration;
      generation.projectSeed ^= GenreIdiom::mix(rerollOrdinal + 131u * phraseBarOrdinal);
      auto settings = prepared.settings;
      auto& composition = rerolledSelection.composition;
      // Walk the compatible archetypes in stable ID order. A manual rhythm
      // stays pinned, with only its own realizations available.
      if (composition.rhythmSelectionMode == RhythmSelectionMode::Auto) {
        const int count = compatibleRhythmCount(settings);
        if (!count) return invalidMaterializationResult();
        settings.rhythmArchetypeId = compatibleRhythmId(settings,
            (rerollOrdinal + phraseBarOrdinal) % count);
        settings.rhythmSelectionMode = static_cast<uint8_t>(RhythmSelectionMode::Manual);
      }
      const auto draw = resolveGenerationComposition(settings, generation, livelyOverride);
      if (draw.status != GenerationCompositionStatus::Ok) return invalidMaterializationResult();
      composition.rhythmArchetypeId = draw.rhythmArchetypeId;
      composition.bassRhythm = draw.bassRhythm;
      composition.chordRhythm = draw.chordRhythm;
      composition.melodicRhythm = draw.melodicRhythm;
      composition.motifShape = draw.motifShape;
    } else if (livelyOverride) {
      const auto shaped = resolveGenerationComposition(
          prepared.settings, prepared.selection.selectionGeneration, livelyOverride);
      if (shaped.status != GenerationCompositionStatus::Ok) return invalidMaterializationResult();
      auto& composition = rerolledSelection.composition;
      composition.chordRhythm = shaped.chordRhythm;
      composition.melodicRhythm = shaped.melodicRhythm;
      composition.motifShape = shaped.motifShape;
      context.livelyOverride = livelyOverride;
    }
    context.frozenSelection = &rerolledSelection;
  }
  context.idiomKickSource = idiomKickSource;
  context.idiomBassMask = idiomBassMask;
  // These replies use the actual retained bass in a four-bar TAKE. Keep
  // other phrase lengths on the existing ordinal-based role assignment.
  const auto mode = static_cast<GenerativeMode>(prepared.settings.generativeMode);
  const auto recipe = prepared.settings.recipe;
  if (idiomBassMask && rerollOrdinal && prepared.length.effectivePhraseBars == 4 &&
      ((mode == GenerativeMode::Techno && (recipe == kBaseRecipeId || recipe == kTechnoCorpusRecipeId)) ||
       (mode == GenerativeMode::UkGarage && (recipe == kBaseRecipeId || recipe == kUkGarageCorpusRecipeId))))
    context.ideaPhraseBars = 4;
  StrongRhythmPhraseExecutionOverride execution{};
  execution.harmonicRhythm =
      &prepared.harmonicClock.bars[phraseBarOrdinal].harmonicRhythm;
  const GroovePuterHarmony::HarmonicSourceView harmonicSource =
      prepared.settings.harmonicStrategy == 1
          ? GroovePuterHarmony::HarmonicSourceView{
                GroovePuterHarmony::HarmonicStrategy::Graph, nullptr,
                graphSource}
          : GroovePuterHarmony::HarmonicSourceView{
                GroovePuterHarmony::HarmonicStrategy::Legacy,
                &prepared.progressionSource, nullptr};
  execution.harmonicSourceView = &harmonicSource;
  execution.firstGlobalHarmonicOrdinal =
      prepared.harmonicClock.bars[phraseBarOrdinal].eventRange.firstOrdinal;
  if (prepared.phraseTrajectory != kNoTrajectoryId) {
    execution.barPlan = &prepared.phrasePlan.bars[
        phraseBarOrdinal % prepared.phrasePlan.barCount];
  }
  context.phraseExecutionOverride = &execution;

  const auto result = migrateStrongRhythmFrozenMaterial(
      prepared.settings, *context.frozenSelection, context, drums, synthA, synthB);
  if (result.status == StrongRhythmMigrationStatus::Applied &&
      prepared.settings.generativeMode == static_cast<uint8_t>(GenerativeMode::House) &&
      execution.barPlan != nullptr)
    shapeAnchoredCycleDrums(execution.barPlan->function, drums);
  return result;
}

}  // namespace GroovePuterRhythm
