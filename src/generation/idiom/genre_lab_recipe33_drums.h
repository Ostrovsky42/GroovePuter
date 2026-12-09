#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE33_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE33_DRUMS_H
// Genre-lab recipe 33 ("Corpus" of generative mode 8): drums from genre-knowledge tables
// (approved by the user on 2026-12-09; nothing measured from a corpus). The mode keeps its
// bass/lead idiom (same as BASE); GenreIdiom::apply writes these drums after the idiom.
//
// One noise channel: snare, clap and the roll share it with the hats, so a hat never sounds
// on a step where the snare, the clap or the roll plays.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, tag); no heap, no mutable statics, the tables live in flash; timing stays 0. Included
// at the end of genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace recipe33 {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

// A groove family couples kick and snare: half-time moves the snare to the bar's middle.
struct Family {
  uint8_t weight;      // percent
  uint16_t snareMask;  // the backbeat (never removed)
  bool ghosts;         // snare ghost notes allowed (backbeat families only)
  const Cell* kicks;
  uint8_t kickCount;
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  uint16_t strongMask;  // closed hats at the strong velocity; the rest are weak
};

constexpr uint16_t kKickDownbeat = 0x0001;  // UI 1 always
constexpr uint16_t kAccentMask = 0x0101;    // UI 1, 9: loud kicks
constexpr uint16_t kBackbeat = 0x1010;      // UI 5, 13
constexpr uint16_t kHalfTime = 0x0100;      // UI 9

inline constexpr Cell kRockKicks[] = {
    {0x0501, 40},  // UI 1, 9, 11 (canonical)
    {0x0505, 25},  // UI 1, 3, 9, 11: gallop
    {0x0581, 20},  // UI 1, 8, 9, 11
    {0x0101, 15},  // UI 1, 9
};
inline constexpr Cell kFourFloorKicks[] = {
    {0x1111, 70},  // UI 1, 5, 9, 13
    {0x5111, 30},  // + UI 15
};
inline constexpr Cell kHalfTimeKicks[] = {
    {0x0401, 60},  // UI 1, 11
    {0x0481, 40},  // UI 1, 8, 11
};
inline constexpr Family kFamilies[] = {
    {45, kBackbeat, true, kRockKicks, 4},
    {35, kBackbeat, true, kFourFloorKicks, 2},
    {20, kHalfTime, false, kHalfTimeKicks, 2},
};
constexpr uint8_t kFamilyCount = sizeof(kFamilies) / sizeof(kFamilies[0]);
// Quiet snare ghost notes on the backbeat families (not at P1, not in CALM).
inline constexpr Cell kGhostCells[] = {
    {0x0000, 50},  // none
    {0x0080, 20},  // UI 8
    {0x8000, 15},  // UI 16
    {0x0800, 15},  // UI 12
};
// Voice: snare alone, snare + clap, the rest clap alone.
constexpr uint8_t kVoiceSnarePct = 70;
constexpr uint8_t kVoiceLayeredPct = 20;
// Snare roll into the next phrase (last bar of a 4-bar phrase, not CALM): UI 13..16.
constexpr uint16_t kRollMask = 0xF000;
constexpr uint8_t kRollVelocity[4] = {70, 84, 98, 112};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x5555, 0x0000, 0x4444},  // C1 eighths, off-beats louder (canonical)
    {0xFFFF, 0x0000, 0x5555},  // C2 sixteenths, eighths louder
    {0x0000, 0x4444, 0x0000},  // C3 open off-beats only
    {0xBBBB, 0x4444, 0x1111},  // C4 sixteenths around open off-beats
    {0xDDDD, 0x0000, 0x1111},  // C5 gallop x-xx
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
// Blips on the rim lane.
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 20},  // UI 4, 12
    {0x4040, 20},  // UI 7, 15
    {0x2222, 20},  // UI 2, 6, 10, 14
};
constexpr uint8_t kVelKickAccent = 118, kVelKickOther = 106, kVelSnare = 116, kVelClap = 108;
constexpr uint8_t kVelGhost = 56, kVelChStrong = 84, kVelChWeak = 64, kVelOh = 80, kVelPerc = 72;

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
constexpr bool familiesValid() {
  unsigned total = 0;
  for (unsigned f = 0; f < kFamilyCount; ++f) {
    total += kFamilies[f].weight;
    if (weightSum(kFamilies[f].kicks, kFamilies[f].kickCount) != 100) return false;
    for (unsigned i = 0; i < kFamilies[f].kickCount; ++i)
      if ((kFamilies[f].kicks[i].mask & kKickDownbeat) == 0) return false;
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
constexpr bool ghostsOffTheBackbeat() {
  for (const Cell& cell : kGhostCells)
    if (cell.mask & kBackbeat) return false;
  return true;
}
static_assert(familiesValid(), "family and kick weights are percentages; every kick keeps step 0");
static_assert(weightSum(kGhostCells) == 100, "cell weights are percentages");
static_assert(weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceSnarePct + kVoiceLayeredPct <= 100, "voice split");
static_assert(ghostsOffTheBackbeat(), "ghost notes never replace the protected backbeat");
static_assert(kitsValid(), "closed and open hats never share a step; strong hats are closed");
static_assert(kHatKitCount % 2 == 1, "odd deck: Song TAKE presses are always odd");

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
  constexpr uint8_t kDeck[kHatKitCount] = {1, 3, 0, 4, 2};
  return kDeck[press % kHatKitCount];
}

}  // namespace recipe33

