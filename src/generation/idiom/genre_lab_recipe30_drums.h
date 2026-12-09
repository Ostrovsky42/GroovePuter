#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE30_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE30_DRUMS_H
// Genre-lab Reggae: drums of Reggae recipe 30 ("Corpus") from genre-knowledge tables approved
// by the user on 2026-12-09 (nothing measured). Report: docs/design/2026-12-09-genre-lab-reggae-priors.md.
// Reggae has no bass/lead idiom: GenreIdiom::apply writes only these drums for Reggae/30 and
// returns false, so bass and Synth B stay what the Reggae route made (as for Rave 24).
//
// Every family keeps the kick and the backbeat together on step 8 (UI 9, beat 3): one drop,
// rockers and steppers differ only in the kicks around it. The family is drawn independently
// of the BASE rhythm archetype. The rim lane is both a backbeat voice (cross-stick) and the
// percussion lane; percussion never lands on a backbeat step.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, tag); no heap, no mutable statics, the tables live in flash. Included at the end of
// genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace reggae {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

// A kick family: one drop, rockers or steppers. The backbeat is the same for all of them.
struct Family {
  uint8_t weight;  // percent
  const Cell* kicks;
  uint8_t kickCount;
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  uint16_t strongMask;  // closed hats at the strong velocity; the rest are weak
};

constexpr uint16_t kDrop = 0x0100;  // step 8 (UI 9): kick and backbeat, always

inline constexpr Cell kOneDropKicks[] = {
    {0x0100, 75},  // UI 9 only: the one drop
    {0x4100, 25},  // + UI 15 pickup
};
inline constexpr Cell kRockersKicks[] = {
    {0x0101, 60},  // UI 1, 9
    {0x0501, 40},  // UI 1, 9, 11
};
inline constexpr Cell kSteppersKicks[] = {
    {0x1111, 80},  // UI 1, 5, 9, 13
    {0x5111, 20},  // + UI 15
};
inline constexpr Family kFamilies[] = {
    {50, kOneDropKicks, 2},
    {25, kRockersKicks, 2},
    {25, kSteppersKicks, 2},
};
constexpr uint8_t kFamilyCount = sizeof(kFamilies) / sizeof(kFamilies[0]);
inline constexpr Cell kBackbeatCells[] = {
    {0x0100, 50},  // UI 9
    {0x8100, 20},  // + ghost UI 16
    {0x2100, 15},  // + ghost UI 14
    {0x0180, 15},  // + ghost UI 8
};
// Backbeat voice: snare alone, rim (cross-stick) alone, the remaining 15: snare + rim (rimshot).
// P1 at NORMAL and CALM play the rim.
constexpr uint8_t kVoiceSnarePct = 50;
constexpr uint8_t kVoiceRimPct = 35;
// Tom fill into the next phrase (last bar of a 4-bar phrase, not CALM): high, high, mid, mid.
constexpr uint16_t kFillMask = 0xF000;  // UI 13..16
constexpr uint8_t kFillVelocity[4] = {84, 92, 100, 108};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x5555, 0x0000, 0x4444},  // H1 eighths, off-beats louder (canonical)
    {0x4444, 0x0000, 0x4444},  // H2 off-beats only (the skank hat of BASE)
    {0xDDDD, 0x0000, 0x4444},  // H3 gallop 1-&-a, off-beats louder (shuffles under the swing)
    {0x1555, 0x4000, 0x0444},  // H4 eighths, open on UI 15
    {0x5151, 0x0404, 0x4040},  // H5 eighths, open on UI 3 and 11
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
// Percussion on the rim lane; steps under the backbeat are skipped when played.
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x8080, 20},  // UI 8, 16
    {0x2020, 20},  // UI 6, 14
    {0x8888, 20},  // UI 4, 8, 12, 16
};
constexpr uint8_t kPercCellCount = sizeof(kPercCells) / sizeof(kPercCells[0]);
constexpr uint8_t kVelKickDrop = 115, kVelKickOther = 96, kVelSnare = 104, kVelRim = 100;
constexpr uint8_t kVelGhost = 50, kVelChStrong = 82, kVelChWeak = 54, kVelOh = 72, kVelPerc = 62;

