#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE25_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE25_DRUMS_H
// Genre-lab Acid: drums of Acid recipe 25 ("Corpus") from genre-knowledge tables (acid house
// and acid techno, TR-909/808 era). Approved by the user on 2026-12-09;
// nothing here is measured. Report: docs/design/2026-12-09-genre-lab-five-genres-priors.md. Bass and Synth B stay the Acid idioms (rolling /
// Chicago jack, alternating per press) exactly as for Acid BASE.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, tag); no heap, no mutable statics, the tables live in flash. Included at the end of
// genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace acid {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  bool weak;  // every closed hat at the weak velocity
};

constexpr uint16_t kKickProtected = 0x1111;   // 0, 4, 8, 12: always
constexpr uint16_t kSnareProtected = 0x1010;  // 4, 12 (beats 2 and 4): always
inline constexpr Cell kKickCells[] = {
    {0x1111, 65},  // four on the floor
    {0x5111, 15},  // + 14: pickup into the next bar
    {0x1131, 10},  // + 5: Chicago jack double
    {0x1911, 10},  // + 11: syncopated push
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 50},  // 2 and 4
    {0x1090, 15},  // + ghost on 7
    {0x5010, 20},  // + 14: clap pickup
    {0x1210, 15},  // + 9
};
constexpr uint8_t kVoiceClapPct = 60;      // clap alone
constexpr uint8_t kVoiceClapSnarePct = 25; // clap + snare; the remaining 15: snare alone
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x0000, 0x4444, false},  // A1 open off-beat (909 acid house), also the canonical kit
    {0xFFFF, 0x0000, false},  // A2 straight sixteenths (808 jack)
    {0xBBBB, 0x4444, false},  // A3 sixteenths around the open off-beat
    {0x5555, 0x0000, false},  // A4 eighths
    {0xEEEE, 0x0000, true},   // A5 weak sixteenths, downbeats left to the kick
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 20},  // 3, 11
    {0x2492, 20},  // 1, 4, 7, 10, 13: 3-3-3 cowbell figure
    {0x8888, 20},  // 3, 7, 11, 15
};
constexpr uint8_t kVelKickProtected = 120, kVelKickOther = 100, kVelClap = 112, kVelGhost = 60;
constexpr uint8_t kVelChOffbeat = 90, kVelChOther = 60, kVelChWeak = 50, kVelOh = 85, kVelPerc = 72;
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
  constexpr uint8_t kDeck[kHatKitCount] = {1, 3, 0, 4, 2};
  return kDeck[press % kHatKitCount];
}

}  // namespace acid

inline void applyRecipe25Drums(const Request& request, DrumPatternSet& drums) {
  namespace a = acid;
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

  const uint16_t kick = plain ? a::kKickProtected : a::pick(a::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = a::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? a::kVelKickProtected : a::kVelKickOther, prot);
  }

  // The backbeat always plays; P1 NORMAL is a clap alone, CALM keeps the random voice.
  const uint16_t snare = plain ? a::kSnareProtected : a::pick(a::kSnareCells, draw(request, kTagSnare));
  const uint32_t voiceTicket = draw(request, kTagVoice) % 100u;
  const bool clap = canonical || voiceTicket < a::kVoiceClapPct + a::kVoiceClapSnarePct;
  const bool snareToo = !canonical && voiceTicket >= a::kVoiceClapPct;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool backbeat = a::kSnareProtected >> s & 1u;
    const uint8_t velocity = backbeat ? a::kVelClap : a::kVelGhost;
    if (clap) hit(kClap, s, velocity, backbeat);
    if (snareToo) hit(kSnare, s, velocity, backbeat);
  }

  const a::HatKit& kit = a::kHatKits[canonical ? a::kCanonicalHatKit : a::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s,
          kit.weak ? a::kVelChWeak : (a::kOffbeatMask >> s & 1u) ? a::kVelChOffbeat : a::kVelChOther,
          false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, a::kVelOh, false);
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none".
  if (!plain) {
    uint16_t perc = a::pick(a::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = a::kPercCells[1 + draw(request, kTagPerc + 1) % 3u].mask;
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, a::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE25_DRUMS_H
