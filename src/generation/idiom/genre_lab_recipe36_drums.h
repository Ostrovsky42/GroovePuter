#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE36_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE36_DRUMS_H
// Genre-lab UK garage: drums of UK garage recipe 36 ("Corpus") from genre-knowledge tables
// (2-step garage; nothing measured; approved by the user on 2026-12-09). Bass and Synth B stay
// the UK garage BASE idiom (k_ukg_classic_2step / k_ukg_dark_skippy, chosen by salt as for BASE).
//
// Always 2-step: the kick keeps UI 1 and 11 and never lands on UI 5, 9 or 13 (BASE may pick the
// shuffled four-on-the-floor archetype). The backbeat is clap-led, quiet snare ghosts sit
// before the beats. Timing stays 0 like recipes 22-28: the shuffle comes from the scene FEEL
// swing, not from these tables.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, deckSeed, tag); no heap, no mutable statics, the tables live in flash. Included at
// the end of genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace ukg {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  bool weak;  // every closed hat at the weak velocity (shaker)
};

constexpr uint16_t kKickProtected = 0x0401;   // UI 1, 11: the 2-step kick
constexpr uint16_t kKickForbidden = 0x1110;   // UI 5, 9, 13: the backbeat and the skipped beat 3
constexpr uint16_t kSnareProtected = 0x1010;  // UI 5, 13: the backbeat
inline constexpr Cell kKickCells[] = {
    {0x0401, 35},  // 1, 11: classic 2-step
    {0x0409, 20},  // + UI 4: skippy
    {0x0441, 15},  // + UI 7
    {0x4401, 15},  // + UI 15: push into the next bar
    {0x2409, 15},  // + UI 4, 14: double skip
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 40},  // 5 and 13
    {0x9010, 20},  // + ghost UI 16
    {0x1090, 15},  // + ghost UI 8
    {0x9810, 15},  // + ghosts UI 12, 16
    {0x1210, 10},  // + ghost UI 10
};
// Backbeat voice: clap alone, clap + snare, snare alone (percent). Ghosts always on the snare.
constexpr uint8_t kVoiceClapPct = 50;
constexpr uint8_t kVoiceBothPct = 35;
constexpr uint8_t kVoiceSnarePct = 15;
constexpr uint16_t kFillMask = 0xC000;  // UI 15, 16: snare pickup into the next phrase
constexpr uint8_t kFillVelocity[2] = {72, 96};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0x4C0C, 0x0040, false},  // U1 garage skip: closed 3, 4, 11, 12, 15, open 7 (canonical)
    {0x0808, 0x4444, false},  // U2 speed garage: open on the off-beat eighths, closed 4, 12
    {0xEEEE, 0x0000, false},  // U3 shuffled sixteenths off the beat
    {0x6464, 0x8000, false},  // U4 off-beats + skips, open UI 16
    {0xFFFF, 0x0000, true},   // U5 shaker sixteenths
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x8008, 30},  // UI 4, 16
    {0x0282, 30},  // UI 2, 8, 10
};
constexpr uint8_t kVelKickProtected = 118, kVelKickOther = 100, kVelClap = 112, kVelSnare = 110;
constexpr uint8_t kVelGhost = 50;
constexpr uint8_t kVelChOffbeat = 88, kVelChBeat = 70, kVelChOther = 55, kVelChWeak = 45;
constexpr uint8_t kVelOh = 78, kVelPerc = 62;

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
constexpr bool ghostsMissTheKick() {
  for (const Cell& k : kKickCells)
    for (const Cell& s : kSnareCells)
      if (k.mask & s.mask) return false;
  return true;
}
static_assert(weightSum(kKickCells) == 100 && weightSum(kSnareCells) == 100 &&
                  weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceClapPct + kVoiceBothPct + kVoiceSnarePct == 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps the 2-step 1/11");
static_assert(avoidsMask(kKickCells, kKickForbidden), "no kick on UI 5, 9 or 13");
static_assert(keepsMask(kSnareCells, kSnareProtected), "every snare cell keeps 5/13");
static_assert(ghostsMissTheKick(), "snare ghosts never share a step with a kick cell");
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

}  // namespace ukg

inline void applyRecipe36Drums(const Request& request, DrumPatternSet& drums) {
  namespace u = ukg;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagKick = 361, kTagSnare, kTagVoice, kTagPerc };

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

  const uint16_t kick = plain ? u::kKickProtected : u::pick(u::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = u::kKickProtected >> s & 1u;
    hit(kKick, s, prot ? u::kVelKickProtected : u::kVelKickOther, prot);
  }

  // Backbeat voice: plain levels play the clap alone.
  const uint32_t voiceTicket = plain ? 0u : draw(request, kTagVoice) % 100u;
  const bool clap = voiceTicket < u::kVoiceClapPct + u::kVoiceBothPct;
  const bool snareBackbeat = voiceTicket >= u::kVoiceClapPct;
  const uint16_t snare = plain ? u::kSnareProtected : u::pick(u::kSnareCells, draw(request, kTagSnare));
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    if (u::kSnareProtected >> s & 1u) {
      if (clap) hit(kClap, s, u::kVelClap, true);
      if (snareBackbeat) hit(kSnare, s, u::kVelSnare, true);
    } else {
      hit(kSnare, s, u::kVelGhost, false);
    }
  }
  // Snare pickup into the next phrase: the last bar of a 4-bar phrase, never CALM, never a single
  // looping bar (G on STEPS).
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  const uint16_t fillSteps = (lastBarOfPhrase && !calm) ? u::kFillMask : 0;
  {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s)
      if (fillSteps >> s & 1u) hit(kSnare, s, u::kFillVelocity[i++], false);
  }

  const u::HatKit& kit = u::kHatKits[canonical ? u::kCanonicalHatKit : u::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (fillSteps >> s & 1u) continue;  // the fill owns its steps
    if (kit.closedMask >> s & 1u) {
      const uint8_t v = kit.weak ? u::kVelChWeak
                        : (s % 4 == 2) ? u::kVelChOffbeat
                        : (s % 4 == 0) ? u::kVelChBeat
                                       : u::kVelChOther;
      hit(kClosedHat, s, v, false);
    } else if (kit.openMask >> s & 1u) {
      hit(kOpenHat, s, u::kVelOh, false);
    }
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none"; never on a
  // snare, clap or fill step.
  if (!plain) {
    uint16_t perc = u::pick(u::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0) perc = u::kPercCells[1 + draw(request, kTagPerc + 1) % 2u].mask;
    for (int s = 0; s < 16; ++s)
      if ((perc >> s & 1u) && !((snare | fillSteps) >> s & 1u)) hit(kRim, s, u::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE36_DRUMS_H
