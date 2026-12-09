#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE35_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE35_DRUMS_H
// Genre-lab FunkSoul: drums of FunkSoul recipe 35 ("Corpus") from genre-knowledge tables
// (approved by the user on 2026-12-09; nothing measured from a corpus). FunkSoul keeps its
// bass/lead idiom (k_funk_pocket, same as BASE); GenreIdiom::apply writes these drums after
// the idiom. Report: docs/design/2026-12-09-genre-lab-funksoul-priors.md.
//
// Funk specifics: quiet ghost notes on the snare voice only (the clap plays only the
// backbeat), a snare pickup into the next phrase, and percussion that never lands on a snare
// or fill step. Timing stays 0 like recipes 22..28.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, tag); no heap, no mutable statics, the tables live in flash. Included at the end of
// genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace funksoul {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  uint16_t strongMask;  // closed hats at the strong velocity; the rest are weak
};

constexpr uint16_t kKickProtected = 0x0001;   // UI 1: the One
constexpr uint16_t kKickForbidden = 0x1010;   // UI 5, 13: the kick stays off the backbeat
constexpr uint16_t kSnareProtected = 0x1010;  // UI 5, 13: the backbeat; other snare steps are ghosts
inline constexpr Cell kKickCells[] = {
    {0x0405, 30},  // UI 1, 3, 11: basic funk (canonical)
    {0x0501, 20},  // UI 1, 9, 11: soul
    {0x2405, 15},  // UI 1, 3, 11, 14: Funky Drummer style
    {0x0481, 15},  // UI 1, 8, 11: push before beat 3
    {0x0209, 10},  // UI 1, 4, 10: syncopation
    {0x4105, 10},  // UI 1, 3, 9, 15: pickup into the next bar
};
inline constexpr Cell kSnareCells[] = {
    {0x1290, 25},  // + ghosts UI 8, 10 (canonical)
    {0x1010, 15},  // soul: backbeat only
    {0x9290, 15},  // + ghosts UI 8, 10, 16 (Funky Drummer style)
    {0x5890, 15},  // + ghosts UI 8, 12, 15
    {0x1818, 15},  // + ghosts UI 4, 12: pickups into the backbeat
    {0x9A92, 15},  // + ghosts UI 2, 8, 10, 12, 16: busy
};
constexpr uint16_t kCalmKick = 0x0101;   // UI 1, 9
constexpr uint16_t kCalmSnare = 0x1010;  // UI 5, 13, no ghosts
// Backbeat voice: snare alone, snare + clap, the rest clap alone. Ghosts are always the snare.
constexpr uint8_t kVoiceSnarePct = 75;
constexpr uint8_t kVoiceSnareClapPct = 20;
// Snare pickup into the next phrase (last bar of a 4-bar phrase, not CALM): UI 14, 15, 16.
constexpr uint16_t kFillMask = 0xE000;
constexpr uint8_t kFillVelocity[3] = {64, 84, 104};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0xBFFF, 0x4000, 0x1555},  // F1 sixteenths, open on the "and" of 4 (UI 15), canonical
    {0x5555, 0x0000, 0x1111},  // F2 eighths (soul)
    {0x1515, 0x4040, 0x1111},  // F3 eighths, open on the "and" of 2 and 4 (UI 7, 15)
    {0xFFFF, 0x0000, 0x5555},  // F4 straight sixteenths, eighths louder
    {0x1111, 0x4444, 0x1111},  // F5 quarters + open off-beats (disco soul)
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
// Percussion on the rim lane.
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 20},  // UI 4, 12
    {0x4444, 20},  // UI 3, 7, 11, 15: off-beat eighths (tambourine/cowbell)
    {0x0449, 20},  // UI 1, 4, 7, 11: 3-2 clave without UI 13 (the backbeat holds it)
};
constexpr uint8_t kPercCount = sizeof(kPercCells) / sizeof(kPercCells[0]);
constexpr uint8_t kVelKickOne = 118, kVelKickOther = 100, kVelSnare = 112, kVelGhost = 42;
constexpr uint8_t kVelClap = 106, kVelChStrong = 90, kVelChWeak = 56, kVelOh = 80, kVelPerc = 66;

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
    if ((cells[i].mask & mask) != 0) return false;
  return true;
}
constexpr bool kitsValid() {
  for (unsigned i = 0; i < kHatKitCount; ++i) {
    if (kHatKits[i].closedMask & kHatKits[i].openMask) return false;
    if (kHatKits[i].strongMask & ~kHatKits[i].closedMask) return false;
  }
  return true;
}
static_assert(weightSum(kKickCells) == 100 && weightSum(kSnareCells) == 100 &&
                  weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceSnarePct + kVoiceSnareClapPct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected) && (kCalmKick & kKickProtected) == kKickProtected,
              "every kick cell keeps the One");