template <unsigned N>
constexpr unsigned weightSum(const Cell (&cells)[N]) {
  unsigned s = 0;
  for (unsigned i = 0; i < N; ++i) s += cells[i].weight;
  return s;
}
constexpr unsigned weightSum(const Cell* cells, unsigned n) {
  unsigned s = 0;
  for (unsigned i = 0; i < n; ++i) s += cells[i].weight;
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
constexpr bool familiesValid() {
  unsigned total = 0;
  for (unsigned f = 0; f < kFamilyCount; ++f) {
    total += kFamilies[f].weight;
    if (weightSum(kFamilies[f].kicks, kFamilies[f].kickCount) != 100) return false;
    for (unsigned i = 0; i < kFamilies[f].kickCount; ++i)
      if ((kFamilies[f].kicks[i].mask & kDrop) != kDrop) return false;
  }
  return total == 100;
}
constexpr bool kitsValid() {
  for (unsigned i = 0; i < kHatKitCount; ++i) {
    if (kHatKits[i].closedMask & kHatKits[i].openMask) return false;
    if (kHatKits[i].strongMask & ~kHatKits[i].closedMask) return false;
  }
  return true;
}
static_assert(familiesValid(), "family and kick weights are percentages; every kick keeps the drop on UI 9");
static_assert(weightSum(kBackbeatCells) == 100 && weightSum(kPercCells) == 100,
              "cell weights are percentages");
static_assert(kVoiceSnarePct + kVoiceRimPct <= 100, "voice split");
static_assert(keepsMask(kBackbeatCells, kDrop), "every backbeat cell keeps the drop on UI 9");
static_assert(avoidsMask(kPercCells, kDrop), "percussion never lands on UI 9");
static_assert(kitsValid(), "closed and open hats never share a step; strong hats are closed");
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

inline uint16_t pick(const Cell* cells, unsigned n, uint32_t hash) {
  uint32_t ticket = hash % 100u;
  for (unsigned i = 0; i < n; ++i) {
    if (ticket < cells[i].weight) return cells[i].mask;
    ticket -= cells[i].weight;
  }
  return cells[0].mask;
}

inline uint8_t familyFor(uint32_t hash) {
  uint32_t ticket = hash % 100u;
  for (uint8_t f = 0; f < kFamilyCount; ++f) {
    if (ticket < kFamilies[f].weight) return f;
    ticket -= kFamilies[f].weight;
  }
  return 0;
}

// One fixed deck walked by press: consecutive presses never repeat a kit, any 5 cover all.
inline uint8_t hatKitFor(uint32_t press) {
  constexpr uint8_t kDeck[kHatKitCount] = {2, 4, 0, 3, 1};
  return kDeck[press % kHatKitCount];
}

}  // namespace reggae

inline void applyRecipe30Drums(const Request& request, DrumPatternSet& drums) {
  namespace g = reggae;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagFamily = 301, kTagKick, kTagBackbeat, kTagVoice, kTagPerc };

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

  // CALM and P1: the one drop, kick and cross-stick together on UI 9.
  const g::Family& family = g::kFamilies[plain ? 0 : g::familyFor(draw(request, kTagFamily))];
  const uint16_t kick = plain ? family.kicks[0].mask
                              : g::pick(family.kicks, family.kickCount, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool drop = g::kDrop >> s & 1u;
    hit(kKick, s, drop ? g::kVelKickDrop : g::kVelKickOther, drop);
  }

  const uint16_t backbeat = plain ? g::kDrop : g::pick(g::kBackbeatCells, draw(request, kTagBackbeat));
  const uint32_t voiceTicket = draw(request, kTagVoice) % 100u;
  const bool snareVoice = !plain && (voiceTicket < g::kVoiceSnarePct ||
                                     voiceTicket >= g::kVoiceSnarePct + g::kVoiceRimPct);
  const bool rimVoice = plain || voiceTicket >= g::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(backbeat >> s & 1u)) continue;
    const bool drop = g::kDrop >> s & 1u;
    if (snareVoice) hit(kSnare, s, drop ? g::kVelSnare : g::kVelGhost, drop);
    if (rimVoice) hit(kRim, s, drop ? g::kVelRim : g::kVelGhost, drop);
  }

  // Tom fill into the next phrase: the last bar of a 4-bar phrase, never CALM, never a single
  // looping bar (G on STEPS). The hats rest under it.
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  const bool fill = lastBarOfPhrase && !calm;
  if (fill) {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s)
      if (g::kFillMask >> s & 1u) hit(s < 14 ? kHighTom : kMidTom, s, g::kFillVelocity[i++], false);
  }

  const g::HatKit& kit = g::kHatKits[canonical ? g::kCanonicalHatKit : g::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (fill && (g::kFillMask >> s & 1u)) continue;
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (kit.strongMask >> s & 1u) ? g::kVelChStrong : g::kVelChWeak, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, g::kVelOh, false);
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none". It never
  // plays on a backbeat step, whichever voice the backbeat took.
  if (!plain) {
    uint16_t perc = g::pick(g::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0)
      perc = g::kPercCells[1 + draw(request, kTagPerc + 1) % (g::kPercCellCount - 1u)].mask;
    perc = static_cast<uint16_t>(perc & ~backbeat);
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, g::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE30_DRUMS_H
