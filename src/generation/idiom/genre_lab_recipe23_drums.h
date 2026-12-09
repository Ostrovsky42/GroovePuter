#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE23_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE23_DRUMS_H
// Genre-lab Techno: drums of Techno recipe 23 ("Corpus") from genre-knowledge tables.
// Tables approved by the user on 2026-12-09; the corpus kick of Techno was not measurable
// (branch agent/20261208-genre-lab-stage6-techno, PR #526:
// docs/design/2026-12-09-genre-lab-positive-control.md), so nothing here is measured.
// Report: docs/design/2026-12-09-genre-lab-techno-priors.md.
//
// Deterministic: every choice is a hash of (press, tag); no heap, no mutable statics, the
// tables live in flash. Included at the end of genre_idiom.h after the House drums
// (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace techno {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
};

constexpr uint16_t kKickProtected = 0x1111;  // 0, 4, 8, 12: always
inline constexpr Cell kKickCells[] = {
    {0x1111, 80},  // four on the floor
    {0x5111, 8},   // + 14: pickup before the bar
    {0x9111, 7},   // + 15: tight pickup
    {0x1311, 5},   // + 9: double kick on the third beat
};
constexpr uint16_t kSnareCanonical = 0x1010;  // 2 and 4
inline constexpr Cell kSnareCells[] = {
    {0x1010, 55},  // 2 and 4
    {0x1000, 15},  // beat 4 only
    {0x0000, 15},  // no clap: hypnotic take
    {0x9010, 15},  // 2 and 4 + pickup on 15
};
constexpr uint8_t kVoiceClapPct = 70;      // clap alone
constexpr uint8_t kVoiceClapSnarePct = 20; // clap + snare; the remaining 10: snare alone
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0xBBBB, 0x4444},  // T1 sixteenths around an open off-beat
    {0xFFFF, 0x0000},  // T2 straight sixteenths
    {0x0000, 0x4444},  // T3 open off-beat only (minimal); also the canonical kit
    {0x5555, 0x0000},  // T4 eighths
    {0xBFBF, 0x4040},  // T5 dense sixteenths, open on the 2nd and 4th off-beat
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 2;
inline constexpr Cell kPercCells[] = {
    {0x0000, 30},  // none
    {0x2492, 25},  // 1, 4, 7, 10, 13 (3-3-2-like)
    {0x0808, 25},  // 3, 11
    {0x8888, 20},  // 3, 7, 11, 15
};
constexpr uint8_t kVelKickProtected = 118, kVelKickOther = 100, kVelClap = 110;
constexpr uint8_t kVelChOffbeat = 95, kVelChOther = 55, kVelOh = 80, kVelPerc = 70;
constexpr uint16_t kOffbeatMask = 0x4444;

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
static_assert(kVoiceClapPct + kVoiceClapSnarePct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps 0/4/8/12");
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
  constexpr uint8_t kDeck[kHatKitCount] = {3, 0, 4, 1, 2};
  return kDeck[press % kHatKitCount];
}

}  // namespace techno

inline void applyRecipe23Drums(const Request& request, DrumPatternSet& drums) {
  namespace t = techno;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagKick = 101, kTagSnare, kTagVoice, kTagPerc };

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

  const uint16_t kick = plain ? t::kKickProtected : t::pick(t::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = t::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? t::kVelKickProtected : t::kVelKickOther, prot);
  }

  const uint16_t snare = plain ? t::kSnareCanonical : t::pick(t::kSnareCells, draw(request, kTagSnare));
  const uint32_t voiceTicket = draw(request, kTagVoice) % 100u;
  const bool clap = canonical || voiceTicket < t::kVoiceClapPct + t::kVoiceClapSnarePct;
  const bool snareToo = !canonical && voiceTicket >= t::kVoiceClapPct;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool backbeat = t::kSnareCanonical >> s & 1u;
    if (clap) hit(kClap, s, t::kVelClap, backbeat);
    if (snareToo) hit(kSnare, s, t::kVelClap, backbeat);
  }

  const t::HatKit& kit = t::kHatKits[canonical ? t::kCanonicalHatKit : t::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (t::kOffbeatMask >> s & 1u) ? t::kVelChOffbeat : t::kVelChOther, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, t::kVelOh, false);
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none".
  if (!plain) {
    uint16_t perc = t::pick(t::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = t::kPercCells[1 + draw(request, kTagPerc + 1) % 3u].mask;
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, t::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE23_DRUMS_H
