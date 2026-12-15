#include "generation_profile.h"

#include <cstddef>

#include "../../../scenes.h"
#include "../../dsp/genre_manager.h"
#include "../../state/generation_shape_state.h"

namespace GroovePuterRhythm {
namespace {

constexpr uint8_t kMaxWeightedCandidates = 16;

constexpr WeightedIdentityCandidate weighted(uint8_t id, uint8_t weight) {
  return WeightedIdentityCandidate{id, weight};
}

template <typename Id>
constexpr WeightedIdentityCandidate weighted(Id id, uint8_t weight) {
  return weighted(static_cast<uint8_t>(id), weight);
}

constexpr uint8_t phraseIdentity(PhraseEvolutionLawId law, uint8_t bars) {
  return static_cast<uint8_t>((static_cast<uint8_t>(law) << 4u) | bars);
}

constexpr WeightedIdentityCandidate phrase(PhraseEvolutionLawId law,
                                             uint8_t bars,
                                             uint8_t weight) {
  return weighted(phraseIdentity(law, bars), weight);
}

template <size_t N>
constexpr WeightedIdentityView view(
    const WeightedIdentityCandidate (&candidates)[N]) {
  return {candidates, static_cast<uint8_t>(N)};
}

constexpr WeightedIdentityCandidate kFeelStraightDrive[] = {
    weighted(FeelProfileId::Straight, 120),
    weighted(FeelProfileId::PushPullControlled, 45),
};
constexpr WeightedIdentityCandidate kFeelSwingDrive[] = {
    weighted(FeelProfileId::Straight, 45),
    weighted(FeelProfileId::SwingCompatible, 110),
    weighted(FeelProfileId::PushPullControlled, 70),
};
constexpr WeightedIdentityCandidate kFeelSlowPocket[] = {
    weighted(FeelProfileId::Straight, 25),
    weighted(FeelProfileId::LaidBack, 120),
    weighted(FeelProfileId::PushPullControlled, 65),
};
constexpr WeightedIdentityCandidate kFeelDubPocket[] = {
    weighted(FeelProfileId::SwingCompatible, 60),
    weighted(FeelProfileId::LaidBack, 120),
    weighted(FeelProfileId::PushPullControlled, 40),
};
constexpr WeightedIdentityCandidate kFeelLoFiPocket[] = {
    weighted(FeelProfileId::Straight, 20),
    weighted(FeelProfileId::SwingCompatible, 90),
    weighted(FeelProfileId::LaidBack, 150),
    weighted(FeelProfileId::PushPullControlled, 120),
};
constexpr WeightedIdentityCandidate kFeelDrunkenPocket[] = {
    weighted(FeelProfileId::SwingCompatible, 120),
    weighted(FeelProfileId::LaidBack, 125),
    weighted(FeelProfileId::PushPullControlled, 150),
};
constexpr WeightedIdentityCandidate kFeelLoFiHouse[] = {
    weighted(FeelProfileId::Straight, 55),
    weighted(FeelProfileId::SwingCompatible, 110),
    weighted(FeelProfileId::LaidBack, 80),
    weighted(FeelProfileId::PushPullControlled, 90),
};

// 0.9.18 audition: an explicit connected cell lets Acid articulation express
// slides without changing the timing owner or forcing slides across silence.
constexpr WeightedIdentityCandidate kBassAcid[] = {
    weighted(BassRhythmId::ConnectedHook, 100),
};
constexpr WeightedIdentityCandidate kBassDrive[] = {
    weighted(BassRhythmId::KickLock, 70),
    weighted(BassRhythmId::OffbeatPush, 90),
    weighted(BassRhythmId::RollingDrive, 110),
    weighted(BassRhythmId::SyncopatedHook, 75),
};
constexpr WeightedIdentityCandidate kBassMachine[] = {
    weighted(BassRhythmId::KickAnswer, 90),
    weighted(BassRhythmId::GapFill, 90),
    weighted(BassRhythmId::OffbeatPush, 70),
    weighted(BassRhythmId::SyncopatedHook, 120),
};
// G4-I1: DnB's rhythm candidates are all Breakbeat. Keep its editorial
// weights inside the same semantic vocabulary already owned by bass_rhythm.cpp
// rather than sending FourFloor-only identities through an explicit request.
constexpr WeightedIdentityCandidate kBassBreakbeat[] = {
    weighted(BassRhythmId::KickAnswer, 100),
    weighted(BassRhythmId::GapFill, 100),
    weighted(BassRhythmId::HalfTimePocket, 100),
    weighted(BassRhythmId::SyncopatedHook, 100),
};
constexpr WeightedIdentityCandidate kBassSlow[] = {
    weighted(BassRhythmId::KickAnswer, 75),
    weighted(BassRhythmId::GapFill, 45),
    weighted(BassRhythmId::SparseAnchor, 120),
    weighted(BassRhythmId::HalfTimePocket, 100),
    weighted(BassRhythmId::SustainAndDrop, 80),
};
constexpr WeightedIdentityCandidate kBassDub[] = {
    weighted(BassRhythmId::KickAnswer, 85),
    weighted(BassRhythmId::GapFill, 75),
    weighted(BassRhythmId::SparseAnchor, 120),
    weighted(BassRhythmId::SustainAndDrop, 100),
};
constexpr WeightedIdentityCandidate kBassChip[] = {
    weighted(BassRhythmId::RootPulse, 100),
    weighted(BassRhythmId::RollingDrive, 95),
    weighted(BassRhythmId::SyncopatedHook, 110),
};
// 0.9.18 prototype: the Lo-Fi reference bass plays the root on beat 1 and the
// fifth/octave on beat 3 in every bar. SparseAnchor (one note per two bars)
// was the most likely choice.
constexpr WeightedIdentityCandidate kBassLoFi[] = {
    weighted(BassRhythmId::RootPulse, 180),
    weighted(BassRhythmId::SustainAndDrop, 100),
    weighted(BassRhythmId::HalfTimePocket, 60),
    weighted(BassRhythmId::KickAnswer, 30),
    weighted(BassRhythmId::SparseAnchor, 30),
};
constexpr WeightedIdentityCandidate kBassBoomBap[] = {
    weighted(BassRhythmId::KickAnswer, 110),
    weighted(BassRhythmId::GapFill, 70),
    weighted(BassRhythmId::SparseAnchor, 100),
    weighted(BassRhythmId::HalfTimePocket, 120),
    weighted(BassRhythmId::SyncopatedHook, 70),
};

constexpr WeightedIdentityCandidate kChordDrive[] = {
    weighted(ChordRhythmId::HalfBarChange, 75),
    weighted(ChordRhythmId::OffbeatStab, 110),
    weighted(ChordRhythmId::AnticipatedChange, 85),
    weighted(ChordRhythmId::SyncopatedComp, 70),
};
constexpr WeightedIdentityCandidate kChordBroken[] = {
    weighted(ChordRhythmId::HeldPad, 55),
    weighted(ChordRhythmId::BackbeatStab, 80),
    weighted(ChordRhythmId::AnticipatedChange, 100),
    weighted(ChordRhythmId::SparseChordReply, 90),
};
constexpr WeightedIdentityCandidate kChordSlow[] = {
    weighted(ChordRhythmId::HeldPad, 110),
    weighted(ChordRhythmId::WholeBarHold, 100),
    weighted(ChordRhythmId::BackbeatStab, 35),
    weighted(ChordRhythmId::SparseChordReply, 120),
};
constexpr WeightedIdentityCandidate kChordDub[] = {
    weighted(ChordRhythmId::WholeBarHold, 55),
    weighted(ChordRhythmId::OffbeatStab, 85),
    weighted(ChordRhythmId::SparseChordReply, 95),
    weighted(ChordRhythmId::DubChordSpace, 120),
};
constexpr WeightedIdentityCandidate kChordLoFi[] = {
    weighted(ChordRhythmId::HeldPad, 125),
    weighted(ChordRhythmId::WholeBarHold, 150),
    weighted(ChordRhythmId::SparseChordReply, 115),
    weighted(ChordRhythmId::BackbeatStab, 55),
};
constexpr WeightedIdentityCandidate kChordLoFiHouse[] = {
    weighted(ChordRhythmId::HeldPad, 70),
    weighted(ChordRhythmId::WholeBarHold, 80),
    weighted(ChordRhythmId::OffbeatStab, 120),
    weighted(ChordRhythmId::SparseChordReply, 90),
};

// Stage 15 harmony choices are editorial data. The progression module remains
// genre-agnostic and consumes only the selected identity plus event count.
constexpr WeightedIdentityCandidate kProgressionStatic[] = {
    weighted(ProgressionId::StaticModal, 190),
    weighted(ProgressionId::PedalDrone, 35),
};
constexpr WeightedIdentityCandidate kProgressionPop[] = {
    weighted(ProgressionId::PopCycle, 150),
    weighted(ProgressionId::StaticModal, 50),
    weighted(ProgressionId::BorrowedLift, 45),
};
constexpr WeightedIdentityCandidate kProgressionDark[] = {
    weighted(ProgressionId::MinorFall, 140),
    weighted(ProgressionId::ParallelShift, 85),
    weighted(ProgressionId::StaticModal, 55),
};
constexpr WeightedIdentityCandidate kProgressionBroken[] = {
    weighted(ProgressionId::StaticModal, 85),
    weighted(ProgressionId::BorrowedLift, 80),
    weighted(ProgressionId::ParallelShift, 65),
    weighted(ProgressionId::MinorFall, 45),
};
constexpr WeightedIdentityCandidate kProgressionDub[] = {
    weighted(ProgressionId::PedalDrone, 150),
    weighted(ProgressionId::StaticModal, 80),
    weighted(ProgressionId::BorrowedLift, 55),
};
constexpr WeightedIdentityCandidate kProgressionTrip[] = {
    weighted(ProgressionId::TwoFiveOne, 150),
    weighted(ProgressionId::ParallelShift, 100),
    weighted(ProgressionId::PedalDrone, 70),
};
constexpr WeightedIdentityCandidate kProgressionHipHop[] = {
    weighted(ProgressionId::TwoFiveOne, 135),
    weighted(ProgressionId::ParallelShift, 110),
    weighted(ProgressionId::PedalDrone, 85),
};
constexpr WeightedIdentityCandidate kProgressionFunk[] = {
    weighted(ProgressionId::TwoFiveOne, 140),
    weighted(ProgressionId::PopCycle, 90),
    weighted(ProgressionId::BorrowedLift, 85),
};
// 0.9.18 prototype: the Lo-Fi reference (midi/calm_melancholic_lofi_3min.mid)
// cycles i-VI-III-V7, one chord per bar. ParallelShift slid the root a
// semitone (Db/B under C minor) and PedalDrone held one chord for the whole
// TAKE; both are now rare.
constexpr WeightedIdentityCandidate kProgressionLoFi[] = {
    weighted(ProgressionId::MinorFall, 170),
    weighted(ProgressionId::TwoFiveOne, 120),
    weighted(ProgressionId::BorrowedLift, 80),
    weighted(ProgressionId::ParallelShift, 20),
    weighted(ProgressionId::PedalDrone, 20),
};
constexpr WeightedIdentityCandidate kProgressionChip[] = {
    weighted(ProgressionId::PopCycle, 120),
    weighted(ProgressionId::StaticModal, 90),
    weighted(ProgressionId::MinorFall, 60),
};

constexpr WeightedIdentityCandidate kMelodicDrive[] = {
    weighted(MelodicRhythmId::TwoNoteHook, 80),
    weighted(MelodicRhythmId::PickupPhrase, 85),
    weighted(MelodicRhythmId::SyncopatedMotif, 110),
    weighted(MelodicRhythmId::RepeatedCell, 100),
};
// 0.9.18 prototype: a lead that can carry a melody for Acid, Synthwave and
// House (recipe 0). The other Drive genres keep kMelodicDrive.
constexpr WeightedIdentityCandidate kMelodicDriveDense[] = {
    weighted(MelodicRhythmId::RunningLine, 120),
    weighted(MelodicRhythmId::EighthArp, 100),
    weighted(MelodicRhythmId::SyncopatedMotif, 60),
};
// 0.9.18 genre leads (recipe 0 only; owner-accepted direction after the
// Acid/Synthwave/House prototype). Cells come from melodic_motif.cpp.
constexpr WeightedIdentityCandidate kMelodicDarksynth[] = {
    weighted(MelodicRhythmId::OffbeatCell, 120),
    weighted(MelodicRhythmId::RunningLine, 60),
};
constexpr WeightedIdentityCandidate kMelodicChip[] = {
    weighted(MelodicRhythmId::EighthArp, 140),
    weighted(MelodicRhythmId::RunningLine, 70),
};
constexpr WeightedIdentityCandidate kMelodicRave[] = {
    weighted(MelodicRhythmId::HookSix, 120),
    weighted(MelodicRhythmId::RunningLine, 50),
};
constexpr WeightedIdentityCandidate kMelodicTechno[] = {
    weighted(MelodicRhythmId::PedalCell, 120),
    weighted(MelodicRhythmId::SyncopatedMotif, 40),
};
constexpr WeightedIdentityCandidate kMelodicElectro[] = {
    weighted(MelodicRhythmId::AngularCell, 120),
    weighted(MelodicRhythmId::SyncopatedMotif, 60),
    weighted(MelodicRhythmId::DelayedAnswer, 40),
};
constexpr WeightedIdentityCandidate kMelodicShifted[] = {
    weighted(MelodicRhythmId::ShiftedCell, 120),
    weighted(MelodicRhythmId::AngularCell, 60),
    weighted(MelodicRhythmId::BarEndResponse, 40),
};
constexpr WeightedIdentityCandidate kMelodicUkg[] = {
    weighted(MelodicRhythmId::AngularCell, 120),
    weighted(MelodicRhythmId::ShiftedCell, 80),
};
constexpr WeightedIdentityCandidate kMelodicDnb[] = {
    weighted(MelodicRhythmId::BreakAnswer, 120),
    weighted(MelodicRhythmId::DelayedAnswer, 60),
};
constexpr WeightedIdentityCandidate kMelodicHipHop[] = {
    weighted(MelodicRhythmId::LateMotif, 120),
    weighted(MelodicRhythmId::TwoNoteHook, 60),
};
constexpr WeightedIdentityCandidate kMelodicFunk[] = {
    weighted(MelodicRhythmId::FunkCell, 120),
    weighted(MelodicRhythmId::LateMotif, 50),
};
// 0.9.18 prototype: SlowPair over a Static contour held one note for the
// whole TAKE. LazyArp follows the Lo-Fi reference; SlowPair stays the CALM end.
constexpr WeightedIdentityCandidate kMelodicLoFiPair[] = {
    weighted(MelodicRhythmId::LazyArp, 160),
    weighted(MelodicRhythmId::SlowPair, 40),
    weighted(MelodicRhythmId::SparseCall, 20),
};
// House: chord stabs take the late offbeats, so the lead keeps to the lines.
constexpr WeightedIdentityCandidate kMelodicHouseDense[] = {
    weighted(MelodicRhythmId::RunningLine, 90),
    weighted(MelodicRhythmId::EighthArp, 110),
};
constexpr WeightedIdentityCandidate kMelodicBroken[] = {
    weighted(MelodicRhythmId::SparseCall, 55),
    weighted(MelodicRhythmId::DelayedAnswer, 110),
    weighted(MelodicRhythmId::PickupPhrase, 85),
    weighted(MelodicRhythmId::BarEndResponse, 100),
};
constexpr WeightedIdentityCandidate kMelodicSlow[] = {
    weighted(MelodicRhythmId::SparseCall, 85),
    weighted(MelodicRhythmId::DelayedAnswer, 110),
    weighted(MelodicRhythmId::TwoNoteHook, 70),
    weighted(MelodicRhythmId::LongTone, 75),
    weighted(MelodicRhythmId::RestHeavy, 120),
};
constexpr WeightedIdentityCandidate kMelodicDub[] = {
    weighted(MelodicRhythmId::SparseCall, 100),
    weighted(MelodicRhythmId::LongTone, 70),
    weighted(MelodicRhythmId::RestHeavy, 120),
    weighted(MelodicRhythmId::DriftPhrase, 90),
};
// Every Lo-Fi melodic identity is 0..3 onsets/bar before chord blocking.
constexpr WeightedIdentityCandidate kMelodicLoFi[] = {
    weighted(MelodicRhythmId::SparseCall, 110),
    weighted(MelodicRhythmId::DelayedAnswer, 105),
    weighted(MelodicRhythmId::TwoNoteHook, 100),
    weighted(MelodicRhythmId::PickupPhrase, 60),
    weighted(MelodicRhythmId::LongTone, 95),
    weighted(MelodicRhythmId::RestHeavy, 160),
    weighted(MelodicRhythmId::BarEndResponse, 90),
    weighted(MelodicRhythmId::DriftPhrase, 105),
};

constexpr WeightedIdentityCandidate kMotifDrive[] = {
    weighted(MotifShapeId::SourceOrder, 70),
    weighted(MotifShapeId::TwoNoteCell, 110),
    weighted(MotifShapeId::Mirror, 65),
    weighted(MotifShapeId::Pivot, 90),
};
constexpr WeightedIdentityCandidate kMotifAnswer[] = {
    weighted(MotifShapeId::SourceOrder, 55),
    weighted(MotifShapeId::Mirror, 75),
    weighted(MotifShapeId::CallResponse, 120),
    weighted(MotifShapeId::Pivot, 80),
};
constexpr WeightedIdentityCandidate kMotifSparse[] = {
    weighted(MotifShapeId::SourceOrder, 100),
    weighted(MotifShapeId::TwoNoteCell, 65),
    weighted(MotifShapeId::CallResponse, 110),
};
constexpr WeightedIdentityCandidate kMotifLoFi[] = {
    weighted(MotifShapeId::SourceOrder, 75),
    weighted(MotifShapeId::TwoNoteCell, 125),
    weighted(MotifShapeId::CallResponse, 105),
    weighted(MotifShapeId::Pivot, 55),
};

// Stage 12 phrase choices are planning metadata only until its physical gate.
constexpr WeightedIdentityCandidate kPhraseDrive[] = {
    phrase(PhraseEvolutionLawId::Loop, 2, 55),
    phrase(PhraseEvolutionLawId::RepeatReply, 4, 100),
    phrase(PhraseEvolutionLawId::DevelopReturn, 4, 120),
};
constexpr WeightedIdentityCandidate kPhraseBroken[] = {
    phrase(PhraseEvolutionLawId::RepeatReply, 2, 55),
    phrase(PhraseEvolutionLawId::RepeatReply, 4, 110),
    phrase(PhraseEvolutionLawId::DevelopReturn, 4, 95),
};
constexpr WeightedIdentityCandidate kPhraseSlow[] = {
    phrase(PhraseEvolutionLawId::RepeatReply, 4, 100),
    phrase(PhraseEvolutionLawId::DevelopReturn, 4, 70),
    phrase(PhraseEvolutionLawId::SparseDrift, 8, 120),
};
constexpr WeightedIdentityCandidate kPhraseCompact[] = {
    phrase(PhraseEvolutionLawId::Loop, 1, 65),
    phrase(PhraseEvolutionLawId::Loop, 2, 110),
    phrase(PhraseEvolutionLawId::RepeatReply, 4, 70),
};

struct ProfileDefinition {
  uint8_t generativeMode;
  uint8_t recipe;
  WeightedIdentityView feels;
  WeightedIdentityView bass;
  WeightedIdentityView chord;
  WeightedIdentityView progression;
  WeightedIdentityView melodic;
  WeightedIdentityView motif;
  WeightedIdentityView phraseLaw;
  GenerationCorridor corridor;
  CompositionSecondaryRole secondaryRole;
};

constexpr ProfileDefinition profile(
    GenerativeMode mode, uint8_t recipe, WeightedIdentityView feels,
    WeightedIdentityView bass, WeightedIdentityView chord,
    WeightedIdentityView progression, WeightedIdentityView melodic,
    WeightedIdentityView motif, WeightedIdentityView phraseLaw,
    GenerationCorridor corridor,
    CompositionSecondaryRole secondaryRole) {
  return {static_cast<uint8_t>(mode), recipe, feels, bass, chord, progression,
          melodic, motif, phraseLaw, corridor, secondaryRole};
}

constexpr ProfileDefinition kProfiles[] = {
    profile(GenerativeMode::Acid, 0, view(kFeelStraightDrive), view(kBassAcid), view(kChordDrive), view(kProgressionStatic), view(kMelodicDriveDense), view(kMotifDrive), view(kPhraseDrive), {118,150,132,16,6,14}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Outrun, 0, view(kFeelStraightDrive), view(kBassChip), view(kChordSlow), view(kProgressionPop), view(kMelodicDriveDense), view(kMotifDrive), view(kPhraseDrive), {88,125,108,16,4,11}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Darksynth, 0, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionDark), view(kMelodicDarksynth), view(kMotifDrive), view(kPhraseDrive), {122,148,134,16,5,13}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Electro, 0, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicElectro), view(kMotifAnswer), view(kPhraseBroken), {102,132,116,16,4,12}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Rave, 0, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionStatic), view(kMelodicRave), view(kMotifDrive), view(kPhraseCompact), {132,160,145,16,7,15}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Reggae, 0, view(kFeelDubPocket), view(kBassDub), view(kChordDub), view(kProgressionDub), view(kMelodicDub), view(kMotifSparse), view(kPhraseSlow), {68,105,82,16,2,9}, CompositionSecondaryRole::Chord),
    profile(GenerativeMode::TripHop, 0, view(kFeelSlowPocket), view(kBassSlow), view(kChordSlow), view(kProgressionTrip), view(kMelodicSlow), view(kMotifSparse), view(kPhraseSlow), {66,98,80,16,2,9}, CompositionSecondaryRole::Chord),
    profile(GenerativeMode::Broken, 0, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicShifted), view(kMotifAnswer), view(kPhraseBroken), {118,148,132,16,5,14}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Chip, 0, view(kFeelStraightDrive), view(kBassChip), view(kChordDrive), view(kProgressionChip), view(kMelodicChip), view(kMotifDrive), view(kPhraseCompact), {96,170,128,16,5,15}, CompositionSecondaryRole::Melodic),

    profile(GenerativeMode::House, 0, view(kFeelSwingDrive), view(kBassDrive), view(kChordDrive), view(kProgressionPop), view(kMelodicHouseDense), view(kMotifDrive), view(kPhraseDrive), {112,128,122,16,5,13}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Techno, 0, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionStatic), view(kMelodicTechno), view(kMotifDrive), view(kPhraseDrive), {124,146,134,16,5,14}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::HipHop, 0, view(kFeelLoFiPocket), view(kBassBoomBap), view(kChordLoFi), view(kProgressionHipHop), view(kMelodicHipHop), view(kMotifLoFi), view(kPhraseBroken), {76,104,90,16,3,10}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::FunkSoul, 0, view(kFeelSwingDrive), view(kBassBoomBap), view(kChordLoFi), view(kProgressionFunk), view(kMelodicFunk), view(kMotifLoFi), view(kPhraseBroken), {88,116,102,16,4,11}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::UkGarage, 0, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicUkg), view(kMotifAnswer), view(kPhraseBroken), {126,140,132,16,5,13}, CompositionSecondaryRole::Melodic),
    // DnB: 168-176, 174 by default; the poles narrow it (genre spec 2026-10-09).
    profile(GenerativeMode::DrumAndBass, 0, view(kFeelStraightDrive), view(kBassBreakbeat), view(kChordBroken), view(kProgressionBroken), view(kMelodicDnb), view(kMotifAnswer), view(kPhraseCompact), {168,176,174,16,7,15}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::LoFi, 0, view(kFeelLoFiPocket), view(kBassLoFi), view(kChordLoFi), view(kProgressionLoFi), view(kMelodicLoFiPair), view(kMotifLoFi), view(kPhraseSlow), {54,90,72,16,2,8}, CompositionSecondaryRole::Melodic),

    profile(GenerativeMode::Broken, 1, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicBroken), view(kMotifAnswer), view(kPhraseBroken), {125,138,132,16,5,13}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Broken, 2, view(kFeelStraightDrive), view(kBassDrive), view(kChordBroken), view(kProgressionBroken), view(kMelodicBroken), view(kMotifAnswer), view(kPhraseCompact), {160,180,174,16,7,15}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Broken, 3, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicBroken), view(kMotifAnswer), view(kPhraseBroken), {145,165,158,16,6,15}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Rave, 4, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionStatic), view(kMelodicDrive), view(kMotifDrive), view(kPhraseCompact), {138,150,145,16,8,15}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Reggae, 5, view(kFeelDubPocket), view(kBassDub), view(kChordDub), view(kProgressionDub), view(kMelodicDub), view(kMotifSparse), view(kPhraseSlow), {112,128,120,16,2,8}, CompositionSecondaryRole::Chord),
    profile(GenerativeMode::Acid, 6, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionStatic), view(kMelodicDrive), view(kMotifDrive), view(kPhraseCompact), {118,132,124,16,6,13}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Acid, 7, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionStatic), view(kMelodicDrive), view(kMotifDrive), view(kPhraseDrive), {126,145,136,16,8,15}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Broken, 8, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicBroken), view(kMotifAnswer), view(kPhraseBroken), {126,136,132,16,5,12}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Broken, 9, view(kFeelSwingDrive), view(kBassSlow), view(kChordBroken), view(kProgressionBroken), view(kMelodicBroken), view(kMotifAnswer), view(kPhraseSlow), {128,140,134,16,3,11}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Reggae, 10, view(kFeelSlowPocket), view(kBassDub), view(kChordDub), view(kProgressionDub), view(kMelodicDub), view(kMotifSparse), view(kPhraseSlow), {108,124,116,16,2,8}, CompositionSecondaryRole::Chord),
    profile(GenerativeMode::Reggae, 11, view(kFeelDubPocket), view(kBassDub), view(kChordDub), view(kProgressionDub), view(kMelodicDub), view(kMotifSparse), view(kPhraseSlow), {72,102,86,16,1,7}, CompositionSecondaryRole::Chord),

    profile(GenerativeMode::LoFi, kClassicChillRecipeId, view(kFeelLoFiPocket), view(kBassLoFi), view(kChordLoFi), view(kProgressionLoFi), view(kMelodicLoFi), view(kMotifLoFi), view(kPhraseSlow), {58,82,72,16,2,7}, CompositionSecondaryRole::ChordWithMelodicFill),
    profile(GenerativeMode::LoFi, kDrunkenGrooveRecipeId, view(kFeelDrunkenPocket), view(kBassBoomBap), view(kChordLoFi), view(kProgressionLoFi), view(kMelodicLoFi), view(kMotifLoFi), view(kPhraseBroken), {66,92,82,16,3,9}, CompositionSecondaryRole::ChordWithMelodicFill),
    profile(GenerativeMode::LoFi, kLoFiHouseRecipeId, view(kFeelLoFiHouse), view(kBassDrive), view(kChordLoFiHouse), view(kProgressionPop), view(kMelodicLoFi), view(kMotifLoFi), view(kPhraseDrive), {92,118,106,16,4,11}, CompositionSecondaryRole::ChordWithMelodicFill),
    profile(GenerativeMode::LoFi, kMinimalSleepRecipeId, view(kFeelLoFiPocket), view(kBassLoFi), view(kChordLoFi), view(kProgressionLoFi), view(kMelodicLoFi), view(kMotifLoFi), view(kPhraseSlow), {42,66,54,16,1,5}, CompositionSecondaryRole::ChordWithMelodicFill),
    profile(GenerativeMode::HipHop, kGoldenEraRecipeId, view(kFeelLoFiPocket), view(kBassBoomBap), view(kChordLoFi), view(kProgressionHipHop), view(kMelodicLoFi), view(kMotifLoFi), view(kPhraseBroken), {82,100,92,16,4,10}, CompositionSecondaryRole::ChordWithMelodicFill),
    profile(GenerativeMode::HipHop, kDustyJazzRecipeId, view(kFeelDrunkenPocket), view(kBassBoomBap), view(kChordLoFi), view(kProgressionHipHop), view(kMelodicLoFi), view(kMotifLoFi), view(kPhraseSlow), {70,94,84,16,3,9}, CompositionSecondaryRole::ChordWithMelodicFill),
    profile(GenerativeMode::DrumAndBass, kDnbAtmosRecipeId, view(kFeelStraightDrive), view(kBassBreakbeat), view(kChordBroken), view(kProgressionBroken), view(kMelodicDnb), view(kMotifAnswer), view(kPhraseCompact), {170,174,172,16,5,10}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::DrumAndBass, kDnbFunkRecipeId, view(kFeelStraightDrive), view(kBassBreakbeat), view(kChordBroken), view(kProgressionBroken), view(kMelodicDnb), view(kMotifAnswer), view(kPhraseCompact), {170,176,174,16,7,13}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::DrumAndBass, kDnbDanceRecipeId, view(kFeelStraightDrive), view(kBassBreakbeat), view(kChordBroken), view(kProgressionBroken), view(kMelodicDnb), view(kMotifAnswer), view(kPhraseCompact), {174,176,174,16,7,14}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::DrumAndBass, kDnbNeuroRecipeId, view(kFeelStraightDrive), view(kBassBreakbeat), view(kChordBroken), view(kProgressionBroken), view(kMelodicDnb), view(kMotifAnswer), view(kPhraseCompact), {172,176,174,16,6,12}, CompositionSecondaryRole::Melodic),
    // Genre-lab House: the House BASE row with its own recipe; drums come from the profile.
    profile(GenerativeMode::House, kHouseCorpusRecipeId, view(kFeelSwingDrive), view(kBassDrive), view(kChordDrive), view(kProgressionPop), view(kMelodicHouseDense), view(kMotifDrive), view(kPhraseDrive), {112,128,122,16,5,13}, CompositionSecondaryRole::Melodic),
    // Genre-lab Techno: the Techno BASE row with its own recipe; drums come from genre tables.
    profile(GenerativeMode::Techno, kTechnoCorpusRecipeId, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionStatic), view(kMelodicTechno), view(kMotifDrive), view(kPhraseDrive), {124,146,134,16,5,14}, CompositionSecondaryRole::Melodic),
    // Genre-lab Rave: the Rave BASE row with its own recipe; drums come from genre tables.
    profile(GenerativeMode::Rave, kRaveCorpusRecipeId, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionStatic), view(kMelodicRave), view(kMotifDrive), view(kPhraseCompact), {132,160,145,16,7,15}, CompositionSecondaryRole::Melodic),
    // Genre-lab Acid: the Acid BASE row with its own recipe; drums come from genre tables.
    profile(GenerativeMode::Acid, kAcidCorpusRecipeId, view(kFeelStraightDrive), view(kBassAcid), view(kChordDrive), view(kProgressionStatic), view(kMelodicDriveDense), view(kMotifDrive), view(kPhraseDrive), {118,150,132,16,6,14}, CompositionSecondaryRole::Melodic),
    // Genre-lab Electro: the Electro BASE row with its own recipe; drums come from genre tables.
    profile(GenerativeMode::Electro, kElectroCorpusRecipeId, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicElectro), view(kMotifAnswer), view(kPhraseBroken), {102,132,116,16,4,12}, CompositionSecondaryRole::Melodic),
    // Genre-lab DnB: the DnB BASE row with its own recipe; drums come from genre tables.
    profile(GenerativeMode::DrumAndBass, kDnbCorpusRecipeId, view(kFeelStraightDrive), view(kBassBreakbeat), view(kChordBroken), view(kProgressionBroken), view(kMelodicDnb), view(kMotifAnswer), view(kPhraseCompact), {168,176,174,16,7,15}, CompositionSecondaryRole::Melodic),
    // Genre-lab Darksynth: the Darksynth BASE row with its own recipe; drums come from genre tables.
    profile(GenerativeMode::Darksynth, kDarksynthCorpusRecipeId, view(kFeelStraightDrive), view(kBassDrive), view(kChordDrive), view(kProgressionDark), view(kMelodicDarksynth), view(kMotifDrive), view(kPhraseDrive), {122,148,134,16,5,13}, CompositionSecondaryRole::Melodic),
    // Genre-lab Outrun Corpus: the Outrun BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::Outrun, kOutrunCorpusRecipeId, view(kFeelStraightDrive), view(kBassChip), view(kChordSlow), view(kProgressionPop), view(kMelodicDriveDense), view(kMotifDrive), view(kPhraseDrive), {88,125,108,16,4,11}, CompositionSecondaryRole::Melodic),
    // Genre-lab Reggae Corpus: the Reggae BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::Reggae, kReggaeCorpusRecipeId, view(kFeelDubPocket), view(kBassDub), view(kChordDub), view(kProgressionDub), view(kMelodicDub), view(kMotifSparse), view(kPhraseSlow), {68,105,82,16,2,9}, CompositionSecondaryRole::Chord),
    // Genre-lab TripHop Corpus: the TripHop BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::TripHop, kTripHopCorpusRecipeId, view(kFeelSlowPocket), view(kBassSlow), view(kChordSlow), view(kProgressionTrip), view(kMelodicSlow), view(kMotifSparse), view(kPhraseSlow), {66,98,80,16,2,9}, CompositionSecondaryRole::Chord),
    // Genre-lab Broken Corpus: the Broken BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::Broken, kBrokenCorpusRecipeId, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicShifted), view(kMotifAnswer), view(kPhraseBroken), {118,148,132,16,5,14}, CompositionSecondaryRole::Melodic),
    // Genre-lab Chip Corpus: the Chip BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::Chip, kChipCorpusRecipeId, view(kFeelStraightDrive), view(kBassChip), view(kChordDrive), view(kProgressionChip), view(kMelodicChip), view(kMotifDrive), view(kPhraseCompact), {96,170,128,16,5,15}, CompositionSecondaryRole::Melodic),
    // Genre-lab HipHop Corpus: the HipHop BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::HipHop, kHipHopCorpusRecipeId, view(kFeelLoFiPocket), view(kBassBoomBap), view(kChordLoFi), view(kProgressionHipHop), view(kMelodicHipHop), view(kMotifLoFi), view(kPhraseBroken), {76,104,90,16,3,10}, CompositionSecondaryRole::Melodic),
    // Genre-lab FunkSoul Corpus: the FunkSoul BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::FunkSoul, kFunkSoulCorpusRecipeId, view(kFeelSwingDrive), view(kBassBoomBap), view(kChordLoFi), view(kProgressionFunk), view(kMelodicFunk), view(kMotifLoFi), view(kPhraseBroken), {88,116,102,16,4,11}, CompositionSecondaryRole::Melodic),
    // Genre-lab UkGarage Corpus: the UkGarage BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::UkGarage, kUkGarageCorpusRecipeId, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicUkg), view(kMotifAnswer), view(kPhraseBroken), {126,140,132,16,5,13}, CompositionSecondaryRole::Melodic),
    // Genre-lab UkGarage Corpus+: the UkGarage BASE row with its own recipe (Corpus drums, cell synths).
    profile(GenerativeMode::UkGarage, kUkGarageCorpusPlusRecipeId, view(kFeelSwingDrive), view(kBassMachine), view(kChordBroken), view(kProgressionBroken), view(kMelodicUkg), view(kMotifAnswer), view(kPhraseBroken), {126,140,132,16,5,13}, CompositionSecondaryRole::Melodic),
    // Genre-lab Chip Corpus+: the Chip BASE row with its own recipe (Corpus drums, cell synths).
    profile(GenerativeMode::Chip, kChipCorpusPlusRecipeId, view(kFeelStraightDrive), view(kBassChip), view(kChordDrive), view(kProgressionChip), view(kMelodicChip), view(kMotifDrive), view(kPhraseCompact), {96,170,128,16,5,15}, CompositionSecondaryRole::Melodic),
    // Genre-lab LoFi Corpus: the LoFi BASE row with its own recipe (drums-only Corpus).
    profile(GenerativeMode::LoFi, kLoFiCorpusRecipeId, view(kFeelLoFiPocket), view(kBassLoFi), view(kChordLoFi), view(kProgressionLoFi), view(kMelodicLoFiPair), view(kMotifLoFi), view(kPhraseSlow), {54,90,72,16,2,8}, CompositionSecondaryRole::Melodic),
    // Genre-lab Corpus+ 40..43: the Corpus row of the same mode with its own recipe.
    profile(GenerativeMode::LoFi, kLoFiCorpusPlusRecipeId, view(kFeelLoFiPocket), view(kBassLoFi), view(kChordLoFi), view(kProgressionLoFi), view(kMelodicLoFiPair), view(kMotifLoFi), view(kPhraseSlow), {54,90,72,16,2,8}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::TripHop, kTripHopCorpusPlusRecipeId, view(kFeelSlowPocket), view(kBassSlow), view(kChordSlow), view(kProgressionTrip), view(kMelodicSlow), view(kMotifSparse), view(kPhraseSlow), {66,98,80,16,2,9}, CompositionSecondaryRole::Chord),
    profile(GenerativeMode::HipHop, kHipHopCorpusPlusRecipeId, view(kFeelLoFiPocket), view(kBassBoomBap), view(kChordLoFi), view(kProgressionHipHop), view(kMelodicHipHop), view(kMotifLoFi), view(kPhraseBroken), {76,104,90,16,3,10}, CompositionSecondaryRole::Melodic),
    profile(GenerativeMode::Outrun, kOutrunCorpusPlusRecipeId, view(kFeelStraightDrive), view(kBassChip), view(kChordSlow), view(kProgressionPop), view(kMelodicDriveDense), view(kMotifDrive), view(kPhraseDrive), {88,125,108,16,4,11}, CompositionSecondaryRole::Melodic),
};

