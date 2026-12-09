#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE29_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE29_DRUMS_H
// Genre-lab Synthwave (GenerativeMode::Outrun): drums of recipe 29 ("Corpus") from
// genre-knowledge tables approved by the user on 2026-12-09 (nothing measured).
// Report: docs/design/2026-12-09-genre-lab-outrun-priors.md. Bass and Synth B stay the
// Synthwave BASE idiom (k_outrun_drive); GenreIdiom::apply writes these drums after the idiom.
//
// Masks use 0-based steps (the UI shows step + 1). Deterministic: every choice is a hash of
// (press, tag); no heap, no mutable statics, the tables live in flash. Included at the end of
// genre_idiom.h after the House drums (it reuses GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace outrun {

struct Cell {
  uint16_t mask;
  uint8_t weight;  // percent; every table sums to 100
};

struct HatKit {
  uint16_t closedMask;
  uint16_t openMask;
  uint16_t strongMask;  // closed hats at the strong velocity; the rest are weak
};

constexpr uint16_t kKickProtected = 0x0101;   // 0, 8 (beats 1 and 3) in every cell
constexpr uint16_t kKickAccent = 0x1111;      // 0, 4, 8, 12: loud kicks
constexpr uint16_t kSnareProtected = 0x1010;  // 4, 12 (beats 2 and 4)
inline constexpr Cell kKickCells[] = {
    {0x1111, 45},  // four on the floor (plain pattern)
    {0x0501, 25},  // rock drive: 0, 8, 10
    {0x0141, 15},  // 80s pop: 0, 6, 8
    {0x5111, 15},  // four on the floor + pickup on 14
};
inline constexpr Cell kSnareCells[] = {
    {0x1010, 60},  // 2 and 4
    {0x1090, 15},  // + ghost on 7
    {0x9010, 15},  // + pickup ghost on 15
    {0x3010, 10},  // + ghost on 13
};
// Gated backbeat voice: layered snare + clap, snare alone, the rest clap alone.
constexpr uint8_t kVoiceLayeredPct = 55;
constexpr uint8_t kVoiceSnarePct = 30;
// Tom run into the next phrase (last bar of a 4-bar phrase, not CALM): high 11 and 13, mid 14
// and 15; the backbeat on 12 stays, the hats rest on 11..15.
constexpr uint16_t kFillMask = 0xE800;      // 11, 13, 14, 15
constexpr uint16_t kFillHighMask = 0x2800;  // 11, 13
constexpr uint16_t kFillHatRest = 0xF800;   // 11..15
constexpr uint8_t kFillVelocity[4] = {90, 100, 108, 116};
// Five kits: an odd deck, so Song TAKE (odd press numbers) still reaches every kit.
inline constexpr HatKit kHatKits[] = {
    {0xFFFF, 0x0000, 0x5555},  // O1 sixteenths, eighths louder (canonical)
    {0x5555, 0x0000, 0x5555},  // O2 eighths
    {0xBFFF, 0x4000, 0x1515},  // O3 sixteenths, open hat on 14 into the next bar
    {0x1515, 0x4040, 0x1515},  // O4 eighths, open hats on 6 and 14
    {0xBBBB, 0x4444, 0x1111},  // O5 sixteenths around open off-beats
};
constexpr uint8_t kHatKitCount = sizeof(kHatKits) / sizeof(kHatKits[0]);
constexpr uint8_t kCanonicalHatKit = 0;
// Percussion on the rim lane.
inline constexpr Cell kPercCells[] = {
    {0x0000, 40},  // none
    {0x0808, 25},  // 3, 11
    {0x8080, 20},  // 7, 15: pickups into the backbeat
    {0x2020, 15},  // 5, 13: after the backbeat
};
constexpr uint8_t kPercCellCount = sizeof(kPercCells) / sizeof(kPercCells[0]);
constexpr uint8_t kVelKickAccent = 120, kVelKickOther = 100, kVelSnare = 122, kVelClap = 114;
constexpr uint8_t kVelGhost = 58, kVelChStrong = 88, kVelChWeak = 58, kVelOh = 82, kVelPerc = 70;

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
constexpr bool kitsValid() {
  for (unsigned i = 0; i < kHatKitCount; ++i) {
    if (kHatKits[i].closedMask & kHatKits[i].openMask) return false;
    if (kHatKits[i].strongMask & ~kHatKits[i].closedMask) return false;
  }
  return true;
}
static_assert(weightSum(kKickCells) == 100 && weightSum(kSnareCells) == 100 &&
                  weightSum(kPercCells) == 100, "cell weights are percentages");
