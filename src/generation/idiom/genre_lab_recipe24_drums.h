#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE24_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE24_DRUMS_H
// Genre-lab Rave: drums of Rave recipe 24 ("Corpus") from genre-knowledge tables approved by
// the user on 2026-12-09 (nothing measured). Report: docs/design/2026-12-09-genre-lab-five-genres-priors.md.
// Rave has no bass/lead idiom: GenreIdiom::apply writes only these drums for Rave/24 and
// returns false, so bass and Synth B stay what the Rave route made.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, tag); no heap, no mutable statics, the tables live in flash. Included at the end of
// genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace rave {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  bool weak;  // every closed hat at the weak velocity
};

constexpr uint16_t kKickProtected = 0x1111;   // 0, 4, 8, 12
constexpr uint16_t kSnareProtected = 0x1010;  // 4, 12 (beats 2 and 4)
inline constexpr Cell kKickCells[] = {
    {0x1111, 60},  // four on the floor
    {0x1511, 15},  // + 10: break kick
    {0x1191, 15},  // + 7: break kick
    {0x1515, 10},  // + 2 and 10
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 40},  // 2 and 4
    {0x1090, 20},  // + ghost on 7
    {0x5810, 20},  // break: + 11 and 14
    {0x9210, 20},  // break: + 9 and 15
};
constexpr uint8_t kVoiceSnarePct = 60;         // snare alone
constexpr uint8_t kVoiceSnareClapPct = 30;     // snare + clap; the remaining 10: clap alone
constexpr uint16_t kRollMask = 0xE000;         // 13, 14, 15 after the backbeat on 12
constexpr uint8_t kRollVelocity[3] = {80, 95, 110};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x0000, 0x4444, false},  // R1 open off-beat (classic rave), also the canonical kit
    {0xBBBB, 0x4444, false},  // R2 sixteenths around the open off-beat
    {0x5555, 0x0000, false},  // R3 eighths
    {0xFFFF, 0x0000, false},  // R4 straight sixteenths
    {0xAAAA, 0x4444, true},   // R5 weak sixteenths between, open off-beat
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 30},  // 3, 11
    {0x2222, 30},  // 1, 5, 9, 13
};
constexpr uint8_t kVelKickProtected = 120, kVelKickOther = 100, kVelSnare = 112, kVelGhost = 60;
constexpr uint8_t kVelChOffbeat = 90, kVelChOther = 60, kVelChWeak = 50, kVelOh = 85, kVelPerc = 70;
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
static_assert(kVoiceSnarePct + kVoiceSnareClapPct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps 0/4/8/12");
static_assert(keepsMask(kSnareCells, kSnareProtected), "every snare cell keeps 4/12");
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
  constexpr uint8_t kDeck[kHatKitCount] = {2, 4, 0, 3, 1};
  return kDeck[press % kHatKitCount];
}

}  // namespace rave

inline void applyRecipe24Drums(const Request& request, DrumPatternSet& drums) {
  namespace r = rave;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagKick = 201, kTagSnare, kTagVoice, kTagPerc };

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

  const uint16_t kick = plain ? r::kKickProtected : r::pick(r::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = r::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? r::kVelKickProtected : r::kVelKickOther, prot);
  }

  const uint16_t snare = plain ? r::kSnareProtected : r::pick(r::kSnareCells, draw(request, kTagSnare));
  const uint32_t voiceTicket = draw(request, kTagVoice) % 100u;
  const bool snareVoice = plain || voiceTicket < r::kVoiceSnarePct + r::kVoiceSnareClapPct;
  const bool clapVoice = !plain && voiceTicket >= r::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool backbeat = r::kSnareProtected >> s & 1u;
    const uint8_t velocity = backbeat ? r::kVelSnare : r::kVelGhost;
    if (snareVoice) hit(kSnare, s, velocity, backbeat);
    if (clapVoice) hit(kClap, s, velocity, backbeat);
  }
  // Rave roll into the next phrase: the last bar of a 4-bar phrase, never CALM, never a
  // single looping bar (G on STEPS).
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  if (lastBarOfPhrase && !calm) {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s)
      if (r::kRollMask >> s & 1u) hit(kSnare, s, r::kRollVelocity[i++], false);
  }

  const r::HatKit& kit = r::kHatKits[canonical ? r::kCanonicalHatKit : r::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s,
          kit.weak ? r::kVelChWeak : (r::kOffbeatMask >> s & 1u) ? r::kVelChOffbeat : r::kVelChOther,
          false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, r::kVelOh, false);
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none".
  if (!plain) {
    uint16_t perc = r::pick(r::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = r::kPercCells[1 + draw(request, kTagPerc + 1) % 2u].mask;
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, r::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE24_DRUMS_H