const ProfileDefinition* definitionFor(const GenreSettings& settings) {
  if (settings.generativeMode >= kGenerativeModeCount) return nullptr;
  for (const ProfileDefinition& p : kProfiles) {
    if (p.generativeMode == settings.generativeMode && p.recipe == settings.recipe) return &p;
  }
  for (const ProfileDefinition& p : kProfiles) {
    if (p.generativeMode == settings.generativeMode && p.recipe == kBaseRecipeId) return &p;
  }
  return nullptr;
}

bool validView(WeightedIdentityView value, bool (*validId)(uint8_t)) {
  if (value.candidates == nullptr || value.count == 0 || value.count > kMaxWeightedCandidates) return false;
  for (uint8_t index = 0; index < value.count; ++index) {
    if (value.candidates[index].weight == 0 || !validId(value.candidates[index].id)) return false;
  }
  return true;
}

bool validFeel(uint8_t id) { return isValidFeelProfile(static_cast<FeelProfileId>(id)); }
bool validBass(uint8_t id) { return isValidBassRhythmId(static_cast<BassRhythmId>(id), false); }
bool validChord(uint8_t id) { return isValidChordRhythmId(static_cast<ChordRhythmId>(id), false); }
bool validProgression(uint8_t id) { return isValidProgressionId(static_cast<ProgressionId>(id), false); }
bool validMelodic(uint8_t id) { return isValidMelodicRhythmId(static_cast<MelodicRhythmId>(id), false); }
bool validMotif(uint8_t id) { return isValidMotifShapeId(static_cast<MotifShapeId>(id), false); }
bool validPhrase(uint8_t id) {
  const uint8_t bars = static_cast<uint8_t>(id & 0x0Fu);
  const uint8_t law = static_cast<uint8_t>(id >> 4u);
  return law < static_cast<uint8_t>(PhraseEvolutionLawId::Count) &&
         (bars == 1 || bars == 2 || bars == 4 || bars == 8);
}

