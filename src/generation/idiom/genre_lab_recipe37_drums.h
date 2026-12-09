#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE37_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE37_DRUMS_H
// Genre-lab Lo-Fi: drums of Lo-Fi recipe 37 ("Corpus") from genre-knowledge tables (nothing
// measured; approved by the user on 2026-12-09). Bass and Synth B stay the Lo-Fi BASE idiom;
// only the drums are replaced: a lazy boom-bap backbeat instead of the BASE rhythm vocabulary
// (half-time, broken, house bridge, four on the floor).
//
// Timing stays 0 like recipes 22-28: LAID BACK / PUSH-PULL will be one later task for every
// genre (decision 2026-12-09); the scene swing still applies at playback.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, deckSeed, tag); no heap, no mutable statics, the tables live in flash. Included at
// the end of genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace r37 {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  bool weak;  // every closed hat at the weak velocity (shaker)
};

constexpr uint16_t kKickProtected = 0x0401;   // UI 1, 11: under the bass of BASE on 1 and 11
constexpr uint16_t kSnareProtected = 0x1010;  // UI 5, 13: the backbeat
inline constexpr Cell kKickCells[] = {
    {0x0401, 35},  // 1, 11
    {0x0481, 20},  // + UI 8
    {0x0601, 15},  // + UI 10: double into 11
    {0x2401, 15},  // + UI 14: lazy answer after the backbeat
    {0x0405, 15},  // + UI 3
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 40},  // 5 and 13
    {0x1050, 15},  // + ghost UI 7
    {0x5010, 15},  // + ghost UI 15
    {0x1810, 15},  // + ghost UI 12
    {0x9012, 15},  // + ghosts UI 2 and 16
};
constexpr uint8_t kVoiceSnarePct = 65;      // snare alone
constexpr uint8_t kVoiceBothPct = 25;       // snare + clap; the remaining 10: clap alone
constexpr uint16_t kFillMask = 0xC000;      // UI 15, 16: a quiet snare pickup into bar 1
constexpr uint8_t kFillVelocity[2] = {48, 64};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x5555, 0x0000, false},  // L1 plain eighths, the canonical kit
    {0x7777, 0x8000, false},  // L2 dusty sixteenths without the "a" + open UI 16
    {0x4444, 0x0000, false},  // L3 offbeat eighths only
    {0x1515, 0x4040, false},  // L4 eighths with open hats on UI 7 and 15
    {0xEEEE, 0x0000, true},   // L5 quiet shaker off the beats
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 25},  // UI 4, 12
    {0x4040, 20},  // UI 7, 15
    {0x0920, 15},  // UI 6, 9, 12
};
constexpr uint8_t kVelKickProtected = 110, kVelKickOther = 92, kVelSnare = 104, kVelGhost = 42;
constexpr uint8_t kVelChEighth = 72, kVelChOther = 46, kVelChWeak = 38, kVelOh = 62, kVelPerc = 54;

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
constexpr uint16_t unionOf(const Cell (&cells)[N]) {
  uint16_t m = 0;
  for (unsigned i = 0; i < N; ++i) m = static_cast<uint16_t>(m | cells[i].mask);
  return m;
}
constexpr bool kitsDisjoint() {
  for (unsigned i = 0; i < kHatKitCount; ++i)
    if (kHatKits[i].closedMask & kHatKits[i].openMask) return false;
  return true;
}
constexpr uint16_t kGhostSteps = static_cast<uint16_t>(unionOf(kSnareCells) & ~kSnareProtected);
static_assert(weightSum(kKickCells) == 100 && weightSum(kSnareCells) == 100 &&
                  weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceSnarePct + kVoiceBothPct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps 1/11");
static_assert(keepsMask(kSnareCells, kSnareProtected), "every snare cell keeps 5/13");
static_assert((unionOf(kKickCells) & (kGhostSteps | kSnareProtected | kFillMask)) == 0,
              "ghosts, backbeat and fill never land on a kick step");
static_assert((unionOf(kKickCells) & unionOf(kPercCells)) == 0, "percussion never on a kick step");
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

}  // namespace r37

inline void applyRecipe37Drums(const Request& request, DrumPatternSet& drums) {
  namespace d = r37;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagKick = 371, kTagSnare, kTagVoice, kTagPerc };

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

  // Backbeat voice: snare 65, snare + clap 25, clap alone 10. Ghosts are always the snare.
  const uint16_t snare = plain ? d::kSnareProtected : d::pick(d::kSnareCells, draw(request, kTagSnare));
  const uint32_t voiceTicket = plain ? 0u : draw(request, kTagVoice) % 100u;
  const bool snareOnBackbeat = voiceTicket < d::kVoiceSnarePct + d::kVoiceBothPct;
  const bool clapOnBackbeat = voiceTicket >= d::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool backbeat = d::kSnareProtected >> s & 1u;
    if (!backbeat) {
      hit(kSnare, s, d::kVelGhost, false);
      continue;
    }
    if (snareOnBackbeat) hit(kSnare, s, d::kVelSnare, true);
    if (clapOnBackbeat) hit(kClap, s, d::kVelSnare, true);
  }
  // A quiet snare pickup into the next phrase: the last bar of a 4-bar phrase, never CALM,
  // never a single looping bar (G on STEPS).
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  const bool fill = lastBarOfPhrase && !calm;
  if (fill) {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s)
      if (d::kFillMask >> s & 1u) hit(kSnare, s, d::kFillVelocity[i++], false);
  }

  const d::HatKit& kit = d::kHatKits[canonical ? d::kCanonicalHatKit : d::hatKitFor(request.press)];
  const uint16_t fillSteps = fill ? d::kFillMask : 0;
  for (int s = 0; s < 16; ++s) {
    if (fillSteps >> s & 1u) continue;  // the fill owns its steps
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, kit.weak ? d::kVelChWeak : (s % 2 == 0) ? d::kVelChEighth : d::kVelChOther,
          false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, d::kVelOh, false);
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none"; never on a
  // snare step (backbeat, ghost or fill).
  if (!plain) {
    uint16_t perc = d::pick(d::kPercCells, draw(request, kTagPerc));
    constexpr unsigned kPercChoices = sizeof(d::kPercCells) / sizeof(d::kPercCells[0]) - 1;
    if (lively && perc == 0) perc = d::kPercCells[1 + draw(request, kTagPerc + 1) % kPercChoices].mask;
    const uint16_t snareSteps = static_cast<uint16_t>(snare | fillSteps);
    for (int s = 0; s < 16; ++s)
      if ((perc >> s & 1u) && !(snareSteps >> s & 1u)) hit(kRim, s, d::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE37_DRUMS_H
