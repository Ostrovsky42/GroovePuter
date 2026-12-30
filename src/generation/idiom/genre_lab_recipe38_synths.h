#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE38_SYNTHS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE38_SYNTHS_H
// Genre-lab recipe 38 ("Corpus+" of generative mode 13): the drums of Corpus 36 (same press,
// same drums) and bass + Synth B from the cell tables below, approved by the user on 2026-12-10
// (docs/design/2026-12-10-genre-lab-synths-ukg-chip.md, with the measurement).
//
// Bass: a note on every kick of the bar (kick lock) plus an answer cell; never on UI 5 or 13
// (the backbeat). Synth B: short colour tones (b3, b7, 9) of the step's chord, never on a step
// where the bass attacks. Steps are 0-based (UI = step + 1).

#include <cstdint>

#include "genre_lab_cell_synths.h"

namespace GenreIdiom {
namespace genre_lab {
namespace recipe38 {

using cells::Cell;
using cells::Note;
using cells::Register;
using namespace cells;  // tone and flag names

constexpr uint16_t kBassForbidden = 0x1010;  // UI 5, 13
constexpr Register kBassRegister{33, 48};
constexpr Register kLeadRegister{60, 79};
constexpr uint8_t kKickLockVelocity = 100;

// ---- Bass answer cells (UI steps in the comments).
// U-B1 2-step anchor: 1(3) R . 8 octave ghost . 11(2) R . 15 approach
inline constexpr Note kB1[] = {{0, 3, kRoot, 108, kAccent}, {7, 1, kOctave, 70, 0},
                               {10, 2, kRoot, 108, kAccent}, {14, 1, kApproach, 86, 0}};
// U-B2 bounce: 1(2) R . 3 octave . 7 fifth . 11(2) R slide . 12 octave
inline constexpr Note kB2[] = {{0, 2, kRoot, 108, kAccent}, {2, 1, kOctave, 88, 0},
                               {6, 1, kFifth, 88, 0}, {10, 2, kRoot, 108, kAccent | kSlide},
                               {11, 1, kOctave, 90, 0}};
// U-B3 skippy: 1 R . 4 R . 7(2) b7 . 11 R . 14 fifth . 16 approach
inline constexpr Note kB3[] = {{0, 1, kRoot, 108, kAccent}, {3, 1, kRoot, 90, 0},
                               {6, 2, kSeventh, 88, 0},     {10, 1, kRoot, 108, kAccent},
                               {13, 1, kFifth, 86, 0},      {15, 1, kApproach, 86, 0}};
// U-B4 long sub: 1(4) R . 11(4) R
inline constexpr Note kB4[] = {{0, 4, kRoot, 108, kAccent}, {10, 4, kRoot, 104, kAccent}};
// U-B5 push: 1(2) R . 7 fifth . 10 b7 . 11(2) R . 15(2) approach
inline constexpr Note kB5[] = {{0, 2, kRoot, 108, kAccent}, {6, 1, kFifth, 88, 0},
                               {9, 1, kSeventh, 86, 0},     {10, 2, kRoot, 108, kAccent},
                               {14, 2, kApproach, 90, 0}};

#define GP_CELL1(n) {n, n, n, n}, {sizeof(n) / sizeof(n[0]), sizeof(n) / sizeof(n[0]), \
                                   sizeof(n) / sizeof(n[0]), sizeof(n) / sizeof(n[0])}
inline constexpr Cell kBassCells[] = {
    {GP_CELL1(kB1), 30, 0xFF}, {GP_CELL1(kB2), 25, 0xFF}, {GP_CELL1(kB3), 20, 0xFF},
    {GP_CELL1(kB4), 15, 0xFF}, {GP_CELL1(kB5), 10, 0xFF},
};
// LIVELY: bounce, skippy and push only.
inline constexpr Cell kBassLively[] = {
    {GP_CELL1(kB2), 40, 0xFF}, {GP_CELL1(kB3), 35, 0xFF}, {GP_CELL1(kB5), 25, 0xFF},
};
constexpr uint8_t kBassCanonical = 0;  // kBassCells[0] = P1 NORMAL: U-B1
constexpr uint8_t kBassCalm = 3;  // kBassCells[3] = CALM: U-B4

// ---- Synth B cells.
// U-S1 2-step stab: 3 . 6 . 10 . 14 = b7 . b3 . 9 . b3
inline constexpr Note kS1[] = {{2, 1, kSeventh, 84, 0}, {5, 1, kThird, 80, 0},
                               {9, 1, kNinth, 84, 0},   {13, 1, kThird, 80, 0}};
// U-S2 call and answer: bar A 3 . 4 = b3 b7; bar B 14 . 15 . 16 = 5 b7 8
inline constexpr Note kS2a[] = {{2, 1, kThird, 86, 0}, {3, 1, kSeventh, 82, 0}};
inline constexpr Note kS2b[] = {{13, 1, kFifth, 80, 0}, {14, 1, kSeventh, 84, 0},
                                {15, 1, kOctave, 88, kAccent}};
// U-S3 pad pulse: 1(4) 9th quiet . 9(2) b7
inline constexpr Note kS3[] = {{0, 4, kNinth, 64, 0}, {8, 2, kSeventh, 70, 0}};
// U-S4 vocal chop: 3 . 4 . 7 . 10 . 12 = b3 4 5 b7 5
inline constexpr Note kS4[] = {{2, 1, kThird, 84, 0}, {3, 1, kFourth, 78, 0},
                               {6, 1, kFifth, 84, 0}, {9, 1, kSeventh, 82, 0},
                               {11, 1, kFifth, 80, 0}};

#define GP_CELL_AB(a, b) {a, b, a, b}, {sizeof(a) / sizeof(a[0]), sizeof(b) / sizeof(b[0]), \
                                         sizeof(a) / sizeof(a[0]), sizeof(b) / sizeof(b[0])}
inline constexpr Cell kLeadCells[] = {
    {GP_CELL1(kS1), 35, 0xFF}, {GP_CELL_AB(kS2a, kS2b), 25, 0xFF},
    {GP_CELL1(kS3), 20, 0xFF}, {GP_CELL1(kS4), 20, 0xFF},
};
// LIVELY: call and answer, vocal chop and the 2-step stab (three cells: a two-cell deck would
// alternate A/B from press to press).
inline constexpr Cell kLeadLively[] = {
    {GP_CELL_AB(kS2a, kS2b), 40, 0xFF}, {GP_CELL1(kS4), 40, 0xFF}, {GP_CELL1(kS1), 20, 0xFF},
};
#undef GP_CELL1
#undef GP_CELL_AB
// LIVELY plays its nine pairs in this order: {kBassLively, kLeadLively}. No pair repeats within
// nine presses, neither part keeps one cell for three presses, and no distance between presses
// (two least of all) matches more often than its neighbours.
inline constexpr cells::Pair kLivelyOrder[] = {
    {0, 0}, {0, 1}, {1, 0}, {0, 2}, {2, 1}, {1, 1}, {1, 2}, {2, 2}, {2, 0}};
inline constexpr uint8_t kLivelySlots[1][3] = {{0, 1, 2}};
constexpr uint8_t kLeadCanonical = 0;  // kLeadCells[0] = P1 NORMAL: U-S1
constexpr uint8_t kLeadCalm = 2;  // kLeadCells[2] = CALM: U-S3

template <unsigned N>
constexpr bool cellsValid(const Cell (&table)[N], bool bass) {
  for (unsigned i = 0; i < N; ++i) {
    for (unsigned r = 0; r < 4; ++r) {
      for (unsigned k = 0; k < table[i].counts[r]; ++k) {
        const Note& n = table[i].notes[r][k];
        if (n.step > 15 || n.len == 0 || n.tone >= kToneCount) return false;
        if (bass && (kBassForbidden >> n.step & 1u)) return false;
        if (k > 0 && table[i].notes[r][k - 1].step >= n.step) return false;  // step order
      }
    }
  }
  return true;
}
static_assert(weightSum(kBassCells) == 100 && weightSum(kBassLively) == 100 &&
                  weightSum(kLeadCells) == 100 && weightSum(kLeadLively) == 100,
              "cell weights are percentages");
static_assert(cellsValid(kBassCells, true) && cellsValid(kBassLively, true),
              "bass cells: steps in order, never on UI 5 or 13");
static_assert(cellsValid(kLeadCells, false) && cellsValid(kLeadLively, false), "lead cells");
static_assert(cells::everyPairOnce(kLivelyOrder, sizeof(kBassLively) / sizeof(kBassLively[0]),
                                   sizeof(kLeadLively) / sizeof(kLeadLively[0])) &&
                  cells::worstRepeats(kLivelyOrder, kLivelySlots) == 0,
              "LIVELY: eight presses in a row are eight different pairs");

}  // namespace recipe38