uint32_t profileSalt(const GenerationProfileView& profile) {
  // A drums-only recipe salts like BASE (GenreCatalog::generationSeedRecipe).
  return (static_cast<uint32_t>(profile.generativeMode) << 24u) |
         (static_cast<uint32_t>(GenreCatalog::generationSeedRecipe(profile.generativeMode,
                                                                   profile.recipe)) << 16u);
}

}  // namespace

uint8_t availableRecipeCount(GenerativeMode genre) {
  const uint8_t genreId = static_cast<uint8_t>(genre);
  if (genreId >= kGenerativeModeCount) return 0;
  uint8_t count = 0;
  for (const ProfileDefinition& profile : kProfiles) {
    if (profile.generativeMode == genreId) ++count;
  }
  return count;
}

bool availableRecipeAt(GenerativeMode genre, uint8_t ordinal,
                       GenreRecipeId& recipe) {
  const uint8_t genreId = static_cast<uint8_t>(genre);
  if (genreId >= kGenerativeModeCount) return false;
  for (const ProfileDefinition& profile : kProfiles) {
    if (profile.generativeMode != genreId) continue;
    if (ordinal == 0) {
      recipe = profile.recipe;
      return true;
    }
    --ordinal;
  }
  return false;
}

bool isRecipeAvailable(GenerativeMode genre, GenreRecipeId recipe) {
  const uint8_t genreId = static_cast<uint8_t>(genre);
  if (genreId >= kGenerativeModeCount) return false;
  for (const ProfileDefinition& profile : kProfiles) {
    if (profile.generativeMode == genreId && profile.recipe == recipe) {
      return true;
    }
  }
  return false;
}

