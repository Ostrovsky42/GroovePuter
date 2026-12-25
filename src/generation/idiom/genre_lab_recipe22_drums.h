#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE22_DRUMS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE22_DRUMS_H
// Genre-lab stage 4D: drums of House recipe 22 ("Corpus") from the generated profile header.
// Plan: docs/superpowers/plans/2026-12-08-genre-lab-stage4-generator.md ("Решение 3").
//
// Kick: MEASURED (protected 0/4/8/12 always; one whole-bar cell per take from the corpus
// cells, filtered by density mean + 2 sd). Snare/clap and hats: PRIORS (genre knowledge,
// not measured). Deterministic: every choice is a hash of (deckSeed, press, tag[, bar, step]);
// no heap, no mutable statics, the profile is read by reference from flash.
//
// Included at the end of genre_idiom.h (it needs Request, IdeaPlan and mix()).

#include <cstdint>
#include <initializer_list>

#include "../../generated/genre_lab_profiles.generated.h"

namespace GenreIdiom {
namespace genre_lab {

namespace gl = ::gp::genre_lab;

// The provenance the generator was written against: regenerating the header with other
// sources must fail the build, not change the music silently.
static_assert(gl::kHouseBase.roles[0].source == gl::RoleSource::Measured, "kick must be measured");
static_assert(gl::kHouseBase.roles[1].source == gl::RoleSource::Prior, "snare must be a prior");
static_assert(gl::kHouseBase.roles[2].source == gl::RoleSource::Prior, "hat must be a prior");
static_assert(gl::kHouseBase.roles[3].source == gl::RoleSource::Prior, "ohat must be a prior");
static_assert(gl::kHouseBase.priors == &gl::kHouseBasePriors, "house.base carries drum priors");
static_assert(gl::kHouseBasePriors.hatKitCount > 0 && gl::kHouseBasePriors.hatKitCount <= gl::kMaxHatKits,
              "hat kit deck fits its stack array");

constexpr uint16_t kOffbeatMask = 0x4444;  // steps 2, 6, 10, 14

inline uint32_t draw(const Request& request, uint32_t tag, uint32_t bar = 0, uint32_t step = 0) {
  return mix(request.deckSeed * 0x9E3779B1u ^ mix(request.press * 0x85EBCA77u + tag) ^
             mix(bar * 0xC2B2AE3Du + step * 0x27D4EB2Fu + 0x165667B1u));
}

inline int popcount16(uint16_t mask) {
  int n = 0;
  for (; mask != 0; mask &= static_cast<uint16_t>(mask - 1)) ++n;
  return n;
}

// Weighted pick over cells that keep every protected step. A measured role also drops
// cells denser than mean + 2 sd of the corpus; prior cells are authored and taken as
// written. Weights accumulate in 16 bits (a measured sum may be exactly 255).
inline uint16_t pickCell(const gl::RoleProfile& role, uint32_t hash) {
  const int maxHitsX16 = role.source == gl::RoleSource::Measured
                             ? role.densityX16 + 2 * role.densitySdX16
                             : 16 * 16;
  uint16_t total = 0;
  for (uint8_t i = 0; i < role.cellCount; ++i) {
    const gl::RhythmCell& c = role.cells[i];
    if ((c.mask & role.protectedMask) != role.protectedMask) continue;
    if (popcount16(c.mask) * 16 > maxHitsX16) continue;
    total = static_cast<uint16_t>(total + c.weight);
  }
  if (total == 0) return role.protectedMask;
  uint16_t ticket = static_cast<uint16_t>(hash % total);
  for (uint8_t i = 0; i < role.cellCount; ++i) {
    const gl::RhythmCell& c = role.cells[i];
    if ((c.mask & role.protectedMask) != role.protectedMask) continue;
    if (popcount16(c.mask) * 16 > maxHitsX16) continue;
    if (ticket < c.weight) return c.mask;
    ticket = static_cast<uint16_t>(ticket - c.weight);
  }
  return role.protectedMask;
}

// The hat kit of press k: one fixed deck of the kits, walked by press. Consecutive press
// numbers never repeat a kit and 6 of them cover all kits. The deck is deliberately not
// seeded by deckSeed: on MATERIAL G deckSeed follows the attempt and changes together
// with press, which reshuffled the deck on every press (review of stage 4, finding 2).
inline uint8_t hatKitFor(const Request& request, const gl::DrumPriors& priors) {
  constexpr uint32_t kDeckSalt = 0x6A09E667u;
  const uint8_t count = priors.hatKitCount;
  if (count == 0) return 0;
  uint8_t deck[gl::kMaxHatKits];
  for (uint8_t i = 0; i < count; ++i) deck[i] = i;
  for (uint8_t i = static_cast<uint8_t>(count - 1); i > 0; --i) {
    const uint8_t j = static_cast<uint8_t>(mix(kDeckSalt * 0x2545F491u + i) % (i + 1u));
    const uint8_t t = deck[i];
    deck[i] = deck[j];
    deck[j] = t;
  }
  return deck[request.press % count];
}

inline uint16_t recipe22KickMask(const Request& request, bool singleBar) {
  enum : uint32_t { kTagKick = 1, kTagKickExtra = 4 };
  const gl::RoleProfile& kickRole = gl::kHouseBase.roles[0];
  const bool calm = request.liveliness == 0;
  const bool lively = request.liveliness == 2;
  const bool canonical = request.level == 0 && !calm && !lively;  // P1 at NORMAL
  const uint32_t bar = singleBar ? 0xFFu : request.barOrdinal;

  // Kick (measured): protected steps always; one cell per take, repeated every bar.
  uint16_t kick = kickRole.protectedMask;
  if (!calm && !canonical) kick = static_cast<uint16_t>(kick | pickCell(kickRole, draw(request, kTagKick)));
  if (lively) {
    for (int s = 0; s < 16; ++s) {
      if (kick >> s & 1u) continue;
      if (draw(request, kTagKickExtra, bar, static_cast<uint32_t>(s)) % 255u <
          static_cast<uint32_t>(kickRole.stepProb[s]))
        kick = static_cast<uint16_t>(kick | (1u << s));
    }
  }
  return kick;
}

inline void applyRecipe22Drums(const Request& request, const IdeaPlan& plan, int role,
                                  bool singleBar, DrumPatternSet& drums) {
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  enum : uint32_t { kTagSnareCell = 2, kTagVoice = 3, kTagGhost = 5 };
  const gl::VariantProfile& profile = gl::kHouseBase;
  const gl::DrumPriors& priors = *profile.priors;
  const gl::RoleProfile& kickRole = profile.roles[0];
  const gl::RoleProfile& snareRole = profile.roles[1];

  for (auto& voice : drums.voices) {
    for (auto& step : voice.steps) step = DrumStep{};
  }
  auto hit = [&](int voice, int step, uint8_t velocity, bool accent = false) {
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
  const uint32_t bar = singleBar ? 0xFFu : request.barOrdinal;

  const uint16_t kick = recipe22KickMask(request, singleBar);
  for (int s = 0; s < 16; ++s) {
    if (!(kick >> s & 1u)) continue;
    const bool prot = kickRole.protectedMask >> s & 1u;
    hit(kKick, s, prot ? priors.velKickProtected : priors.velKickOther, prot);
  }

  // Snare/clap (prior): 4 and 12 always; one cell and one voice per take.
  uint16_t snare = snareRole.protectedMask;
  if (!calm && !canonical) snare = static_cast<uint16_t>(snare | pickCell(snareRole, draw(request, kTagSnareCell)));
  const uint16_t snareCell = snare;
  const uint32_t voiceTicket = draw(request, kTagVoice) % 255u;
  const bool clap = voiceTicket < static_cast<uint32_t>(priors.voiceClapQ + priors.voiceClapSnareQ);
  const bool snareToo = voiceTicket >= static_cast<uint32_t>(priors.voiceClapQ);
  if (lively) {
    for (int s : {7, 15}) {
      if (draw(request, kTagGhost, bar, static_cast<uint32_t>(s)) % 255u <
          static_cast<uint32_t>(snareRole.stepProb[s]))
        snare = static_cast<uint16_t>(snare | (1u << s));
    }
  }
  for (int s = 0; s < 16; ++s) {
    if (!(snare >> s & 1u)) continue;
    const bool prot = snareRole.protectedMask >> s & 1u;
    // LIVELY ghosts on 7/15 that are not part of the take's cell play at half the clap.
    const uint8_t velocity = (prot || (snareCell >> s & 1u)) ? priors.velClap
                                                              : static_cast<uint8_t>(priors.velClap / 2);
    if (clap) hit(kClap, s, velocity, prot);
    if (snareToo) hit(kSnare, s, velocity, prot);
  }
  // Fill into the next phrase: only on the fill bar of a long enough phrase, never CALM.
  const uint8_t phraseBars = request.phraseBars == 0 ? 4 : request.phraseBars;
  const bool fill = !singleBar && !calm && priors.snareFillPhraseBar >= 1 &&
                    role == priors.snareFillPhraseBar - 1 && phraseBars >= priors.snareFillPhraseBar &&
                    (plan.idea == Idea::Original || plan.idea == Idea::Turnaround ||
                     plan.idea == Idea::LowHighAnswer);
  if (fill) {
    uint8_t velocity = 62;
    for (int s = 0; s < 16; ++s) {
      if (!(priors.snareFillMask >> s & 1u)) continue;
      hit(kSnare, s, velocity);
      velocity = static_cast<uint8_t>(velocity + 16);
    }
  }

  // Hats (prior): one kit per take; closed and open never share a step (header data).
  const gl::HatKit& kit = priors.hatKits[canonical ? 0 : hatKitFor(request, priors)];
  for (int s = 0; s < 16; ++s) {
    if (kit.closedMask >> s & 1u)
      hit(kClosedHat, s, (kOffbeatMask >> s & 1u) ? priors.velChOffbeat : priors.velChOther);
    else if (kit.openMask >> s & 1u)
      hit(kOpenHat, s, priors.velOh);
  }
}

}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_RECIPE22_DRUMS_H
