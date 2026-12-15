#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE39_SYNTHS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE39_SYNTHS_H
// Genre-lab recipe 39 ("Corpus+" of generative mode 8): the drums of Corpus 33 (same press,
// same drums) and bass + Synth B from the cell tables below, approved by the user on 2026-12-10
// (docs/design/2026-12-10-genre-lab-synths-ukg-chip.md, with the measurement).
//
// Bass: follows the root of every chord (the first note of the bar and the first note under a
// new chord root play the root); the cell is drawn among those allowed for the kick family of
// the bar (rock / four on the floor / half-time). Synth B: an arpeggio or a hook over the chord
// of the step. Steps are 0-based (UI = step + 1).

#include <cstdint>

#include "genre_lab_cell_synths.h"

namespace GenreIdiom {
namespace genre_lab {
namespace recipe39 {

using cells::Cell;
using cells::Note;
using cells::Register;
using namespace cells;  // tone and flag names

constexpr Register kBassRegister{36, 55};
constexpr Register kLeadRegister{60, 84};

// Kick families of Corpus 33, read back from the kick of the bar.
enum : uint8_t { kRock = 0, kFour = 1, kHalf = 2 };
constexpr uint8_t kRockBit = 1u << kRock, kFourBit = 1u << kFour, kHalfBit = 1u << kHalf;
inline uint8_t familyOf(uint16_t kick) {
  if ((kick >> 4 & 1u) && (kick >> 12 & 1u)) return kFour;  // UI 5 and 13
  if (!(kick >> 8 & 1u)) return kHalf;                      // no UI 9
  return kRock;
}

// ---- Bass cells (UI steps in the comments).
// C-B1 octave eighths: 1 3 5 .. 15 = R 8 R 8 ..
inline constexpr Note kB1[] = {{0, 1, kRoot, 100, kAccent}, {2, 1, kOctave, 80, 0},
                               {4, 1, kRoot, 96, 0},        {6, 1, kOctave, 80, 0},
                               {8, 1, kRoot, 98, 0},        {10, 1, kOctave, 80, 0},
                               {12, 1, kRoot, 96, 0},       {14, 1, kOctave, 80, 0}};
// C-B2 gallop: 1 . 3 . 4 . 9 . 11 . 12 = R R 5 R R 5
inline constexpr Note kB2[] = {{0, 1, kRoot, 100, kAccent}, {2, 1, kRoot, 86, 0},
                               {3, 1, kFifth, 84, 0},       {8, 1, kRoot, 98, kAccent},
                               {10, 1, kRoot, 86, 0},       {11, 1, kFifth, 84, 0}};
// C-B3 walking quarters: 1 . 5 . 9 . 13 (3 each) = R b3 5 approach
inline constexpr Note kB3[] = {{0, 3, kRoot, 100, kAccent}, {4, 3, kThird, 90, 0},
                               {8, 3, kFifth, 94, 0},       {12, 3, kApproach, 90, 0}};
// C-B4 sixteenth drive: 1 3 4 5 7 9 11 12 13 15 = R R 8 R 8 R R 8 R 8
inline constexpr Note kB4[] = {{0, 1, kRoot, 100, kAccent}, {2, 1, kRoot, 84, 0},
                               {3, 1, kOctave, 78, 0},      {4, 1, kRoot, 96, 0},
                               {6, 1, kOctave, 80, 0},      {8, 1, kRoot, 98, 0},
                               {10, 1, kRoot, 84, 0},       {11, 1, kOctave, 78, 0},
                               {12, 1, kRoot, 96, 0},       {14, 1, kOctave, 80, 0}};
// C-B5 half-time: 1(4) R . 8 fifth . 11(3) R . 15 approach
inline constexpr Note kB5[] = {{0, 4, kRoot, 100, kAccent}, {7, 1, kFifth, 84, 0},
                               {10, 3, kRoot, 96, 0},       {14, 1, kApproach, 86, 0}};

#define GP_CELL1(n) {n, n, n, n}, {sizeof(n) / sizeof(n[0]), sizeof(n) / sizeof(n[0]), \
                                   sizeof(n) / sizeof(n[0]), sizeof(n) / sizeof(n[0])}
inline constexpr Cell kBassCells[] = {
    {GP_CELL1(kB1), 30, kRockBit | kFourBit},
    {GP_CELL1(kB2), 20, kRockBit},
    {GP_CELL1(kB3), 20, kRockBit | kFourBit | kHalfBit},
    {GP_CELL1(kB4), 15, kFourBit},
    {GP_CELL1(kB5), 15, kHalfBit},
};
// LIVELY: gallop, sixteenth drive, half-time, plus the walking bass for every kick family, so
// every family has two cells (one alone never changes, two are dealt as pairs with three leads).
inline constexpr Cell kBassLively[] = {
    {GP_CELL1(kB2), 30, kRockBit},
    {GP_CELL1(kB4), 30, kFourBit},
    {GP_CELL1(kB5), 20, kHalfBit},
    {GP_CELL1(kB3), 20, kRockBit | kFourBit | kHalfBit},
};
constexpr uint8_t kBassCanonical = 0;  // kBassCells[0] = P1 NORMAL: C-B1
constexpr uint8_t kBassCalm = 2;  // kBassCells[2] = CALM: C-B3
constexpr uint8_t kBassCanonicalHalf = 4;  // kBassCells[4] = P1 NORMAL, half-time kick: C-B5

// ---- Synth B cells.
// C-S1 up arpeggio in sixteenths: R b3 5 8 on every beat.
inline constexpr Note kS1[] = {
    {0, 1, kRoot, 86, 0},  {1, 1, kThird, 70, 0},  {2, 1, kFifth, 74, 0},  {3, 1, kOctave, 80, 0},
    {4, 1, kRoot, 84, 0},  {5, 1, kThird, 70, 0},  {6, 1, kFifth, 74, 0},  {7, 1, kOctave, 80, 0},
    {8, 1, kRoot, 84, 0},  {9, 1, kThird, 70, 0},  {10, 1, kFifth, 74, 0}, {11, 1, kOctave, 80, 0},
    {12, 1, kRoot, 84, 0}, {13, 1, kThird, 70, 0}, {14, 1, kFifth, 74, 0}, {15, 1, kOctave, 80, 0}};
// C-S2 up-down arpeggio: R b3 5 8 5 b3 ..
inline constexpr Note kS2[] = {
    {0, 1, kRoot, 86, 0},  {1, 1, kThird, 70, 0},  {2, 1, kFifth, 74, 0},   {3, 1, kOctave, 82, 0},
    {4, 1, kFifth, 72, 0}, {5, 1, kThird, 70, 0},  {6, 1, kRoot, 84, 0},    {7, 1, kThird, 70, 0},
    {8, 1, kFifth, 74, 0}, {9, 1, kOctave, 82, 0}, {10, 1, kFifth, 72, 0},  {11, 1, kThird, 70, 0},
    {12, 1, kRoot, 84, 0}, {13, 1, kThird, 70, 0}, {14, 1, kFifth, 74, 0},  {15, 1, kOctave, 82, 0}};
// C-S3 hook: 1 . 4 . 7 . 9 . 11 . 13(3); A rises to 5, A' to 8, B falls to the root.
inline constexpr Note kS3a[] = {{0, 2, kFifth, 92, kAccent}, {3, 2, kThird, 84, 0},
                                {6, 1, kSecond, 78, 0},       {8, 2, kRoot, 86, 0},
                                {10, 1, kThird, 82, 0},       {12, 3, kFifth, 90, 0}};
inline constexpr Note kS3b[] = {{0, 2, kFifth, 92, kAccent}, {3, 2, kThird, 84, 0},
                                {6, 1, kSecond, 78, 0},       {8, 2, kRoot, 86, 0},
                                {10, 1, kThird, 82, 0},       {12, 3, kOctave, 94, kAccent}};
inline constexpr Note kS3c[] = {{0, 2, kOctave, 92, kAccent}, {3, 2, kSeventh, 84, 0},
                                {6, 1, kFifth, 80, 0},         {8, 2, kThird, 84, 0},
                                {10, 1, kSecond, 78, 0},       {12, 3, kRoot, 92, kAccent}};
// C-S4 arpeggio then hold: 1..8 R b3 5 8 twice, 9(4) 8, 13(4) 5
inline constexpr Note kS4[] = {
    {0, 1, kRoot, 86, 0}, {1, 1, kThird, 70, 0}, {2, 1, kFifth, 74, 0}, {3, 1, kOctave, 80, 0},
    {4, 1, kRoot, 84, 0}, {5, 1, kThird, 70, 0}, {6, 1, kFifth, 74, 0}, {7, 1, kOctave, 80, 0},
    {8, 4, kOctave, 92, kAccent}, {12, 4, kFifth, 86, 0}};
// C-S5 octave ping: 3 . 7 . 11 . 15 = 5 8 5 8
inline constexpr Note kS5[] = {{2, 1, kFifth, 82, 0}, {6, 1, kOctave, 86, 0},
                               {10, 1, kFifth, 82, 0}, {14, 1, kOctave, 86, 0}};

constexpr uint8_t kCount3a = sizeof(kS3a) / sizeof(kS3a[0]);
inline constexpr Cell kLeadCells[] = {
    {GP_CELL1(kS1), 20, 0xFF},
    {GP_CELL1(kS2), 15, 0xFF},
    {{kS3a, kS3b, kS3a, kS3c}, {kCount3a, kCount3a, kCount3a, kCount3a}, 30, 0xFF},
    {GP_CELL1(kS4), 20, 0xFF},
    {GP_CELL1(kS5), 15, 0xFF},
};
// LIVELY: hook, arpeggio then hold, both sixteenth arpeggios (a two-cell deck would alternate
// A/B from press to press; four cells give eight pairs per kick family).
inline constexpr Cell kLeadLively[] = {
    {{kS3a, kS3b, kS3a, kS3c}, {kCount3a, kCount3a, kCount3a, kCount3a}, 40, 0xFF},
    {GP_CELL1(kS4), 30, 0xFF},
    {GP_CELL1(kS2), 15, 0xFF},
    {GP_CELL1(kS1), 15, 0xFF},
};
#undef GP_CELL1

// ---- Which pair a press plays. The kick family changes from press to press, so the place in the
// order may not depend on it: the order names bass slots, and each family fills every slot with a
// cell it allows ({rock, four, half} x slot -> index in the bass table).
// NORMAL: slots 0 and 1 are the figures of the family, slot 2 the walking bass. Half-time has
// only two cells, so C-B5 fills both of its slots; the same Synth B cell comes back on slots 0
// and 1 seven presses apart, so even then eight presses hold at least seven different pairs.
inline constexpr uint8_t kNormalSlots[3][3] = {{0, 1, 2}, {0, 3, 2}, {4, 4, 2}};
inline constexpr cells::Pair kNormalOrder[] = {
    {0, 0}, {2, 1}, {0, 2}, {0, 3}, {1, 0}, {1, 4}, {2, 2}, {2, 0},
    {1, 3}, {1, 1}, {2, 4}, {1, 2}, {0, 4}, {0, 1}, {2, 3}};
// LIVELY: slot 0 is the figure of the family, slot 1 the walking bass.
// Both orders are laid out so that takes two presses apart are no more alike than neighbours,
// counting the notes the cells share (C-S1, C-S2 and C-S4 begin alike): no hidden A/B.
inline constexpr uint8_t kLivelySlots[3][2] = {{0, 3}, {1, 3}, {2, 3}};
inline constexpr cells::Pair kLivelyOrder[] = {
    {0, 0}, {0, 2}, {0, 1}, {1, 2}, {0, 3}, {1, 1}, {1, 3}, {1, 0}};
constexpr uint8_t kLeadCanonical = 0;  // kLeadCells[0] = P1 NORMAL: C-S1
constexpr uint8_t kLeadCalm = 4;  // kLeadCells[4] = CALM: C-S5

template <unsigned N>
constexpr bool cellsValid(const Cell (&table)[N], bool bass) {
  for (unsigned i = 0; i < N; ++i) {
    for (unsigned r = 0; r < 4; ++r) {
      if (table[i].counts[r] == 0) return false;
      // The bass of every cell starts on the downbeat with the root.
      if (bass && (table[i].notes[r][0].step != 0 || table[i].notes[r][0].tone != kRoot))
        return false;
      for (unsigned k = 0; k < table[i].counts[r]; ++k) {
        const Note& n = table[i].notes[r][k];
        if (n.step > 15 || n.len == 0 || n.tone >= kToneCount) return false;
        if (k > 0 && table[i].notes[r][k - 1].step >= n.step) return false;  // step order
      }
    }
  }
  return true;
}
template <unsigned N>
constexpr bool everyFamilyCovered(const Cell (&table)[N]) {
  uint8_t covered = 0;
  for (unsigned i = 0; i < N; ++i) covered = static_cast<uint8_t>(covered | table[i].familyMask);
  return (covered & (kRockBit | kFourBit | kHalfBit)) == (kRockBit | kFourBit | kHalfBit);
}
static_assert(cells::weightSum(kBassCells) == 100 && cells::weightSum(kBassLively) == 100 &&
                  cells::weightSum(kLeadCells) == 100 && cells::weightSum(kLeadLively) == 100,
              "cell weights are percentages");
static_assert(cellsValid(kBassCells, true) && cellsValid(kBassLively, true),
              "bass cells: steps in order, the root on the downbeat");
static_assert(cellsValid(kLeadCells, false) && cellsValid(kLeadLively, false), "lead cells");
template <unsigned N, unsigned S>
constexpr bool slotsFitTheFamilies(const Cell (&table)[N], const uint8_t (&slots)[3][S]) {
  for (unsigned f = 0; f < 3; ++f)
    for (unsigned s = 0; s < S; ++s)
      if (slots[f][s] >= N || !(table[slots[f][s]].familyMask >> f & 1u)) return false;
  return true;
}
static_assert(slotsFitTheFamilies(kBassCells, kNormalSlots) &&
                  slotsFitTheFamilies(kBassLively, kLivelySlots),
              "every slot holds a bass cell its kick family allows");
static_assert(cells::everyPairOnce(kNormalOrder, 3, sizeof(kLeadCells) / sizeof(kLeadCells[0])) &&
                  cells::worstRepeats(kNormalOrder, kNormalSlots) <= 1,
              "NORMAL: at least seven different pairs in eight presses, whatever the kicks");
static_assert(cells::everyPairOnce(kLivelyOrder, 2, sizeof(kLeadLively) / sizeof(kLeadLively[0])) &&
                  cells::worstRepeats(kLivelyOrder, kLivelySlots) == 0,
              "LIVELY: eight different pairs in eight presses, whatever the kicks");
static_assert(everyFamilyCovered(kBassCells) && everyFamilyCovered(kBassLively),
              "every kick family has a bass cell");

}  // namespace recipe39

// Writes Corpus 33 drums (when this G replaces them), then bass and Synth B of one bar.
inline void applyRecipe39Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums) {
  namespace r = recipe39;
  uint16_t kick = request.keptKickMask;
  if (drums != nullptr) {
    applyRecipe33Drums(request, *drums);
    if (!request.kickFromKept) kick = cells::kickMaskOf(*drums);
  }
  const uint8_t family = r::familyOf(kick);
  const bool calm = request.liveliness == 0;
  const bool lively = request.liveliness == 2;
  const bool canonical = request.level == 0 && !calm && !lively;  // P1 at NORMAL

  // CALM and P1 NORMAL play their fixed cells (under a half-time kick the canonical octave
  // eighths give way to the half-time cell C-B5, also fixed); otherwise each press
  // takes the next (bass, Synth B) pair of its order, the bass from the cells of the kick family.
  auto allowed = [&](const cells::Cell& cell) { return (cell.familyMask >> family & 1u) != 0; };
  const cells::Cell* bassCell = &r::kBassCells[canonical ? r::kBassCanonical : r::kBassCalm];
  const cells::Cell* leadCell = &r::kLeadCells[canonical ? r::kLeadCanonical : r::kLeadCalm];
  if (lively) {
    const cells::Pair& pair = cells::fixedPair(r::kLivelyOrder, request.press);
    bassCell = &r::kBassLively[r::kLivelySlots[family][pair.slot]];
    leadCell = &r::kLeadLively[pair.lead];
  } else if (!calm && !canonical) {
    const cells::Pair& pair = cells::fixedPair(r::kNormalOrder, request.press);
    bassCell = &r::kBassCells[r::kNormalSlots[family][pair.slot]];
    leadCell = &r::kLeadCells[pair.lead];
  } else if (!allowed(*bassCell)) {
    bassCell = &r::kBassCells[r::kBassCanonicalHalf];
  }
  const uint8_t role = cells::roleOf(request);
  cells::writePart(request, bassCell->notes[role], bassCell->counts[role], true, r::kBassRegister,
                   0, 0, 0, true, bass);
  cells::writePart(request, leadCell->notes[role], leadCell->counts[role], false, r::kLeadRegister,
                   0, 0, 0, false, lead);
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE39_SYNTHS_H