GenerationProfileView generationProfileFor(const GenreSettings& settings) {
  const ProfileDefinition* definition = definitionFor(settings);
  if (definition == nullptr) return {};
  GenerationProfileView result{};
  result.generativeMode = definition->generativeMode;
  result.recipe = definition->recipe;
  result.rhythms = rhythmCompatibilityFor(settings);
  result.feels = definition->feels;
  result.bassRhythms = definition->bass;
  result.chordRhythms = definition->chord;
  result.progressions = definition->progression;
  result.melodicRhythms = definition->melodic;
  result.motifShapes = definition->motif;
  result.phraseLaws = definition->phraseLaw;
  result.corridor = definition->corridor;
  result.secondaryRole = definition->secondaryRole;
  return result;
}

bool isValidGenerationProfile(const GenerationProfileView& profile) {
  if (profile.generativeMode >= kGenerativeModeCount ||
      profile.rhythms.candidates == nullptr || profile.rhythms.count == 0 ||
      profile.corridor.bpmMin < 30 ||
      profile.corridor.bpmMin > profile.corridor.suggestedBpm ||
      profile.corridor.suggestedBpm > profile.corridor.bpmMax ||
      profile.corridor.gridSteps != 16 ||
      profile.corridor.densityMin > profile.corridor.densityMax ||
      profile.corridor.densityMax > 16 ||
      static_cast<uint8_t>(profile.secondaryRole) >= static_cast<uint8_t>(CompositionSecondaryRole::Count)) {
    return false;
  }
  for (uint8_t index = 0; index < profile.rhythms.count; ++index) {
    const RhythmCompatibilityCandidate& c = profile.rhythms.candidates[index];
    if (c.weight == 0 || ReferenceVocabulary::definitionForId(c.archetypeId) == nullptr) return false;
  }
  return validView(profile.feels, validFeel) && validView(profile.bassRhythms, validBass) &&
         validView(profile.chordRhythms, validChord) && validView(profile.progressions, validProgression) &&
         validView(profile.melodicRhythms, validMelodic) && validView(profile.motifShapes, validMotif) &&
         validView(profile.phraseLaws, validPhrase);
}