static_assert(avoidsMask(kKickCells, kKickForbidden) && (kCalmKick & kKickForbidden) == 0,
              "no kick on the backbeat");
static_assert(keepsMask(kSnareCells, kSnareProtected) && kCalmSnare == kSnareProtected,
              "every snare cell keeps the backbeat");
static_assert(kitsValid(), "closed and open hats never share a step; strong hats are closed");
static_assert(kHatKitCount % 2 == 1, "odd deck: Song TAKE presses are always odd");
static_assert(kPercCells[0].mask == 0, "the first percussion cell is none");

template <unsigned N>
inline uint8_t pickIndex(const Cell (&cells)[N], uint32_t hash) {
  uint32_t ticket = hash % 100u;
  for (unsigned i = 0; i < N; ++i) {
    if (ticket < cells[i].weight) return static_cast<uint8_t>(i);
    ticket -= cells[i].weight;
  }
  return 0;
}

// One fixed deck walked by press: consecutive presses never repeat a kit, any 5 cover all.
inline uint8_t hatKitFor(uint32_t press) {
  constexpr uint8_t kDeck[kHatKitCount] = {1, 3, 0, 4, 2};
  return kDeck[press % kHatKitCount];
}

}  // namespace funksoul

inline void applyRecipe35Drums(const Request& request, DrumPatternSet& drums) {
  namespace f = funksoul;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagKick = 351, kTagSnare, kTagVoice, kTagPerc };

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

  const uint16_t kick = calm        ? f::kCalmKick
                        : canonical ? f::kKickCells[0].mask
                                    : f::kKickCells[f::pickIndex(f::kKickCells, draw(request, kTagKick))].mask;
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool one = f::kKickProtected >> s & 1u;
    hit(kKick, s, one ? f::kVelKickOne : f::kVelKickOther, one);
  }

  const uint16_t snare = calm        ? f::kCalmSnare
                         : canonical ? f::kSnareCells[0].mask
                                     : f::kSnareCells[f::pickIndex(f::kSnareCells, draw(request, kTagSnare))].mask;
  // P1 plays the snare alone; CALM keeps a random backbeat voice like the other genres.
  const uint32_t voiceTicket = canonical ? 0u : draw(request, kTagVoice) % 100u;
  const bool snareVoice = voiceTicket < f::kVoiceSnarePct + f::kVoiceSnareClapPct;
  const bool clapVoice = voiceTicket >= f::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    if (f::kSnareProtected >> s & 1u) {
      if (snareVoice) hit(kSnare, s, f::kVelSnare, true);
      if (clapVoice) hit(kClap, s, f::kVelClap, true);
    } else {
      hit(kSnare, s, f::kVelGhost, false);  // ghosts: the snare voice only
    }
  }

  // Snare pickup into the next phrase: the last bar of a 4-bar phrase, never CALM, never a
  // single looping bar (G on STEPS). The hats rest under it.
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  const bool fill = lastBarOfPhrase && !calm;
  if (fill) {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s)
      if (f::kFillMask >> s & 1u) hit(kSnare, s, f::kFillVelocity[i++], false);
  }

  const f::HatKit& kit = f::kHatKits[canonical ? f::kCanonicalHatKit : f::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (fill && (f::kFillMask >> s & 1u)) continue;
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (kit.strongMask >> s & 1u) ? f::kVelChStrong : f::kVelChWeak, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, f::kVelOh, false);
  }

  // Percussion on the rim lane, never on a snare or fill step: none in CALM and at P1; LIVELY
  // never ends with none (it walks on to the next cell that keeps a step).
  if (!calm && !canonical) {
    const uint16_t blocked = static_cast<uint16_t>(snare | (fill ? f::kFillMask : 0));
    uint8_t index = f::pickIndex(f::kPercCells, draw(request, kTagPerc));
    if (lively && index == 0) index = static_cast<uint8_t>(1 + draw(request, kTagPerc + 1) % (f::kPercCount - 1));
    uint16_t perc = static_cast<uint16_t>(f::kPercCells[index].mask & ~blocked);
    for (uint8_t tries = 1; lively && perc == 0 && tries < f::kPercCount; ++tries) {
      index = static_cast<uint8_t>(1 + index % (f::kPercCount - 1));
      perc = static_cast<uint16_t>(f::kPercCells[index].mask & ~blocked);
    }
    for (int s = 0; s < 16; ++s)
      if (perc >> s & 1u) hit(kRim, s, f::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE35_DRUMS_H
