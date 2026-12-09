#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_DARKSYNTH_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_DARKSYNTH_DRUMS_H
// Genre-lab Darksynth: drums of Darksynth recipe 28 ("Corpus") from genre-knowledge tables
// (a PROPOSAL, not yet approved by the user; nothing measured from a corpus). Darksynth keeps
// its bass/lead idiom (k_darksynth_drive, same as BASE); GenreIdiom::apply writes these drums
// after the idiom, as for Techno 23.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, tag); no heap, no mutable statics, the tables live in flash. Included at the end of
// genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace darksynth {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

// A groove family couples kick and snare: half-time moves the snare to the bar's middle.
struct Family {
  uint8_t weight;      // percent
  uint16_t snareMask;  // the gated backbeat (never removed)
  const Cell* kicks;
  uint8_t kickCount;
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  uint16_t strongMask;  // closed hats at the strong velocity; the rest are weak
};

constexpr uint16_t kKickDownbeat = 0x0001;  // step 0 always
constexpr uint16_t kAccentMask = 0x1111;    // 0, 4, 8, 12: loud kicks
constexpr uint16_t kBackbeat = 0x1010;      // 4, 12 (beats 2 and 4)
constexpr uint16_t kHalfTime = 0x0100;      // 8 (beat 3)

inline constexpr Cell kFourFloorKicks[] = {
    {0x1111, 70},  // four on the floor
    {0x5111, 30},  // + 14: push into the next bar
};
inline constexpr Cell kRockKicks[] = {
    {0x0501, 50},  // 0, 8, 10
    {0x0581, 25},  // 0, 7, 8, 10
    {0x2501, 25},  // 0, 8, 10, 13
};
inline constexpr Cell kHalfTimeKicks[] = {
    {0x0401, 60},  // 0, 10
    {0x0409, 40},  // 0, 3, 10
};
inline constexpr Family kFamilies[] = {
    {50, kBackbeat, kFourFloorKicks, 2},
    {30, kBackbeat, kRockKicks, 3},
    {20, kHalfTime, kHalfTimeKicks, 2},
};
constexpr uint8_t kFamilyCount = sizeof(kFamilies) / sizeof(kFamilies[0]);
// Gated snare voice: layered snare + clap, snare alone, the rest clap alone.
constexpr uint8_t kVoiceLayeredPct = 50;
constexpr uint8_t kVoiceSnarePct = 40;
// Tom fill into the next phrase (last bar of a 4-bar phrase, not CALM): high, high, mid, mid.
constexpr uint16_t kFillMask = 0xF000;  // 12..15; the backbeat snare on 12 stays
constexpr uint8_t kFillVelocity[4] = {96, 104, 110, 118};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x5555, 0x0000, 0x5555},  // D1 eighths (canonical)
    {0xFFFF, 0x0000, 0x5555},  // D2 sixteenths, eighths louder
    {0xBBBB, 0x4444, 0x1111},  // D3 sixteenths around open off-beats
    {0x0000, 0x4444, 0x0000},  // D4 open off-beats only (synthwave)
    {0x1111, 0x4444, 0x1111},  // D5 quarters + open off-beats
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
// Industrial percussion on the rim lane.
inline constexpr Cell kPercCells[] = {
    {0x0000, 35},  // none
    {0x0808, 25},  // 3, 11
    {0x2020, 20},  // 5, 13
    {0x8888, 20},  // 3, 7, 11, 15
};
constexpr uint8_t kVelKickAccent = 122, kVelKickOther = 104, kVelSnare = 124, kVelClap = 116;
constexpr uint8_t kVelChStrong = 88, kVelChWeak = 58, kVelOh = 82, kVelPerc = 76;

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
static_assert(familiesValid(), "family and kick weights are percentages; every kick keeps step 0");
static_assert(weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceLayeredPct + kVoiceSnarePct <= 100, "voice split");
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

}  // namespace darksynth

inline void applyDarksynthCorpusDrums(const Request& request, DrumPatternSet& drums) {
  namespace d = darksynth;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagFamily = 301, kTagKick, kTagVoice, kTagPerc };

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

  // CALM and P1: four on the floor with the gated backbeat.
  const d::Family& family = d::kFamilies[plain ? 0 : d::familyFor(draw(request, kTagFamily))];
  const uint16_t kick = plain ? family.kicks[0].mask
                              : d::pick(family.kicks, family.kickCount, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool accent = d::kAccentMask >> s & 1u;
    hit(kKick, s, accent ? d::kVelKickAccent : d::kVelKickOther, accent);
  }

  // P1 is layered snare + clap; CALM keeps a random voice like the other genres.
  const uint32_t voiceTicket = canonical ? 0u : draw(request, kTagVoice) % 100u;
  const bool snareVoice = voiceTicket < d::kVoiceLayeredPct + d::kVoiceSnarePct;
  const bool clapVoice = voiceTicket < d::kVoiceLayeredPct ||
                         voiceTicket >= d::kVoiceLayeredPct + d::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(family.snareMask >> s & 1u)) continue;
    if (snareVoice) hit(kSnare, s, d::kVelSnare, true);
    if (clapVoice) hit(kClap, s, d::kVelClap, true);
  }

  // Tom fill into the next phrase: the last bar of a 4-bar phrase, never CALM, never a single
  // looping bar (G on STEPS). The fill silences the hats under it.
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  const bool fill = lastBarOfPhrase && !calm;
  uint16_t fillMask = 0;
  if (fill) {
    // Keep the backbeat snare on 12 (four-floor and rock); half-time fills all four steps.
    fillMask = static_cast<uint16_t>(d::kFillMask & ~family.snareMask);
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s) {
      if (!(d::kFillMask >> s & 1u)) continue;
      const uint8_t velocity = d::kFillVelocity[i++];
      if (!(fillMask >> s & 1u)) continue;
      hit(s < 14 ? kHighTom : kMidTom, s, velocity, false);
    }
  }

  const d::HatKit& kit = d::kHatKits[canonical ? d::kCanonicalHatKit : d::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (fill && (d::kFillMask >> s & 1u)) continue;
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (kit.strongMask >> s & 1u) ? d::kVelChStrong : d::kVelChWeak, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, d::kVelOh, false);
  }

  // Industrial percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none".
  if (!plain) {
    uint16_t perc = d::pick(d::kPercCells, 4, draw(request, kTagPerc));
    if (lively && perc == 0) perc = d::kPercCells[1 + draw(request, kTagPerc + 1) % 3u].mask;
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, d::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_DARKSYNTH_DRUMS_H