bool selectWeightedIdentityFromView(
    WeightedIdentityView input, GenerationDomain domain,
    RhythmArchetypeId upstreamArchetype, uint32_t semanticSalt,
    const GenerationContext& generation, uint8_t& selectedId) {
  WeightedIdentityCandidate canonical[kMaxWeightedCandidates]{};
  uint8_t count = 0;
  if (input.candidates == nullptr || input.count == 0 || input.count > kMaxWeightedCandidates ||
      static_cast<uint8_t>(domain) >= static_cast<uint8_t>(GenerationDomain::Count)) return false;
  for (uint8_t index = 0; index < input.count; ++index) {
    const WeightedIdentityCandidate candidate = input.candidates[index];
    if (candidate.weight == 0) continue;
    uint8_t insertion = 0;
    while (insertion < count && canonical[insertion].id < candidate.id) ++insertion;
    if (insertion < count && canonical[insertion].id == candidate.id) {
      const uint16_t combined = static_cast<uint16_t>(canonical[insertion].weight) + candidate.weight;
      canonical[insertion].weight = static_cast<uint8_t>(combined > 255 ? 255 : combined);
      continue;
    }
    for (uint8_t move = count; move > insertion; --move) canonical[move] = canonical[move - 1u];
    canonical[insertion] = candidate;
    ++count;
  }
  uint16_t totalWeight = 0;
  for (uint8_t index = 0; index < count; ++index)
    totalWeight = static_cast<uint16_t>(totalWeight + canonical[index].weight);
  if (totalWeight == 0) return false;
  const uint32_t seed = deriveGenerationSeed(generation, upstreamArchetype, domain, semanticSalt);
  uint16_t coordinate = static_cast<uint16_t>(deterministicValue(seed, 0) % totalWeight);
  for (uint8_t index = 0; index < count; ++index) {
    if (coordinate < canonical[index].weight) {
      selectedId = canonical[index].id;
      return true;
    }
    coordinate = static_cast<uint16_t>(coordinate - canonical[index].weight);
  }
  return false;
}