// Writes Corpus 36 drums (when this G replaces them), then bass and Synth B of one bar.
inline void applyRecipe38Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums) {
  namespace r = recipe38;
  enum : uint32_t { kTagCells = 381 };
  uint16_t kick = request.keptKickMask;
  if (drums != nullptr) {
    applyRecipe36Drums(request, *drums);
    if (!request.kickFromKept) kick = cells::kickMaskOf(*drums);
  }
  const bool calm = request.liveliness == 0;
  const bool lively = request.liveliness == 2;
  const bool canonical = request.level == 0 && !calm && !lively;  // P1 at NORMAL

  // CALM and P1 NORMAL play their fixed cells; otherwise each press takes the next
  // (bass, Synth B) pair of its deck.
  const cells::Cell* bassCell = &r::kBassCells[canonical ? r::kBassCanonical : r::kBassCalm];
  const cells::Cell* leadCell = &r::kLeadCells[canonical ? r::kLeadCanonical : r::kLeadCalm];
  if (lively) {
    const cells::Pair& pair = cells::fixedPair(r::kLivelyOrder, request.press);
    bassCell = &r::kBassLively[r::kLivelySlots[0][pair.slot]];
    leadCell = &r::kLeadLively[pair.lead];
  } else if (!calm && !canonical) {
    cells::dealPair(r::kBassCells, r::kLeadCells, request.press, kTagCells, bassCell, leadCell);
  }
  const uint8_t role = cells::roleOf(request);
  const auto card = two_step::reply(request);
  const bool rework = request.realizationDepth == 2 && !canonical && !calm;
  const auto bassCount = bassCell->counts[role];
  const auto leadCount = leadCell->counts[role];
  cells::Note low[16], high[16];
  for (unsigned i = 0; i < bassCount; ++i) low[i] = bassCell->notes[role][i];
  for (unsigned i = 0; i < leadCount; ++i) high[i] = leadCell->notes[role][i];
  if (rework && !(low[bassCount-1].flags & cells::kAccent))
    two_step::moveCellTail(low, bassCount, card.low, kick | r::kBassForbidden);
  const uint16_t bassOnsets = cells::writePart(
      request, low, bassCount, true, r::kBassRegister,
      r::kBassForbidden, static_cast<uint16_t>(kick & ~r::kBassForbidden), r::kKickLockVelocity,
      false, bass);
  const uint16_t avoid = request.hasKeptBass ? request.keptBassMask : bassOnsets;
  if (rework) two_step::moveCellTail(high, leadCount, card.high, avoid);
  const uint16_t written = cells::writePart(request, high, leadCount,
                                            false, r::kLeadRegister, avoid, 0, 0, false, lead);
  if (written) return;
  if (!request.realizationDepth || canonical) {
    cells::writePart(request, high, leadCount, false, r::kLeadRegister, 0, 0, 0, false, lead);
    return;
  }
  // No adjacent gap. Answer on a free subdivision or rest under a full bass.
  for (unsigned offset = 0; offset < 16; ++offset) {
    const uint8_t step = (card.high + offset) & 15u;
    if (avoid & (1u << step)) continue;
    high[0].step = step;
    high[0].len = 1;
    cells::writePart(request, high, 1, false, r::kLeadRegister, avoid, 0, 0, false, lead);
    break;
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE38_SYNTHS_H
