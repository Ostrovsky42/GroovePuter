#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE27_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE27_DRUMS_H
// Genre-lab DnB: drums of DnB recipe 27 ("Corpus") from genre-knowledge tables (nothing
// measured; a PROPOSAL until the user approves the tables). Bass and Synth B stay the DnB
// BASE idiom (Dance pole); only the drums replace the two-step grammar of
// applyTwoStepBreakDrums, which keeps serving recipes 0 and 18-21 unchanged.
//
// Why: the two-step grammar fixes its anchors and leaves variety to step probabilities (played
// back by chance, the pattern data stays the same) and to the idea of the phrase, so G rarely
// writes a new pattern. Here every G picks kick, snare, voice, hat kit and percussion.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, deckSeed, tag); no heap, no mutable statics, the tables live in flash. Included at
// the end of genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace dnb {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  bool weak;  // every closed hat at the weak velocity (shaker)
};

constexpr uint16_t kKickProtected = 0x0401;   // UI 1, 11: the two-step kick
constexpr uint16_t kSnareProtected = 0x1010;  // UI 5, 13: the backbeat
inline constexpr Cell kKickCells[] = {
    {0x0401, 50},  // two-step
    {0x0C01, 15},  // + UI 12: roller double
    {0x0405, 15},  // + UI 3
    {0x0C05, 10},  // amen: 1, 3, 11, 12
    {0x0481, 10},  // + UI 8: push into the second half
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 40},  // 5 and 13
    {0x1090, 15},  // + ghost UI 8
    {0x9290, 15},  // amen: + ghosts UI 8, 10, 16
    {0x5010, 15},  // + ghost UI 15
    {0x1210, 15},  // + ghost UI 10
};
constexpr uint8_t kVoiceSnarePct = 75;  // snare alone; the remaining 25: snare + clap
constexpr uint16_t kFillMask = 0xE000;  // UI 14, 15, 16 after the backbeat on 13
constexpr uint8_t kFillVelocity[3] = {62, 78, 94};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x1555, 0x4000, false},  // D1 eighths + open UI 15 (the BASE sound), the canonical kit
    {0xFFFF, 0x0000, false},  // D2 sixteenths, ride-like, eighths accented
    {0x5555, 0x0000, false},  // D3 plain eighths
    {0x5151, 0x0404, false},  // D4 eighths with open hats on UI 3 and 11 (rollers)
    {0xEEEE, 0x0000, true},   // D5 shaker sixteenths off the beat
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 30},  // UI 4, 12 (never under a snare cell)
    {0x2222, 30},  // UI 2, 6, 10, 14
};
constexpr uint8_t kVelKickProtected = 118, kVelKickOther = 100, kVelSnare = 116, kVelGhost = 55;
constexpr uint8_t kVelChEighth = 85, kVelChOther = 55, kVelChWeak = 45, kVelOh = 75, kVelPerc = 60;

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
static_assert(kVoiceSnarePct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps the two-step 1/11");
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
  constexpr uint8_t kDeck[kHatKitCount] = {3, 1, 4, 2, 0};
  return kDeck[press % kHatKitCount];
}

}  // namespace dnb

inline void applyRecipe27Drums(const Request& request, DrumPatternSet& drums) {
  namespace d = dnb;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagKick = 301, kTagSnare, kTagVoice, kTagPerc };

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

  const uint16_t kick = plain ? d::kKickProtected : d::pick(d::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = d::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? d::kVelKickProtected : d::kVelKickOther, prot);
  }

  const uint16_t snare = plain ? d::kSnareProtected : d::pick(d::kSnareCells, draw(request, kTagSnare));
  const bool clapToo = !plain && draw(request, kTagVoice) % 100u >= d::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool backbeat = d::kSnareProtected >> s & 1u;
    hit(kSnare, s, backbeat ? d::kVelSnare : d::kVelGhost, backbeat);
    if (clapToo && backbeat) hit(kClap, s, d::kVelSnare, true);
  }
  // Snare fill into the next phrase: the last bar of a 4-bar phrase, never CALM, never a single
  // looping bar (G on STEPS).
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  if (lastBarOfPhrase && !calm) {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s)
      if (d::kFillMask >> s & 1u) hit(kSnare, s, d::kFillVelocity[i++], false);
  }

  const d::HatKit& kit = d::kHatKits[canonical ? d::kCanonicalHatKit : d::hatKitFor(request.press)];
  const uint16_t fillSteps = (lastBarOfPhrase && !calm) ? d::kFillMask : 0;
  for (int s = 0; s < 16; ++s) {
    if (fillSteps >> s & 1u) continue;  // the fill owns its steps
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, kit.weak ? d::kVelChWeak : (s % 2 == 0) ? d::kVelChEighth : d::kVelChOther,
          false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, d::kVelOh, false);
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none".
  if (!plain) {
    uint16_t perc = d::pick(d::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = d::kPercCells[1 + draw(request, kTagPerc + 1) % 2u].mask;
    for (int s = 0; s < 16; ++s)
      if ((perc >> s & 1u) && !((snare | fillSteps) >> s & 1u)) hit(kRim, s, d::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE27_DRUMS_H