namespace {

// Rough onsets per bar of each cell, for the GEN panel LIVELY setting.
uint8_t melodicDensity(uint8_t id) {
  switch (static_cast<MelodicRhythmId>(id)) {
    case MelodicRhythmId::LongTone:
    case MelodicRhythmId::RestHeavy:
    case MelodicRhythmId::SparseCall: return 1;
    case MelodicRhythmId::DelayedAnswer:
    case MelodicRhythmId::TwoNoteHook:
    case MelodicRhythmId::BarEndResponse:
    case MelodicRhythmId::SlowPair: return 2;
    case MelodicRhythmId::PickupPhrase:
    case MelodicRhythmId::DriftPhrase:
    case MelodicRhythmId::PedalCell:
    case MelodicRhythmId::BreakAnswer:
    case MelodicRhythmId::LateMotif: return 3;
    case MelodicRhythmId::SyncopatedMotif:
    case MelodicRhythmId::RepeatedCell:
    case MelodicRhythmId::OffbeatCell:
    case MelodicRhythmId::AngularCell:
    case MelodicRhythmId::ShiftedCell:
    case MelodicRhythmId::LazyArp: return 4;
    case MelodicRhythmId::FunkCell: return 5;
    case MelodicRhythmId::HookSix: return 6;
    case MelodicRhythmId::RunningLine:
    case MelodicRhythmId::EighthArp: return 8;
    default: return 3;
  }
}

uint8_t chordDensity(uint8_t id) {
  switch (static_cast<ChordRhythmId>(id)) {
    case ChordRhythmId::HeldPad:
    case ChordRhythmId::WholeBarHold: return 1;
    case ChordRhythmId::HalfBarChange:
    case ChordRhythmId::BackbeatStab:
    case ChordRhythmId::AnticipatedChange:
    case ChordRhythmId::DubChordSpace: return 2;
    case ChordRhythmId::SparseChordReply: return 3;
    case ChordRhythmId::OffbeatStab: return 4;
    case ChordRhythmId::SyncopatedComp: return 5;
    default: return 3;
  }
}

// CALM favours sparse cells and drops the dense lines; LIVELY the reverse.
// When the genre has nothing on the wanted side, one cell from it is added so
// the setting is always audible. NORMAL returns the genre's view untouched.
WeightedIdentityView shapeByLiveliness(
    WeightedIdentityView input, uint8_t (*density)(uint8_t),
    uint8_t calmExtra, uint8_t livelyExtra,
    WeightedIdentityCandidate (&storage)[kMaxWeightedCandidates],
    uint8_t livelyOverride) {
  const auto liveliness = livelyOverride
      ? static_cast<GroovePuterState::GenerationLiveliness>(livelyOverride - 1)
      : GroovePuterState::generationLiveliness();
  if (liveliness == GroovePuterState::GenerationLiveliness::Normal ||
      input.candidates == nullptr || input.count == 0 ||
      input.count >= kMaxWeightedCandidates) {
    return input;
  }
  const bool calm = liveliness == GroovePuterState::GenerationLiveliness::Calm;
  uint8_t count = 0;
  uint16_t total = 0;
  bool wantedSide = false;
  for (uint8_t index = 0; index < input.count; ++index) {
    const WeightedIdentityCandidate candidate = input.candidates[index];
    const uint8_t d = density(candidate.id);
    uint8_t factor = 1;
    if (calm) factor = d <= 2 ? 3 : d == 3 ? 2 : d <= 5 ? 1 : 0;
    else factor = d <= 2 ? 0 : d == 3 ? 1 : d <= 5 ? 2 : 4;
    if (calm ? d <= 3 : d >= 6) wantedSide = true;
    const uint16_t weight = static_cast<uint16_t>(candidate.weight) * factor;
    if (weight == 0) continue;
    storage[count++] = weighted(candidate.id, static_cast<uint8_t>(weight > 255 ? 255 : weight));
    total = static_cast<uint16_t>(total + (weight > 255 ? 255 : weight));
  }
  if (!wantedSide || count == 0) {
    const uint16_t weight = total == 0 ? 100 : (total < 2 ? 1 : total / 2);
    storage[count++] = weighted(calm ? calmExtra : livelyExtra,
                                static_cast<uint8_t>(weight > 255 ? 255 : weight));
  }
  return WeightedIdentityView{storage, count};
}

}  // namespace