inline void applyRecipe33Drums(const Request& request, DrumPatternSet& drums) {
  namespace d = recipe33;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagFamily = 331, kTagKick, kTagVoice, kTagGhost, kTagPerc };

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

  // CALM and P1: the rock kick (UI 1, 9, 11) with the backbeat.
  const d::Family& family = d::kFamilies[plain ? 0 : d::familyFor(draw(request, kTagFamily))];
  const uint16_t kick = plain ? family.kicks[0].mask
                              : d::pick(family.kicks, family.kickCount, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool accent = d::kAccentMask >> s & 1u;
    hit(kKick, s, accent ? d::kVelKickAccent : d::kVelKickOther, accent);
  }

  // P1 is the snare alone; CALM keeps a random voice like the other genres.
  const uint32_t voiceTicket = canonical ? 0u : draw(request, kTagVoice) % 100u;
  const bool snareVoice = voiceTicket < d::kVoiceSnarePct + d::kVoiceLayeredPct;
  const bool clapVoice = voiceTicket >= d::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(family.snareMask >> s & 1u)) continue;
    if (snareVoice) hit(kSnare, s, d::kVelSnare, true);
    if (clapVoice) hit(kClap, s, d::kVelClap, true);
  }
  if (family.ghosts && !plain) {
    const uint16_t ghosts = d::pick(d::kGhostCells, 4, draw(request, kTagGhost));
    for (int s = 0; s < 16; ++s)
      if (ghosts >> s & 1u) hit(kSnare, s, d::kVelGhost, false);
  }

  // Snare roll into the next phrase: the last bar of a 4-bar phrase, never CALM, never a single
  // looping bar (G on STEPS). The backbeat on UI 13 keeps its own velocity.
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  if (lastBarOfPhrase && !calm) {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s) {
      if (!(d::kRollMask >> s & 1u)) continue;
      const uint8_t velocity = d::kRollVelocity[i++];
      if (family.snareMask >> s & 1u) continue;
      hit(kSnare, s, velocity, false);
    }
  }

  // One noise channel: no hat where the snare, the clap or the roll plays.
  uint16_t noise = 0;
  for (int s = 0; s < 16; ++s)
    if (drums.voices[kSnare].steps[s].hit || drums.voices[kClap].steps[s].hit)
      noise = static_cast<uint16_t>(noise | (1u << s));
  const d::HatKit& kit = d::kHatKits[canonical ? d::kCanonicalHatKit : d::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (noise >> s & 1u) continue;
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (kit.strongMask >> s & 1u) ? d::kVelChStrong : d::kVelChWeak, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, d::kVelOh, false);
  }

  // Blips on the rim lane: none in CALM and at P1; LIVELY never picks "none".
  if (!plain) {
    uint16_t perc = d::pick(d::kPercCells, 4, draw(request, kTagPerc));
    if (lively && perc == 0) perc = d::kPercCells[1 + draw(request, kTagPerc + 1) % 3u].mask;
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, d::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE33_DRUMS_H
