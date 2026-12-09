#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE32_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE32_DRUMS_H
// Genre-lab Broken: drums of Broken recipe 32 ("Corpus") from genre-knowledge tables
// (West London broken beat / bruk: kick on the one, then syncopated sixteenths that avoid
// beats 2, 3 and 4; backbeat on 2 and 4 with ghost snares; skippy hats; hand percussion on
// the rim lane). Approved by the user on 2026-12-09 (nothing measured). Bass and Synth B stay
// the Broken idiom of BASE. Straight timing (timing 0), like recipes 22..28.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, deckSeed, tag); no heap, no mutable statics, the tables live in flash. Included at
// the end of genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace broken {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
};

constexpr uint16_t kKickProtected = 0x0001;  // the one
constexpr uint16_t kKickNever = 0x1110;      // 4, 8, 12: beats 2, 3 and 4 stay free of kick
constexpr uint16_t kBackbeat = 0x1010;       // 4, 12 (beats 2 and 4)
constexpr uint16_t kKickCanonical = 0x0481;  // 0, 7, 10
inline constexpr Cell kKickCells[] = {
    {0x0481, 30},  // 0, 7, 10: the canonical bruk kick
    {0x0489, 20},  // 0, 3, 7, 10
    {0x2441, 15},  // 0, 6, 10, 13
    {0x0849, 15},  // 0, 3, 6, 11
    {0x8485, 20},  // 0, 2, 7, 10, 15: push into the next bar
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 50},  // 2 and 4
    {0x1210, 20},  // + ghost on 9
    {0x9010, 15},  // + ghost on 15
    {0x9210, 15},  // + ghosts on 9 and 15
};
constexpr uint8_t kVoiceSnarePct = 45;  // snare alone
constexpr uint8_t kVoiceBothPct = 35;   // snare + clap layered; the remaining 20: clap alone
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0xBFFF, 0x4000},  // B1 sixteenths, open on 14 into the next bar (canonical)
    {0x5555, 0x0000},  // B2 eighths
    {0xDDDD, 0x0000},  // B3 skippy sixteenths without the "e"
    {0xBBBB, 0x4444},  // B4 sixteenths around open off-beats
    {0x9999, 0x4040},  // B5 sparse: downbeats and the "a", open on 6 and 14
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
// Hand percussion on the rim lane; a step where the snare or clap plays is skipped.
inline constexpr Cell kPercCells[] = {
    {0x0000, 30},  // none
    {0x0848, 25},  // 3, 6, 11
    {0x2222, 20},  // 1, 5, 9, 13: shaker on the "e"
    {0x4240, 25},  // 6, 9, 14
};
// Fill into the next phrase: ghost snares on 13 and 14, high tom on 15.
constexpr uint8_t kFillSnare0 = 13, kFillSnare1 = 14, kFillTom = 15;
constexpr uint8_t kVelFillSnare0 = 64, kVelFillSnare1 = 80, kVelTom = 96;
constexpr uint8_t kVelKickProtected = 120, kVelKickOther = 100, kVelBackbeat = 110, kVelGhost = 50;
constexpr uint8_t kVelChEighth = 86, kVelChSixteenth = 52, kVelOh = 76, kVelPerc = 68;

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
static_assert(kVoiceSnarePct + kVoiceBothPct <= 100, "voice split");
static_assert(kKickCells[0].mask == kKickCanonical, "the first kick cell is the canon");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps the one");
static_assert(avoidsMask(kKickCells, kKickNever), "no kick on the backbeat or on beat 3");
static_assert(keepsMask(kSnareCells, kBackbeat), "every snare cell keeps 4/12");
static_assert(avoidsMask(kPercCells, kBackbeat), "percussion leaves the backbeat alone");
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

}  // namespace broken

inline void applyRecipe32Drums(const Request& request, DrumPatternSet& drums) {
  namespace b = broken;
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

  const uint16_t kick = plain ? b::kKickCanonical : b::pick(b::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = b::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? b::kVelKickProtected : b::kVelKickOther, prot);
  }

  const uint16_t snare = plain ? b::kBackbeat : b::pick(b::kSnareCells, draw(request, kTagSnare));
  const uint32_t voiceTicket = draw(request, kTagVoice) % 100u;
  // P1 NORMAL: snare and clap layered; CALM keeps a random voice like the other levels.
  const bool both = canonical ||
                    (voiceTicket >= b::kVoiceSnarePct && voiceTicket < b::kVoiceSnarePct + b::kVoiceBothPct);
  const bool snareVoice = both || voiceTicket < b::kVoiceSnarePct;
  const bool clapVoice = both || !snareVoice;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool backbeat = b::kBackbeat >> s & 1u;
    const uint8_t velocity = backbeat ? b::kVelBackbeat : b::kVelGhost;
    if (snareVoice) hit(kSnare, s, velocity, backbeat);
    if (clapVoice) hit(kClap, s, velocity, backbeat);
  }

  const b::HatKit& kit = b::kHatKits[canonical ? b::kCanonicalHatKit : b::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (s % 2 == 0) ? b::kVelChEighth : b::kVelChSixteenth, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, b::kVelOh, false);
  }

  // Fill on the last bar of a 4-bar phrase: never plain, never a single looping bar.
  const uint8_t phrase = request.phraseBars == 0 ? 4 : request.phraseBars;
  const bool lastBarOfPhrase =
      request.barOrdinal != kNoBarOrdinal && phrase >= 4 && request.barOrdinal % 4 == 3;
  uint16_t snareSteps = snare;
  if (lastBarOfPhrase && !plain) {
    hit(kSnare, b::kFillSnare0, b::kVelFillSnare0, false);
    hit(kSnare, b::kFillSnare1, b::kVelFillSnare1, false);
    hit(kHighTom, b::kFillTom, b::kVelTom, true);
    snareSteps = static_cast<uint16_t>(snareSteps | (1u << b::kFillSnare0) | (1u << b::kFillSnare1));
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never "none"; never on a step
  // where the snare or clap plays.
  if (!plain) {
    uint16_t perc = b::pick(b::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = b::kPercCells[1 + draw(request, kTagPerc + 1) % 3u].mask;
    perc = static_cast<uint16_t>(perc & ~snareSteps);
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, b::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE32_DRUMS_H
