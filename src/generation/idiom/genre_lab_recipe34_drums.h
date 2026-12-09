#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE34_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE34_DRUMS_H
// Genre-lab HipHop: drums of HipHop recipe 34 ("Corpus") from boom-bap genre-knowledge tables
// (nothing measured; approved by the user on 2026-12-09). Report:
// docs/design/2026-12-09-genre-lab-hiphop-priors.md. Bass and Synth B stay the HipHop BASE
// idiom (k_boombap_golden_era); only the drums come from these tables.
//
// Timing stays 0 like recipes 22-28: LAID BACK and PUSH/PULL do not move these drums (a shared
// laid-back pass for every genre is a separate task).
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, deckSeed, tag); no heap, no mutable statics, the tables live in flash. Included at
// the end of genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace hiphop {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
};

constexpr uint16_t kKickProtected = 0x0401;   // UI 1, 11: boom ... boom-bap
constexpr uint16_t kSnareProtected = 0x1010;  // UI 5, 13: the backbeat
inline constexpr Cell kKickCells[] = {
    {0x0401, 35},  // 1, 11
    {0x0481, 20},  // + UI 8: push into the second half
    {0x0409, 15},  // + UI 4: double kick before the snare
    {0x8401, 15},  // + UI 16: pickup into the next bar
    {0x2445, 15},  // Funky Drummer: 1, 3, 7, 11, 14
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 40},  // 5 and 13
    {0x1090, 15},  // + ghost UI 8
    {0x9210, 15},  // + ghosts UI 10, 16
    {0x5010, 15},  // + ghost UI 15
    {0x1850, 15},  // + ghosts UI 7, 12
};
constexpr uint8_t kVoiceSnarePct = 65;      // snare alone
constexpr uint8_t kVoiceSnareClapPct = 25;  // snare + clap; the remaining 10: clap on the backbeat
constexpr uint16_t kFillMask = 0xC000;      // UI 15, 16: snare pickup into the next phrase
constexpr uint8_t kFillVelocity[2] = {70, 96};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x5555, 0x0000},  // H1 eighths, the canonical kit
    {0x1555, 0x4000},  // H2 eighths + open UI 15
    {0xFFFF, 0x0000},  // H3 sixteenths, eighths accented
    {0xD5D5, 0x0000},  // H4 eighths + sixteenths on UI 8 and 16
    {0x1111, 0x4040},  // H5 quarters + open UI 7 and 15
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 30},  // UI 4, 12
    {0x4040, 30},  // UI 7, 15
};
constexpr uint8_t kVelKickProtected = 115, kVelKickOther = 96, kVelSnare = 112, kVelGhost = 50;
constexpr uint8_t kVelChEighth = 82, kVelChOther = 52, kVelOh = 72, kVelPerc = 58;

template <unsigned N>
constexpr unsigned weightSum(const Cell (&cells)[N]) {
  unsigned s = 0;
  for (unsigned i = 0; i < N; ++i) s += cells[i].weight;
  return s;
}
template <unsigned N>
constexpr bool keepsMask(const Cell (&cells)[N], uint16_t mask) {
  for (unsigned i = 0; i < N; ++i)
    if ((cells[i].mask & mask) != mask) return false;
  return true;
}
constexpr bool kitsDisjoint() {
  for (unsigned i = 0; i < kHatKitCount; ++i)
    if (kHatKits[i].closedMask & kHatKits[i].openMask) return false;
  return true;
}
static_assert(weightSum(kKickCells) == 100 && weightSum(kSnareCells) == 100 &&
                  weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceSnarePct + kVoiceSnareClapPct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps 1/11");
static_assert(keepsMask(kSnareCells, kSnareProtected), "every snare cell keeps 5/13");
static_assert(kitsDisjoint(), "closed and open hats never share a step");
static_assert(kHatKitCount % 2 == 1, "odd deck: Song TAKE presses are always odd");

template <unsigned N>
inline uint16_t pick(const Cell (&cells)[N], uint32_t hash) {
  uint32_t ticket = hash % 100u;
  for (unsigned i = 0; i < N; ++i) {
    if (ticket < cells[i].weight) return cells[i].mask;
    ticket -= cells[i].weight;
  }
  return cells[0].mask;
}

// One fixed deck walked by press: consecutive presses never repeat a kit, any 5 cover all.
inline uint8_t hatKitFor(uint32_t press) {
  constexpr uint8_t kDeck[kHatKitCount] = {2, 4, 1, 3, 0};
  return kDeck[press % kHatKitCount];
}

}  // namespace hiphop

inline void applyRecipe34Drums(const Request& request, DrumPatternSet& drums) {
  namespace h = hiphop;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagKick = 3401, kTagSnare, kTagVoice, kTagPerc };

  for (auto& voice : drums.voices) {
    for (auto& step : voice.steps) step = DrumStep{};
  }
  auto hit = [&](int voice, int step, uint8_t velocity, bool accent) {
    if (voice >= DrumPatternSet::kVoices || step < 0 || step >= DrumPattern::kSteps) return;
    DrumStep& s = drums.voices[voice].steps[step];
    s.hit = 1;
    s.accent = accent;
    s.velocity = velocity;
    s.probability = 100;
    s.timing = 0;
  };

  const bool calm = request.liveliness == 0;
  const bool lively = request.liveliness == 2;
  const bool canonical = request.level == 0 && !calm && !lively;  // P1 at NORMAL
  const bool plain = calm || canonical;

  const uint16_t kick = plain ? h::kKickProtected : h::pick(h::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = h::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? h::kVelKickProtected : h::kVelKickOther, prot);
  }

  // Ghost notes always play on the snare; the voice ticket only decides the backbeat.
  const uint16_t snare = plain ? h::kSnareProtected : h::pick(h::kSnareCells, draw(request, kTagSnare));
  const uint32_t voiceTicket = draw(request, kTagVoice) % 100u;
  const bool snareBackbeat = plain || voiceTicket < h::kVoiceSnarePct + h::kVoiceSnareClapPct;
  const bool clapBackbeat = !plain && voiceTicket >= h::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool backbeat = h::kSnareProtected >> s & 1u;
    if (!backbeat) {
      hit(kSnare, s, h::kVelGhost, false);
      continue;
    }
    if (snareBackbeat) hit(kSnare, s, h::kVelSnare, true);
    if (clapBackbeat) hit(kClap, s, h::kVelSnare, true);
  }
  // Snare pickup into the next phrase: the last bar of a 4-bar phrase, never CALM, never a
  // single looping bar (G on STEPS).
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  const uint16_t fillSteps = (lastBarOfPhrase && !calm) ? h::kFillMask : 0;
  if (fillSteps != 0) {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s)
      if (fillSteps >> s & 1u) hit(kSnare, s, h::kFillVelocity[i++], false);
  }

  const h::HatKit& kit = h::kHatKits[canonical ? h::kCanonicalHatKit : h::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (fillSteps >> s & 1u) continue;  // the fill owns its steps
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (s % 2 == 0) ? h::kVelChEighth : h::kVelChOther, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, h::kVelOh, false);
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none"; never on a
  // snare or fill step.
  if (!plain) {
    uint16_t perc = h::pick(h::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = h::kPercCells[1 + draw(request, kTagPerc + 1) % 2u].mask;
    for (int s = 0; s < 16; ++s)
      if ((perc >> s & 1u) && !((snare | fillSteps) >> s & 1u)) hit(kRim, s, h::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE34_DRUMS_H
