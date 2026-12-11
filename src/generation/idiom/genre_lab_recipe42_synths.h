#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE42_SYNTHS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE42_SYNTHS_H
// Genre-lab recipe 42 ("Corpus+"): the drums of Corpus 34 (same press), bass and a Synth B
// loop: the phrase three times, then the cadence.
// Tables only; the writer is genre_lab_motif.h. Steps are 0-based (UI = step + 1).
// Plan: docs/superpowers/plans/2026-12-11-lofi-corpus-plus.md

#include "genre_lab_motif.h"

namespace GenreIdiom {
namespace genre_lab {
namespace recipe42 {

inline constexpr cells::Note kB1[] = {
    {0, 4, cells::kRoot, 102, 0}, {8, 1, cells::kSeventh, 86, 0}, {10, 3, cells::kRoot, 96, 0}};
inline constexpr cells::Note kB2[] = {
    {0, 2, cells::kRoot, 102, 0}, {7, 1, cells::kOctave, 86, 0}, {10, 3, cells::kRoot, 96, 0}};
inline constexpr cells::Note kB3[] = {
    {0, 3, cells::kRoot, 102, 0}, {6, 1, cells::kFifth, 86, 0}, {10, 2, cells::kRoot, 96, 0},
    {motif::kApproachStep, 2, cells::kNextRootApproach, 86, 0}};
inline constexpr cells::Note kB4[] = {
    {0, 2, cells::kRoot, 102, 0}, {3, 1, cells::kRoot, 96, 0}, {10, 4, cells::kRoot, 96, 0}};
inline constexpr motif::BassCell kBass[] = {{kB1, 3}, {kB2, 3}, {kB3, 4}, {kB4, 3}};
inline constexpr motif::Rhythm kPhrases[] = {
    {{{2, 1}, {3, 2}, {7, 1}, {10, 3}}, 4},
    {{{5, 1}, {6, 2}, {11, 2}}, 3},
    {{{1, 1}, {3, 2}, {9, 2}, {14, 1}}, 4},
    {{{6, 1}, {7, 2}, {13, 2}}, 3},
    {{{3, 1}, {5, 3}, {11, 1}, {12, 2}}, 4},
};
inline constexpr motif::Rhythm kAnswers[] = {
    {{{9, 1}, {10, 3}}, 2},
    {{{6, 1}, {11, 3}}, 2},
    {{{13, 3}}, 1},
};
inline constexpr motif::Rhythm kCadences[] = {
    {{{2, 1}, {3, 5}}, 2},
    {{{6, 1}, {7, 5}}, 2},
    {{{5, 6}}, 1},
};
inline constexpr motif::Contour kContours[] = {
    {0, 1, -1, 0},
    {1, -1, 0, -1},
    {0, 0, 1, -1},
    {-1, 1, 0, 1},
    {0, 2, -2, 0},
    {1, 0, -1, -1},
};

inline constexpr motif::Style kStyle{
    /*bassRegister=*/{33, 48},
    /*leadRegister=*/{60, 77},
    /*home=*/67,
    motif::Form::Loop,
    /*leadOverBass=*/false,
    /*bassForbidden=*/0x1010,
    kBass, sizeof(kBass) / sizeof(kBass[0]),
    kPhrases, sizeof(kPhrases) / sizeof(kPhrases[0]),
    /*livelyPhrases=*/{0, 2, 4},
    kAnswers, sizeof(kAnswers) / sizeof(kAnswers[0]),
    kCadences, sizeof(kCadences) / sizeof(kCadences[0]),
    kContours,
    /*breath=*/{motif::kNoBreath, motif::kShortReturn,
                motif::kNoBreath, motif::kEarlyCadence},
    /*breathLively=*/{motif::kNoBreath, motif::kNoBreath,
                motif::kNoBreath, motif::kShortReturn},
    /*guide=*/{{{1, 6}, {9, 6}}, 2},
    /*mixedGuide=*/{1, 5},
};
static_assert(motif::rhythmsValid(kPhrases) && motif::rhythmsValid(kAnswers) &&
                  motif::rhythmsValid(kCadences) && motif::cadencesLeaveRoom(kCadences),
              "notes in step order, inside the bar");
static_assert(sizeof(kContours) / sizeof(kContours[0]) == motif::kContourCount, "contour deck");

}  // namespace recipe42

inline void applyRecipe42Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums) {
  if (drums != nullptr) applyRecipe34Drums(request, *drums);
  motif::apply(request, recipe42::kStyle, bass, lead);
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE42_SYNTHS_H
