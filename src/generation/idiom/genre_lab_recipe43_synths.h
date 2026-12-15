#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE43_SYNTHS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE43_SYNTHS_H
// Genre-lab recipe 43 ("Corpus+"): the drums of Corpus 29 (same press), bass and a Synth B
// long singing line over a bass of eighths.
// Tables only; the writer is genre_lab_motif.h. Steps are 0-based (UI = step + 1).
// Plan: docs/superpowers/plans/2026-12-11-lofi-corpus-plus.md

#include "genre_lab_motif.h"

namespace GenreIdiom {
namespace genre_lab {
namespace recipe43 {

inline constexpr cells::Note kB1[] = {
    {0, 1, cells::kRoot, 102, 0}, {2, 1, cells::kRoot, 96, 0}, {4, 1, cells::kRoot, 96, 0},
    {6, 1, cells::kRoot, 96, 0}, {8, 1, cells::kFifth, 86, 0}, {10, 1, cells::kRoot, 96, 0},
    {12, 1, cells::kOctave, 86, 0}, {14, 1, cells::kRoot, 96, 0}};
inline constexpr cells::Note kB2[] = {
    {0, 1, cells::kRoot, 102, 0}, {2, 1, cells::kRoot, 96, 0}, {4, 1, cells::kOctave, 86, 0},
    {6, 1, cells::kRoot, 96, 0}, {8, 1, cells::kRoot, 96, 0}, {10, 1, cells::kRoot, 96, 0},
    {12, 1, cells::kOctave, 86, 0}, {14, 1, cells::kRoot, 96, 0}};
inline constexpr cells::Note kB3[] = {
    {0, 1, cells::kRoot, 102, 0}, {2, 1, cells::kRoot, 96, 0}, {4, 1, cells::kOctave, 86, 0},
    {6, 1, cells::kRoot, 96, 0}, {8, 1, cells::kRoot, 96, 0}, {10, 1, cells::kFifth, 86, 0},
    {12, 1, cells::kOctave, 86, 0}, {motif::kApproachStep, 1, cells::kNextRootApproach, 86, 0}};
inline constexpr cells::Note kB4[] = {
    {0, 1, cells::kRoot, 102, 0}, {2, 1, cells::kOctave, 86, 0}, {4, 1, cells::kRoot, 96, 0},
    {6, 1, cells::kOctave, 86, 0}, {8, 1, cells::kRoot, 96, 0}, {10, 1, cells::kOctave, 86, 0},
    {12, 1, cells::kRoot, 96, 0}, {14, 1, cells::kOctave, 86, 0}};
inline constexpr motif::BassCell kBass[] = {{kB1, 8}, {kB2, 8}, {kB3, 8}, {kB4, 8}};
inline constexpr motif::Rhythm kPhrases[] = {
    {{{0, 6}, {6, 2}, {8, 7}}, 3},
    {{{0, 4}, {4, 3}, {10, 6}}, 3},
    {{{2, 6}, {8, 3}, {12, 4}}, 3},
    {{{0, 3}, {3, 4}, {7, 1}, {8, 6}}, 4},
    {{{4, 4}, {8, 2}, {10, 5}}, 3},
};
inline constexpr motif::Rhythm kAnswers[] = {
    {{{0, 8}, {10, 5}}, 2},
    {{{4, 11}}, 1},
    {{{2, 3}, {6, 8}}, 2},
};
inline constexpr motif::Rhythm kCadences[] = {
    {{{0, 4}, {5, 10}}, 2},
    {{{0, 14}}, 1},
    {{{4, 3}, {7, 8}}, 2},
};
inline constexpr motif::Contour kContours[] = {
    {0, 1, 1, -1},
    {0, 2, -1, -1},
    {1, 1, -2, 1},
    {0, -1, 2, 1},
    {1, -1, 2, -1},
    {-1, 1, 1, 1},
};

inline constexpr motif::Style kStyle{
    /*bassRegister=*/{33, 48},
    /*leadRegister=*/{64, 84},
    /*home=*/72,
    motif::Form::Song,
    /*leadOverBass=*/true,
    /*bassForbidden=*/0,
    kBass, sizeof(kBass) / sizeof(kBass[0]),
    kPhrases, sizeof(kPhrases) / sizeof(kPhrases[0]),
    /*livelyPhrases=*/{1, 3, 4},
    kAnswers, sizeof(kAnswers) / sizeof(kAnswers[0]),
    kCadences, sizeof(kCadences) / sizeof(kCadences[0]),
    kContours,
    /*breath=*/{motif::kNoBreath, motif::kNoBreath,
                motif::kNoBreath, motif::kEarlyCadence},
    /*breathLively=*/{motif::kNoBreath, motif::kNoBreath,
                motif::kNoBreath, motif::kEarlyCadence},
    /*guide=*/{{{0, 8}, {8, 8}}, 2},
    /*mixedGuide=*/{0, 5},
};
static_assert(motif::rhythmsValid(kPhrases) && motif::rhythmsValid(kAnswers) &&
                  motif::rhythmsValid(kCadences) && motif::cadencesLeaveRoom(kCadences),
              "notes in step order, inside the bar");
static_assert(sizeof(kContours) / sizeof(kContours[0]) == motif::kContourCount, "contour deck");

}  // namespace recipe43

inline void applyRecipe43Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums) {
  if (drums != nullptr) applyRecipe29Drums(request, *drums);
  motif::apply(request, recipe43::kStyle, bass, lead);
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE43_SYNTHS_H
