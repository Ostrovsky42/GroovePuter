#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE40_SYNTHS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE40_SYNTHS_H
// Genre-lab recipe 40 ("Corpus+"): the drums of Corpus 37 (same press), bass and a Synth B
// line that remembers itself: phrase, answer, phrase, cadence.
// Tables only; the writer is genre_lab_motif.h. Steps are 0-based (UI = step + 1).
// Plan: docs/superpowers/plans/2026-12-11-lofi-corpus-plus.md

#include "genre_lab_motif.h"

namespace GenreIdiom {
namespace genre_lab {
namespace recipe40 {

inline constexpr cells::Note kB1[] = {
    {0, 4, cells::kRoot, 102, 0}, {10, 4, cells::kRoot, 96, 0}};
inline constexpr cells::Note kB2[] = {
    {0, 3, cells::kRoot, 102, 0}, {7, 2, cells::kFifth, 86, 0}, {10, 3, cells::kRoot, 96, 0}};
inline constexpr cells::Note kB3[] = {
    {0, 3, cells::kRoot, 102, 0}, {6, 1, cells::kOctave, 86, 0}, {10, 2, cells::kRoot, 96, 0},
    {motif::kApproachStep, 2, cells::kNextRootApproach, 86, 0}};
inline constexpr cells::Note kB4[] = {
    {0, 5, cells::kRoot, 102, 0}, {8, 1, cells::kFifth, 86, 0}, {10, 4, cells::kRoot, 96, 0}};
inline constexpr motif::BassCell kBass[] = {{kB1, 2}, {kB2, 3}, {kB3, 4}, {kB4, 3}};
inline constexpr motif::Rhythm kPhrases[] = {
    {{{2, 2}, {5, 1}, {6, 3}, {11, 3}}, 4},
    {{{3, 3}, {7, 2}, {9, 4}}, 3},
    {{{1, 2}, {6, 2}, {8, 1}, {9, 3}}, 4},
    {{{2, 1}, {3, 3}, {8, 2}, {14, 2}}, 4},
    {{{5, 3}, {9, 1}, {11, 4}}, 3},
};
inline constexpr motif::Rhythm kAnswers[] = {
    {{{6, 2}, {9, 5}}, 2},
    {{{7, 1}, {8, 2}, {11, 4}}, 3},
    {{{9, 2}, {13, 3}}, 2},
};
inline constexpr motif::Rhythm kCadences[] = {
    {{{2, 2}, {6, 6}}, 2},
    {{{3, 1}, {5, 2}, {8, 6}}, 3},
    {{{6, 8}}, 1},
};
inline constexpr motif::Contour kContours[] = {
    {0, 1, -1, -1},
    {1, -1, -1, 1},
    {0, -1, 2, -1},
    {-1, 1, 1, -1},
    {1, 0, -2, 1},
    {0, 2, -1, -1},
};

inline constexpr motif::Style kStyle{
    /*bassRegister=*/{33, 48},
    /*leadRegister=*/{60, 79},
    /*home=*/67,
    motif::Form::Song,
    /*leadOverBass=*/false,
    /*bassForbidden=*/0x1010,
    kBass, sizeof(kBass) / sizeof(kBass[0]),
    kPhrases, sizeof(kPhrases) / sizeof(kPhrases[0]),
    /*livelyPhrases=*/{0, 2, 3},
    kAnswers, sizeof(kAnswers) / sizeof(kAnswers[0]),
    kCadences, sizeof(kCadences) / sizeof(kCadences[0]),
    kContours,
    /*breath=*/{motif::kNoBreath, motif::kShortReturn,
                motif::kShortAnswer, motif::kEarlyCadence},
    /*breathLively=*/{motif::kNoBreath, motif::kNoBreath,
                motif::kNoBreath, motif::kAnyBreath},
    /*guide=*/{{{1, 6}, {9, 6}}, 2},
    /*mixedGuide=*/{1, 5},
};
static_assert(motif::rhythmsValid(kPhrases) && motif::rhythmsValid(kAnswers) &&
                  motif::rhythmsValid(kCadences) && motif::cadencesLeaveRoom(kCadences),
              "notes in step order, inside the bar");
static_assert(sizeof(kContours) / sizeof(kContours[0]) == motif::kContourCount, "contour deck");

}  // namespace recipe40

inline void applyRecipe40Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums) {
  if (drums != nullptr) applyRecipe37Drums(request, *drums);
  motif::apply(request, recipe40::kStyle, bass, lead);
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE40_SYNTHS_H
