#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_MOTIF_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_MOTIF_H

#include <cstdlib>
#include <initializer_list>

#include "genre_lab_cell_synths.h"

namespace GenreIdiom {
namespace genre_lab {
namespace motif {

struct Hit {
  uint8_t step;
  uint8_t length;
};

struct Rhythm {
  Hit hits[4];
  uint8_t count;
};

using Contour = int8_t[4];

constexpr int kMaxLeap = 7;

inline uint16_t chordMask(const StepChord& chord) {
  if (chord.chordPcs) return chord.chordPcs;
  uint16_t mask = (1u << chord.rootPc) | (1u << chord.thirdPc) | (1u << chord.fifthPc);
  if (chord.seventhPc < 12) mask |= 1u << chord.seventhPc;
  return mask;
}

inline uint16_t guideMask(const StepChord& chord, bool seventh) {
  const uint16_t tones = chordMask(chord);
  const uint8_t pc = seventh ? cells::tonePc(chord, cells::kSeventh, false) : chord.thirdPc;
  const uint16_t guide = tones & (1u << pc);
  return guide ? guide : tones;
}

inline bool reachable(uint16_t tones, int from, cells::Register reg) {
  int first = from - kMaxLeap;
  if (first < reg.low) first = reg.low;
  for (int pitch = first; pitch <= reg.high && pitch <= from + kMaxLeap; ++pitch)
    if (tones >> (pitch % 12) & 1u) return true;
  return false;
}

inline uint16_t cadenceMask(const StepChord& chord) {
  return chordMask(chord) & ((1u << chord.rootPc) | (1u << chord.thirdPc));
}

inline int nearest(uint16_t tones, int target, cells::Register reg, int previous = -1,
                   uint16_t landing = 0) {
  int best = -1;
  for (int pitch = reg.low; pitch <= reg.high; ++pitch) {
    if (!(tones >> (pitch % 12) & 1u)) continue;
    if (previous >= 0 && std::abs(pitch - previous) > kMaxLeap) continue;
    if (landing && !reachable(landing, pitch, reg)) continue;
    if (best < 0 || std::abs(pitch - target) < std::abs(best - target)) best = pitch;
  }
  return best;
}

inline int ladderPitch(uint16_t tones, int home, int offset) {
  int pitch = home;
  const int direction = offset < 0 ? -1 : 1;
  for (int i = 0; i < std::abs(offset); ++i) pitch = cells::scaleNeighbor(pitch, direction, tones);
  return pitch;
}

// A short weak attack can approach the following chord tone by one scale degree.
inline int passingPitch(const Request& request, const StepChord& chord, const Hit& hit,
                        int pitch, int previous, int target) {
  if (hit.length != 1 || hit.step % 4 == 0) return pitch;
  const uint16_t scale = chord.scalePcs ? chord.scalePcs : cells::scaleMask(request);
  if (pitch == target) return pitch;
  const int direction = pitch > target ? 1 : -1;
  const int passing = cells::scaleNeighbor(target, direction, scale);
  if ((chordMask(chord) >> ((passing + 12) % 12) & 1u) ||
      std::abs(target - passing) > kMaxLeap ||
      (previous >= 0 && std::abs(previous - passing) > kMaxLeap)) return pitch;
  return passing;
}

// Write one bar from a fixed phrase-wide home. The guide, when present, precedes the cell.
// Nothing sounds from step `barEnd` on (16 = the whole bar); every attack must lie before it.
inline void write(const Request& request, Rhythm rhythm, const Contour& contour,
                  int home, int homeOffset, int direction, int lastOffset,
                  bool cadence, const Hit* guide, bool guideOnly, cells::Register reg,
                  uint16_t avoid, uint8_t barEnd, SynthPattern& pattern) {
  Hit hits[5];
  uint8_t count = 0;
  if (guide != nullptr) hits[count++] = *guide;
  for (uint8_t i = 0; i < rhythm.count; ++i) hits[count++] = rhythm.hits[i];

  if (count == 0) {
    for (auto& step : pattern.steps) step = SynthStep{};
    return;
  }

  // Preserve the cell unless its first attack collides. Try the nearest free
  // step before the second attack, preferring a later step at equal distance.
  const int first = hits[0].step;
  const int limit = count > 1 ? hits[1].step : barEnd;
  if (avoid >> first & 1u) {
    for (int distance = 1; distance < 16; ++distance) {
      const int later = first + distance;
      const int earlier = first - distance;
      if (later < limit && !(avoid >> later & 1u)) {
        hits[0].step = static_cast<uint8_t>(later);
        break;
      }
      if (earlier >= 0 && !(avoid >> earlier & 1u)) {
        hits[0].step = static_cast<uint8_t>(earlier);
        break;
      }
    }
  }

  const StepChord fallback = cells::tonicChord(request);
  int offset = homeOffset;
  int pitches[5];
  int previous = -1;
  for (uint8_t i = 0; i < count; ++i) {
    const auto& chord = cells::chordAt(request, fallback, hits[i].step);
    const uint16_t tones = chordMask(chord);
    const bool guideNote = guideOnly || (guide != nullptr && i == 0);
    const bool ending = cadence && i + 1 == count;
    uint16_t choice = tones;
    int target = previous < 0 ? home : previous;
    if (guideNote) {
      choice = guideMask(chord, i != 0);
    } else if (ending) {
      choice = cadenceMask(chord);
    } else {
      const uint8_t index = guide != nullptr ? i - 1 : i;
      offset += direction * contour[index];
      const int anchor = nearest(tones, home, reg);
      target = ladderPitch(tones, anchor, offset);
    }
    uint16_t landing = 0;
    if (i + 2 == count && (guideOnly || cadence)) {
      const auto& nextChord = cells::chordAt(request, fallback, hits[i + 1].step);
      landing = guideOnly ? guideMask(nextChord, true) : cadenceMask(nextChord);
    }
    int pitch = nearest(choice, target, reg, previous, landing);
    if (pitch < 0 && landing) pitch = nearest(choice, target, reg, previous);
    if (pitch < 0) pitch = nearest(tones, target, reg, previous);
    if (lastOffset != 0 && i + 1 == count && pitch >= 0) {
      // Vary the rung that was actually reachable under this chord.
      const int direction = lastOffset > 0 ? 1 : -1;
      for (int delta : {direction, -direction}) {
        const int varied = ladderPitch(tones, pitch, delta);
        if (varied >= reg.low && varied <= reg.high &&
            (previous < 0 || std::abs(varied - previous) <= kMaxLeap)) {
          pitch = varied;
          break;
        }
      }
    }
    pitches[i] = pitch;
    previous = pitch;
  }

  if (request.level != 0 && !guideOnly) {
    for (uint8_t i = guide != nullptr ? 1 : 0; i + 1 < count; ++i) {
      const auto& chord = cells::chordAt(request, fallback, hits[i].step);
      const int pitch = passingPitch(request, chord, hits[i], pitches[i],
                                     i == 0 ? -1 : pitches[i - 1], pitches[i + 1]);
      if (pitch != pitches[i] && pitch >= reg.low && pitch <= reg.high) {
        pitches[i] = pitch;
        break;
      }
    }
  }

  for (auto& step : pattern.steps) step = SynthStep{};
  for (uint8_t i = 0; i < count; ++i) {
    const uint8_t end = i + 1 < count ? hits[i + 1].step : barEnd;
    const uint8_t room = end - hits[i].step;
    const uint8_t length = hits[i].length < room ? hits[i].length : room;
    detail::place(pattern, hits[i].step, pitches[i], length, i == 0 ? 84 : 78, false);
  }
}

// ---- One table set per recipe; the phrase form, the space and the decks are shared.

struct BassCell {
  const cells::Note* notes;
  uint8_t count;
};

// Song: phrase, answer, phrase with another end, cadence. Loop: the phrase three times, cadence.
enum class Form : uint8_t { Song = 0, Loop };

// Space: one place of the phrase falls silent early.
enum Breath : uint8_t {
  kNoBreath = 0,
  kShortReturn,   // bar 3 drops the last note of the phrase
  kShortAnswer,   // the answer is only its last note
  kEarlyCadence,  // the cadence ends by step 11
  kAnyBreath,     // one of the three, changing from turn to turn
};

// What Synth B plays. There is no setting of its own: LIVELY decides.
enum class Role : uint8_t {
  Guide = 0,  // CALM: two long guide tones a bar
  Mix,        // NORMAL: the phrase, a guide tone before the answer and the cadence
  Melody,     // LIVELY: the phrase alone
};

constexpr Role roleFor(uint8_t liveliness) {
  return liveliness == 0 ? Role::Guide : liveliness == 2 ? Role::Melody : Role::Mix;
}

constexpr uint8_t kApproachStep = 14;     // the only step of a kNextRootApproach note
constexpr uint8_t kCadenceEnd = 12;       // kEarlyCadence: nothing sounds from this step on
constexpr uint8_t kMinGuideLength = 3;    // MIX: a shorter guide note is left out
constexpr uint8_t kContourCount = 6;
constexpr uint8_t kLivelyPhraseCount = 3;

struct Style {
  cells::Register bassRegister;
  cells::Register leadRegister;
  int home;
  Form form;
  bool leadOverBass;       // Synth B may attack together with the bass
  uint16_t bassForbidden;  // steps the bass never attacks
  const BassCell* bass;    // [0] = CALM; LIVELY walks the others
  uint8_t bassCount;
  const Rhythm* phrases;
  uint8_t phraseCount;
  uint8_t livelyPhrases[kLivelyPhraseCount];
  const Rhythm* answers;
  uint8_t answerCount;
  const Rhythm* cadences;
  uint8_t cadenceCount;
  const Contour* contours;  // kContourCount
  uint8_t breath[4];        // NORMAL, walked by press
  uint8_t breathLively[4];
  Rhythm guide;             // two notes
  Hit mixedGuide;
};

template <unsigned N>
constexpr bool rhythmsValid(const Rhythm (&table)[N]) {
  for (unsigned i = 0; i < N; ++i) {
    if (table[i].count == 0 || table[i].count > 4) return false;
    for (unsigned k = 0; k < table[i].count; ++k) {
      const Hit& hit = table[i].hits[k];
      const unsigned end = k + 1u < table[i].count ? table[i].hits[k + 1].step : 16u;
      if (hit.length == 0 || hit.step + hit.length > end) return false;
    }
  }
  return true;
}

template <unsigned N>
constexpr bool cadencesLeaveRoom(const Rhythm (&table)[N]) {
  for (unsigned i = 0; i < N; ++i)
    if (table[i].hits[table[i].count - 1].step + 1 >= kCadenceEnd) return false;
  return true;
}

// The breath of this press. The deck shifts by one place each turn, so it never stays paired with
// the bass, answer and cadence decks.
inline uint8_t breathFor(const uint8_t (&deck)[4], uint32_t press) {
  const uint32_t place = press + press / 4;
  const uint8_t breath = deck[place % 4];
  return breath == kAnyBreath ? static_cast<uint8_t>(kShortReturn + place % 3) : breath;
}

// Writes bass and Synth B of one bar from the tables of `style`. The drums of this press are
// already written by the caller.
inline void apply(const Request& request, const Style& style, SynthPattern& bass,
                  SynthPattern& lead) {
  const bool calm = request.liveliness == 0;
  const bool lively = request.liveliness == 2;
  const uint32_t press = request.press;

  // NORMAL decks also shift between their turns, so odd press numbers alone reach every cell.
  // LIVELY walks three sets (bass, phrase, answer, cadence) against six contours.
  const uint8_t bassIndex = calm ? 0
      : lively ? static_cast<uint8_t>(1 + press % (style.bassCount - 1u))
               : static_cast<uint8_t>((press + press / 12) % style.bassCount);
  const BassCell& cell = style.bass[bassIndex];
  const uint16_t bassOnsets =
      cells::writePart(request, cell.notes, cell.count, true, style.bassRegister,
                       style.bassForbidden, 0, 0, false, bass);
  const uint16_t avoid = style.leadOverBass ? 0
                         : request.hasKeptBass ? request.keptBassMask : bassOnsets;

  const Role role = roleFor(request.liveliness);
  const bool guideOnly = role == Role::Guide;
  const uint8_t bar = cells::roleOf(request);
  const bool secondHalf = request.phraseBars == 8 && request.barOrdinal >= 4 &&
                          request.barOrdinal < 8;
  const bool loop = style.form == Form::Loop;
  const bool answer = bar == 1 && (!loop || secondHalf);
  const bool cadence = bar == 3;
  // Phrase and contour pairs stay different for at least eight presses in a row: equal phrases are
  // five (LIVELY: three) presses apart and the contour never moves by a whole turn between them.
  const uint8_t contourIndex = static_cast<uint8_t>(
      (lively ? press + press / 6 : press + 3 * (press / 30)) % kContourCount);
  Rhythm rhythm = guideOnly ? style.guide
      : answer ? style.answers[(press + secondHalf) % style.answerCount]
      : cadence ? style.cadences[press % style.cadenceCount]
      : style.phrases[lively ? style.livelyPhrases[press % kLivelyPhraseCount]
                             : press % style.phraseCount];

  uint8_t barEnd = 16;
  if (!guideOnly) {
    const uint8_t breath = breathFor(lively ? style.breathLively : style.breath, press);
    if (breath == kShortReturn && bar == 2 && rhythm.count > 1) {
      --rhythm.count;
    } else if (breath == kShortAnswer && answer) {
      rhythm.hits[0] = rhythm.hits[rhythm.count - 1];
      rhythm.count = 1;
    } else if (breath == kEarlyCadence && cadence) {
      barEnd = kCadenceEnd;
    }
  }

  const Hit* guide = nullptr;
  if (role == Role::Mix && (bar == 1 || cadence) &&
      rhythm.hits[0].step >= style.mixedGuide.step + kMinGuideLength)
    guide = &style.mixedGuide;
  const bool inverted = secondHalf && bar == 0;
  const int lastOffset = !loop && !guideOnly && !secondHalf && bar == 2 ? 1 : 0;
  write(request, rhythm, style.contours[contourIndex], style.home, inverted ? 1 : 0,
        inverted ? -1 : 1, lastOffset, cadence && !guideOnly, guide, guideOnly,
        style.leadRegister, avoid, barEnd, lead);
}

}  // namespace motif
}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_MOTIF_H