GenerationCompositionResult resolveGenerationComposition(
    const GenreSettings& settings, const GenerationContext& generation,
    uint8_t livelyOverride) {
  GenerationCompositionResult result{};
  const GenerationProfileView profile = generationProfileFor(settings);
  if (profile.rhythms.candidates == nullptr) return result;
  if (!isValidGenerationProfile(profile)) {
    result.status = GenerationCompositionStatus::InvalidProfile;
    return result;
  }
  const RhythmSelectionResult rhythm = resolveRhythmSelection(settings, generation);
  if (rhythm.status != RhythmSelectionStatus::Ok) {
    result.status = GenerationCompositionStatus::NoCompatibleRhythm;
    return result;
  }
  result.rhythmSelectionMode = rhythm.mode;
  result.rhythmArchetypeId = rhythm.archetypeId;
  result.normalizedRhythmToAuto = rhythm.normalizedToAuto;
  result.corridor = profile.corridor;
  result.secondaryRole = profile.secondaryRole;

  const uint32_t baseSalt = profileSalt(profile);
  // LIVELY shapes the part Synth B plays: the lead in melodic genres (busier
  // chords there would only block lead onsets), the chords in chord genres.
  const bool chordLead = profile.secondaryRole != CompositionSecondaryRole::Melodic;
  WeightedIdentityCandidate chordStorage[kMaxWeightedCandidates]{};
  WeightedIdentityCandidate melodicStorage[kMaxWeightedCandidates]{};
  const WeightedIdentityView chordRhythms = chordLead
      ? shapeByLiveliness(profile.chordRhythms, chordDensity,
                          static_cast<uint8_t>(ChordRhythmId::HeldPad),
                          static_cast<uint8_t>(ChordRhythmId::OffbeatStab),
                          chordStorage, livelyOverride)
      : profile.chordRhythms;
  const WeightedIdentityView melodicRhythms = !chordLead ||
          profile.secondaryRole == CompositionSecondaryRole::ChordWithMelodicFill
      ? shapeByLiveliness(profile.melodicRhythms, melodicDensity,
                          static_cast<uint8_t>(MelodicRhythmId::SlowPair),
                          static_cast<uint8_t>(MelodicRhythmId::HookSix),
                          melodicStorage, livelyOverride)
      : profile.melodicRhythms;
  uint8_t feel=0,bass=0,chord=0,progression=0,melodic=0,motif=0,phraseChoice=0;
  if (!selectWeightedIdentityFromView(profile.feels, GenerationDomain::FeelProfileSelection, rhythm.archetypeId, baseSalt, generation, feel) ||
      !selectWeightedIdentityFromView(profile.bassRhythms, GenerationDomain::BassRhythmSelection, rhythm.archetypeId, baseSalt, generation, bass) ||
      !selectWeightedIdentityFromView(chordRhythms, GenerationDomain::ChordRhythmSelection, rhythm.archetypeId, baseSalt | bass, generation, chord) ||
      !selectWeightedIdentityFromView(profile.progressions, GenerationDomain::ChordPitch, rhythm.archetypeId, static_cast<uint8_t>(ProgressionId::Auto), generation, progression) ||
      !selectWeightedIdentityFromView(melodicRhythms, GenerationDomain::MelodicRhythmSelection, rhythm.archetypeId, baseSalt | (static_cast<uint32_t>(bass) << 8u) | chord, generation, melodic) ||
      !selectWeightedIdentityFromView(profile.motifShapes, GenerationDomain::MotifSelection, rhythm.archetypeId, baseSalt | melodic, generation, motif) ||
      !selectWeightedIdentityFromView(profile.phraseLaws, GenerationDomain::PhraseLawSelection, rhythm.archetypeId, baseSalt, generation, phraseChoice)) {
    result.status = GenerationCompositionStatus::InvalidProfile;
    return result;
  }
  result.suggestedFeel = static_cast<FeelProfileId>(feel);
  result.bassRhythm = static_cast<BassRhythmId>(bass);
  result.chordRhythm = static_cast<ChordRhythmId>(chord);
  result.progression = static_cast<ProgressionId>(progression);
  result.melodicRhythm = static_cast<MelodicRhythmId>(melodic);
  result.motifShape = static_cast<MotifShapeId>(motif);
  result.phraseLaw = static_cast<PhraseEvolutionLawId>(phraseChoice >> 4u);
  result.phraseBars = static_cast<uint8_t>(phraseChoice & 0x0Fu);
  result.status = GenerationCompositionStatus::Ok;
  return result;
}

const char* phraseEvolutionLawName(PhraseEvolutionLawId law) {
  switch (law) {
    case PhraseEvolutionLawId::Loop: return "LOOP";
    case PhraseEvolutionLawId::RepeatReply: return "REPEAT/REPLY";
    case PhraseEvolutionLawId::DevelopReturn: return "DEVELOP/RETURN";
    case PhraseEvolutionLawId::SparseDrift: return "SPARSE DRIFT";
    case PhraseEvolutionLawId::Count: break;
  }
  return "INVALID";
}

}  // namespace GroovePuterRhythm
