#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE41_SYNTHS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE41_SYNTHS_H
// Genre-lab recipe 41 ("Corpus+"): the drums of Corpus 31 (same press), bass and a Synth B
// line of few, low notes with silence in every phrase.
// Tables only; the writer is genre_lab_motif.h. Steps are 0-based (UI = step + 1).
// Plan: docs/superpowers/plans/2026-12-11-lofi-corpus-plus.md

#include "genre_lab_motif.h"

namespace GenreIdiom {
namespace genre_lab {
namespace recipe41 {

inline constexpr cells::Note kB1[] = {
    {0, 9, cells::kRoot, 102, 0}};
inline constexpr cells::Note kB2[] = {
    {0, 6, cells::kRoot, 102, 0}, {10, 3, cells::kRoot, 96, 0}};
inline constexpr cells::Note kB3[] = {
    {0, 3, cells::kRoot, 102, 0}, {7, 3, cells::kFifth, 86, 0}};
inline constexpr cells::Note kB4[] = {
    {0, 4, cells::kRoot, 102, 0}, {9, 4, cells::kRoot, 96, 0},
    {motif::kApproachStep, 2, cells::kNextRootApproach, 86, 0}};
inline constexpr motif::BassCell kBass[] = {{kB1, 1}, {kB2, 2}, {kB3, 2}, {kB4, 3}};
inline constexpr motif::Rhythm kPhrases[] = {
    {{{3, 5}, {11, 3}}, 2},
    {{{6, 2}, {9, 5}}, 2},
    {{{2, 3}, {7, 6}}, 2},
    {{{5, 2}, {9, 1}, {10, 5}}, 3},
    {{{1, 4}, {13, 3}}, 2},
};
inline constexpr motif::Rhythm kAnswers[] = {
    {{{11, 5}}, 1},
    {{{7, 6}}, 1},
    {{{9, 1}, {10, 5}}, 2},
};
inline constexpr motif::Rhythm kCadences[] = {
    {{{6, 9}}, 1},
    {{{3, 2}, {7, 7}}, 2},
    {{{10, 6}}, 1},
};
inline constexpr motif::Contour kContours[] = {
    {0, -1, -1, 1},
    {1, -1, -1, 0},
    {0, 1, -2, 1},
    {1, -2, 1, -1},
    {0, -1, 1, -2},
    {-1, 2, -1, -1},
};

inline constexpr motif::Style kStyle{
    /*bassRegister=*/{33, 48},
    /*leadRegister=*/{55, 74},
    /*home=*/62,
    motif::Form::Song,
    /*leadOverBass=*/false,
    /*bassForbidden=*/0x1010,
    kBass, sizeof(kBass) / sizeof(kBass[0]),
    kPhrases, sizeof(kPhrases) / sizeof(kPhrases[0]),
    /*livelyPhrases=*/{1, 2, 3},
    kAnswers, sizeof(kAnswers) / sizeof(kAnswers[0]),
    kCadences, sizeof(kCadences) / sizeof(kCadences[0]),
    kContours,
    /*breath=*/{motif::kAnyBreath, motif::kAnyBreath,
                motif::kAnyBreath, motif::kAnyBreath},
    /*breathLively=*/{motif::kAnyBreath, motif::kAnyBreath,
                motif::kAnyBreath, motif::kAnyBreath},
    /*guide=*/{{{1, 6}, {9, 6}}, 2},
    /*mixedGuide=*/{1, 5},
};
static_assert(motif::rhythmsValid(kPhrases) && motif::rhythmsValid(kAnswers) &&
                  motif::rhythmsValid(kCadences) && motif::cadencesLeaveRoom(kCadences),
              "notes in step order, inside the bar");
static_assert(sizeof(kContours) / sizeof(kContours[0]) == motif::kContourCount, "contour deck");

}  // namespace recipe41

inline void applyRecipe41Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums) {
  if (drums != nullptr) applyRecipe31Drums(request, *drums);
  motif::apply(request, recipe41::kStyle, bass, lead);
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE41_SYNTHS_H
