#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE31_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE31_DRUMS_H
// Genre-lab Trip-Hop: drums of Trip-Hop recipe 31 ("Corpus") from genre-knowledge tables
// (slow breakbeat: lazy kick, fat snare on 2 and 4 with snare-only ghosts, sparse dusty hats,
// rim percussion, a snare pickup into the next phrase). Approved by the user on 2026-12-09
// (nothing measured; no half-time, straight timing). Trip-Hop has no bass/lead idiom: bass
// and Synth B come from the Stage 7 composition seeded like BASE.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, deckSeed, tag); no heap, no mutable statics, the tables live in flash. Included at
// the end of genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace triphop {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
};

constexpr uint16_t kKickProtected = 0x0001;  // the one
constexpr uint16_t kBackbeat = 0x1010;       // 4, 12 (beats 2 and 4)
constexpr uint16_t kKickCanonical = 0x0481;  // 0, 7, 10
inline constexpr Cell kKickCells[] = {
    {0x0481, 25},  // 0, 7, 10: lazy push into beat 3 (canonical)
    {0x0401, 25},  // 0, 10: sparse
    {0x0209, 20},  // 0, 3, 9: broken
    {0x0403, 15},  // 0, 1, 10: double kick on the one
    {0x2401, 15},  // 0, 10, 13
};
// Ghosts (every step outside the backbeat) are played by the snare only.
inline constexpr Cell kSnareCells[] = {
    {0x1010, 40},  // 2 and 4
    {0x1210, 20},  // + ghost on 9
    {0x9010, 20},  // + pickup on 15
    {0x5810, 20},  // + ghosts on 11 and 14
};
constexpr uint8_t kVoiceSnarePct = 70;  // snare alone (the fat sampled snare)
constexpr uint8_t kVoiceBothPct = 20;   // snare + clap; the remaining 10: clap alone
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x5555, 0x0000},  // T1 eighths (canonical)
    {0x1555, 0x4000},  // T2 eighths, open on 14
    {0x4444, 0x0000},  // T3 off-beat eighths only
    {0x7777, 0x0000},  // T4 lazy sixteenths: three of every four
    {0x1111, 0x4040},  // T5 quarters, open on 6 and 14
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
// Rim percussion; it never plays on a step the snare plays.
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 20},  // 3, 11
    {0x8080, 20},  // 7, 15
    {0x0220, 20},  // 5, 9
};
// Snare pickup into the next phrase on 14 and 15 of the last bar; hats rest on 13..15.
constexpr uint16_t kFillMask = 0xC000;
constexpr uint16_t kFillHatRest = 0xE000;
constexpr uint8_t kVelFill0 = 72, kVelFill1 = 96;
constexpr uint8_t kVelKickProtected = 118, kVelKickOther = 100, kVelBackbeat = 115, kVelGhost = 50;
constexpr uint8_t kVelChEighth = 78, kVelChSixteenth = 48, kVelOh = 72, kVelPerc = 64;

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
template <unsigned N>
constexpr bool hasMask(const Cell (&cells)[N], uint16_t mask) {
  for (unsigned i = 0; i < N; ++i)
    if (cells[i].mask == mask) return true;
  return false;
}
constexpr bool kitsDisjoint() {
  for (unsigned i = 0; i < kHatKitCount; ++i)
    if (kHatKits[i].closedMask & kHatKits[i].openMask) return false;
  return true;
}
static_assert(weightSum(kKickCells) == 100 && weightSum(kSnareCells) == 100 &&
                  weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceSnarePct + kVoiceBothPct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps the one");
static_assert(avoidsMask(kKickCells, kBackbeat), "no kick on the backbeat");
static_assert(hasMask(kKickCells, kKickCanonical), "the canonical kick is a table cell");
static_assert(keepsMask(kSnareCells, kBackbeat), "every snare cell keeps 4/12");
static_assert(kPercCells[0].mask == 0, "the first percussion cell is none");
static_assert(kitsDisjoint(), "closed and open hats never share a step");
static_assert(kHatKitCount % 2 == 1, "odd deck: Song TAKE presses are always odd");
static_assert((kFillMask & kBackbeat) == 0 && (kFillMask & ~kFillHatRest) == 0,
              "the pickup stays off the backbeat and inside the hat rest");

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
  constexpr uint8_t kDeck[kHatKitCount] = {3, 0, 2, 4, 1};
  return kDeck[press % kHatKitCount];
}

}  // namespace triphop

inline void applyRecipe31Drums(const Request& request, DrumPatternSet& drums) {
  namespace t = triphop;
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

  const uint16_t kick = plain ? t::kKickCanonical : t::pick(t::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = t::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? t::kVelKickProtected : t::kVelKickOther, prot);
  }

  // Snare pickup on the last bar of a 4-bar phrase: never plain, never a single looping bar.
  const uint8_t phrase = request.phraseBars == 0 ? 4 : request.phraseBars;
  const bool lastBarOfPhrase =
      request.barOrdinal != kNoBarOrdinal && phrase >= 4 && request.barOrdinal % 4 == 3;
  const bool fill = lastBarOfPhrase && !plain;

  const uint16_t snareCell = plain ? t::kBackbeat : t::pick(t::kSnareCells, draw(request, kTagSnare));
  // P1 NORMAL: snare alone; CALM keeps a random voice like the other levels.
  const uint32_t voiceTicket = canonical ? 0u : draw(request, kTagVoice) % 100u;
  const bool clapVoice = voiceTicket >= t::kVoiceSnarePct;
  const bool snareVoice = voiceTicket < t::kVoiceSnarePct + t::kVoiceBothPct;
  for (int s = 0; s < 16; ++s) {
    if (!(snareCell >> s & 1u)) continue;
    if (t::kBackbeat >> s & 1u) {
      if (snareVoice) hit(kSnare, s, t::kVelBackbeat, true);
      if (clapVoice) hit(kClap, s, t::kVelBackbeat, true);
    } else {
      hit(kSnare, s, t::kVelGhost, false);  // ghosts: snare only
    }
  }
  if (fill) {
    hit(kSnare, 14, t::kVelFill0, false);
    hit(kSnare, 15, t::kVelFill1, true);
  }
  const uint16_t snareSteps =
      static_cast<uint16_t>(snareCell | (fill ? t::kFillMask : 0u));

  const t::HatKit& kit = t::kHatKits[canonical ? t::kCanonicalHatKit : t::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (fill && (t::kFillHatRest >> s & 1u)) continue;
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (s % 2 == 0) ? t::kVelChEighth : t::kVelChSixteenth, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, t::kVelOh, false);
  }

  // Rim percussion: none in CALM and at P1; LIVELY never "none"; never on a snare step.
  if (!plain) {
    uint16_t perc = t::pick(t::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = t::kPercCells[1 + draw(request, kTagPerc + 1) % 3u].mask;
    perc = static_cast<uint16_t>(perc & ~snareSteps);
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, t::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE31_DRUMS_H