static_assert(kVoiceLayeredPct + kVoiceSnarePct <= 100, "voice split");
static_assert(keepsMask(kKickCells, kKickProtected), "every kick cell keeps 0/8");
static_assert(keepsMask(kSnareCells, kSnareProtected), "every snare cell keeps 4/12");
static_assert(kitsValid(), "closed and open hats never share a step; strong hats are closed");
static_assert(kHatKitCount % 2 == 1, "odd deck: Song TAKE presses are always odd");
static_assert((kFillMask & kSnareProtected) == 0 && (kFillHighMask & ~kFillMask) == 0,
              "the fill keeps the backbeat");
static_assert(kPercCells[0].mask == 0, "the first percussion cell is none");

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
  constexpr uint8_t kDeck[kHatKitCount] = {3, 0, 4, 2, 1};
  return kDeck[press % kHatKitCount];
}

}  // namespace outrun

inline void applyRecipe29Drums(const Request& request, DrumPatternSet& drums) {
  namespace o = outrun;
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagKick = 401, kTagSnare, kTagVoice, kTagPerc };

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

  // Tom run: the last bar of a 4-bar phrase, never CALM, never a single looping bar (G on STEPS).
  const bool lastBarOfPhrase = request.barOrdinal != kNoBarOrdinal &&
                               (request.phraseBars == 0 ? 4 : request.phraseBars) >= 4 &&
                               request.barOrdinal % 4 == 3;
  const bool fill = lastBarOfPhrase && !calm;
  const uint16_t fillSteps = fill ? o::kFillMask : 0;

  // CALM and P1: four on the floor.
  const uint16_t kick = plain ? o::kKickCells[0].mask : o::pick(o::kKickCells, draw(request, kTagKick));
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool accent = o::kKickAccent >> s & 1u;
    hit(kKick, s, accent ? o::kVelKickAccent : o::kVelKickOther, accent);
  }

  // P1 is the layered gated snare + clap; CALM keeps a random voice like the other genres.
  const uint16_t snare = plain ? o::kSnareProtected : o::pick(o::kSnareCells, draw(request, kTagSnare));
  const uint32_t voiceTicket = canonical ? 0u : draw(request, kTagVoice) % 100u;
  const bool snareVoice = voiceTicket < o::kVoiceLayeredPct + o::kVoiceSnarePct;
  const bool clapVoice = voiceTicket < o::kVoiceLayeredPct ||
                         voiceTicket >= o::kVoiceLayeredPct + o::kVoiceSnarePct;
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    if (o::kSnareProtected >> s & 1u) {
      if (snareVoice) hit(kSnare, s, o::kVelSnare, true);
      if (clapVoice) hit(kClap, s, o::kVelClap, true);
    } else if (!(fillSteps >> s & 1u)) {
      // A ghost is one quiet hit: on the snare when the snare plays, else on the clap.
      hit(snareVoice ? kSnare : kClap, s, o::kVelGhost, false);
    }
  }

  if (fill) {
    uint8_t i = 0;
    for (int s = 0; s < 16; ++s) {
      if (!(o::kFillMask >> s & 1u)) continue;
      hit((o::kFillHighMask >> s & 1u) ? kHighTom : kMidTom, s, o::kFillVelocity[i++], false);
    }
  }

  const o::HatKit& kit = o::kHatKits[canonical ? o::kCanonicalHatKit : o::hatKitFor(request.press)];
  for (int s = 0; s < 16; ++s) {
    if (fill && (o::kFillHatRest >> s & 1u)) continue;
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (kit.strongMask >> s & 1u) ? o::kVelChStrong : o::kVelChWeak, false);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, o::kVelOh, false);
  }

  // Percussion on the rim lane: none in CALM and at P1; LIVELY never picks "none"; never on a
  // snare or fill step.
  if (!plain) {
    uint16_t perc = o::pick(o::kPercCells, draw(request, kTagPerc));
    if (lively && perc == 0)
      perc = o::kPercCells[1 + draw(request, kTagPerc + 1) % (o::kPercCellCount - 1u)].mask;
    for (int s = 0; s < 16; ++s)
      if ((perc >> s & 1u) && !((snare | fillSteps) >> s & 1u)) hit(kRim, s, o::kVelPerc, false);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE29_DRUMS_H
