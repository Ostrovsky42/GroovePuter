#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_ELECTRO_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_ELECTRO_DRUMS_H
// Genre-lab Electro: drums of Electro recipe 26 ("Corpus") from genre-knowledge tables
// (electro-funk / Detroit electro on a TR-808: syncopated kick, snare and clap on 2 and 4,
// sixteenth hats, cowbell/rim, tom fills). PROPOSAL, 2026-12-09: written to be measured,
// waiting for the user's approval. Bass and Synth B stay the Electro idiom (k_electro_machine).
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, deckSeed, tag); no heap, no mutable statics, the tables live in flash. Included at
// the end of genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace electro {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
};

constexpr uint16_t kKickProtected = 0x0001;   // the one
constexpr uint16_t kBackbeat = 0x1010;        // 4, 12 (beats 2 and 4)
constexpr uint16_t kKickCanonical = 0x0441;   // 0, 6, 10
inline constexpr Cell kKickCells[] = {
    {0x0441, 30},  // 0, 6, 10: the classic electro kick
    {0x0449, 20},  // + 3
    {0x2481, 20},  // 0, 7, 10, 13
    {0x0941, 15},  // 0, 6, 8, 11
    {0x0401, 15},  // 0, 10: sparse
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 45},  // 2 and 4
    {0x1210, 20},  // + ghost on 9
    {0x5010, 15},  // + ghost on 14
    {0x9810, 20},  // + ghosts on 11 and 15
};
constexpr uint8_t kVoiceBothPct = 50;  // snare + clap layered (808 electro)
constexpr uint8_t kVoiceClapPct = 30;  // clap alone; the remaining 20: snare alone
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0xFFFF, 0x0000},  // E1 straight 808 sixteenths, accented eighths (canonical)
    {0x5555, 0x0000},  // E2 eighths
    {0xBFBF, 0x4040},  // E3 sixteenths, open on 6 and 14
    {0x7777, 0x8888},  // E4 three closed, open on the last sixteenth of every beat
    {0xFBFB, 0x0404},  // E5 sixteenths, open on 2 and 10
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
inline constexpr Cell kPercCells[] = {
    {0x0000, 30},  // none
    {0x0808, 25},  // 3, 11
    {0x2492, 25},  // 1, 4, 7, 10, 13: cowbell figure
    {0x8080, 20},  // 7, 15
};
// Tom fill into the next phrase: high, high, mid on 13, 14, 15 of the last bar.
constexpr uint8_t kFillHigh0 = 13, kFillHigh1 = 14, kFillMid = 15;
constexpr uint8_t kVelKickProtected = 120, kVelKickOther = 105, kVelBackbeat = 112, kVelGhost = 58;
constexpr uint8_t kVelChEighth = 90, kVelChSixteenth = 55, kVelOh = 80, kVelPerc = 72, kVelTom = 96;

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
template <unsigned N>
constexpr bool avoidsMask(const Cell (&cells)[N], uint16_t mask) {
  for (unsigned i = 0; i < N; ++i)
    if (cells[i].mask & mask) return false;
  return true;
}
constexpr bool kitsDisjoint() {
  for (unsigned i = 0; i < kHatKitCount; ++i)
    if (kHatKits[i].closedMask & kHatKits[i].openMask) return false;
  return true;
}
static_assert(weightSum(kKickCells) == 100 && weightSum(kSnareCells) == 100 &&
                  weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceBothPct + kVoiceClapPct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps the one");
static_assert(avoidsMask(kKickCells, kBackbeat), "no kick on the backbeat");
static_assert(keepsMask(kSnareCells, kBackbeat), "every snare cell keeps 4/12");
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
  constexpr uint8_t kDeck[kHatKitCount] = {2, 0, 3, 4, 1};
  return kDeck[press % kHatKitCount];
}

}  // namespace electro

inline void applyElectroCorpusDrums(const Request& request, DrumPatternSet& drums) {
  namespace e = electro;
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

  const uint16_t kick = plain ? e::kKickCanonical : e::pick(e::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = e::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? e::kVelKickProtected : e::kVelKickOther, prot);
  }

  const uint16_t snare = plain ? e::kBackbeat : e::pick(e::kSnareCells, draw(request, kTagSnare));
  const uint32_t voiceTicket = draw(request, kTagVoice) % 100u;
  // P1 NORMAL: snare and clap layered; CALM keeps a random voice like the other levels.
  const bool both = canonical || voiceTicket < e::kVoiceBothPct;
  const bool clapVoice = both || voiceTicket < e::kVoiceBothPct + e::kVoiceClapPct;
  const bool snareVoice = both || !clapVoice;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool backbeat = e::kBackbeat >> s & 1u;
    const uint8_t velocity = backbeat ? e::kVelBackbeat : e::kVelGhost;
    if (snareVoice) hit(kSnare, s, velocity, backbeat);
    if (clapVoice) hit(kClap, s, velocity, backbeat);
  }

  const e::HatKit& kit = e::kHatKits[canonical ? e::kCanonicalHatKit : e::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (s % 2 == 0) ? e::kVelChEighth : e::kVelChSixteenth, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, e::kVelOh, false);
  }

  // Percussion (cowbell/rim) on the rim lane: none in CALM and at P1; LIVELY never "none".
  if (!plain) {
    uint16_t perc = e::pick(e::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = e::kPercCells[1 + draw(request, kTagPerc + 1) % 3u].mask;
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, e::kVelPerc, false);
  }

  // Tom fill on the last bar of a 4-bar phrase: never plain, never a single looping bar.
  const uint8_t phrase = request.phraseBars == 0 ? 4 : request.phraseBars;
  const bool lastBarOfPhrase =
      request.barOrdinal != kNoBarOrdinal && phrase >= 4 && request.barOrdinal % 4 == 3;
  if (lastBarOfPhrase && !plain) {
    hit(kHighTom, e::kFillHigh0, e::kVelTom, false);
    hit(kHighTom, e::kFillHigh1, e::kVelTom, false);
    hit(kMidTom, e::kFillMid, e::kVelTom, true);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_ELECTRO_DRUMS_H
