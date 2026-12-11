#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_CELL_SYNTHS_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_CELL_SYNTHS_H
// Genre-lab "Corpus+" synths: bass (Synth A) and Synth B written from rhythm cells whose notes
// are chord functions (root, third, fifth, ...) of the harmony of each step (Request::chords:
// the Graph route when it is active, otherwise the recipe's progression). The bass is coupled
// to the kick of the bar. Tables live in genre_lab_recipeNN_synths.h; this header is the one
// writer they share. Proposal: docs/design/2026-12-10-genre-lab-synths-ukg-chip.md.
//
// Steps are 0-based (the UI shows step + 1). Deterministic: the cells walk a fixed deck by press
// (dealPair), a fallback pick is a hash of (deckSeed, press, tag); no heap, no mutable statics,
// the tables live in flash. Included at the end of genre_idiom.h after the drums (it reuses
// GenreIdiom::genre_lab::draw).

#include <cstdint>

namespace GenreIdiom {
namespace genre_lab {
namespace cells {

// Chord functions. Every tone is taken from StepChords of the step it sounds on.
enum Tone : uint8_t {
  kRoot = 0,
  kOctave,    // the root an octave up
  kSecond,    // the scale step above the root (the ninth, an octave down)
  kThird,
  kFourth,
  kFifth,
  kSeventh,   // falls back to the fifth when the chord has no seventh
  kNinth,     // the second an octave up
  kApproach,  // the chord tone under the octave: the seventh, else the fifth
  kToneCount,
};

enum : uint8_t {
  kAccent = 1,
  kSlide = 2,  // glide from this note into the next note of the bar
};

struct Note {
  uint8_t step;  // 0..15
  uint8_t len;   // steps; cut at the next note
  uint8_t tone;  // Tone
  uint8_t velocity;
  uint8_t flags;
};

// A cell: one note list per phrase role (bar % 4); a role may repeat a list.
struct Cell {
  const Note* notes[4];
  uint8_t counts[4];
  uint8_t weight;      // percent within its table
  uint8_t familyMask;  // kick families the cell is drawn for (bit f); 0xFF = all
};

struct Register {
  uint8_t low;
  uint8_t high;
};

template <unsigned N>
constexpr unsigned weightSum(const Cell (&table)[N]) {
  unsigned sum = 0;
  for (unsigned i = 0; i < N; ++i) sum += table[i].weight;
  return sum;
}

// One (bass cell, Synth B cell) pair per press from a pair deck. A cycle holds every pair of a
// bass cell the kick `family` allows with a Synth B cell once (C = A x NL pairs, C presses), in
// an order drawn by weight (pair weight = bass weight x Synth B weight: heavier pairs tend to
// come first). A deck of at least kHalvedDeck pairs is split once into two fixed halves and
// every cycle plays the first half, then the second, so a cycle boundary always goes from the
// second half to the first and no pair comes back right after it. The deck is seeded by the
// cycle number and `tag`, not by deckSeed: on the MATERIAL phrase path deckSeed changes with
// every press, so a deck seeded by it would not walk (the Corpus drum decks walk by press for
// the same reason). Every deck dealt here holds at least 8 pairs and every Synth B table at
// least 3 cells: a shuffled pair deck has no period of two presses, so no hidden A/B
// alternation (checked by the parity index in the host tests). Over a cycle every pair sounds
// once; the weights order the cycle, they do not make a pair repeat.
constexpr unsigned kMaxDeck = 8;
constexpr unsigned kMaxPairs = 32;
constexpr unsigned kHalvedDeck = 10;  // decks of at least this many pairs play in two halves

template <unsigned NB, unsigned NL>
inline void dealPair(const Cell (&bassTable)[NB], const Cell (&leadTable)[NL], uint8_t family,
                     const Request& request, uint32_t tag, const Cell*& bassOut,
                     const Cell*& leadOut) {
  static_assert(NB <= kMaxDeck && NL <= kMaxDeck && NB * NL <= kMaxPairs,
                "a pair deck fits its stack arrays");
  bassOut = &bassTable[0];
  leadOut = &leadTable[0];
  uint8_t bass[kMaxPairs];
  uint8_t lead[kMaxPairs];
  uint16_t weight[kMaxPairs];
  unsigned count = 0;
  for (unsigned i = 0; i < NB; ++i) {
    if (!(bassTable[i].familyMask & (1u << family))) continue;
    for (unsigned j = 0; j < NL; ++j) {
      bass[count] = static_cast<uint8_t>(i);
      lead[count] = static_cast<uint8_t>(j);
      weight[count] = static_cast<uint16_t>(bassTable[i].weight * leadTable[j].weight);
      ++count;
    }
  }
  if (count == 0) return;
  // The fixed halves: a shuffle that does not depend on the cycle.
  uint8_t order[kMaxPairs];
  for (unsigned k = 0; k < count; ++k) order[k] = static_cast<uint8_t>(k);
  for (unsigned k = count - 1; k > 0; --k) {
    const unsigned j = mix(tag * 0x2545F491u + k * 0x27D4EB2Fu + count) % (k + 1u);
    const uint8_t swap = order[k];
    order[k] = order[j];
    order[j] = swap;
  }
  const uint32_t cycle = request.press / count;
  const uint32_t position = request.press % count;
  // Small decks (LIVELY) are one block: halves of three or four pairs would give the deck a
  // short period of their own.
  const unsigned firstHalf = count >= kHalvedDeck ? (count + 1) / 2 : count;
  const unsigned begin = position < firstHalf ? 0 : firstHalf;
  const unsigned end = position < firstHalf ? firstHalf : count;
  // Weighted draw without replacement inside the half, up to `position`.
  bool used[kMaxPairs] = {};
  uint32_t seed = mix(cycle * 0x85EBCA77u + tag * 0x9E3779B1u + begin);
  for (unsigned slot = begin; slot <= position; ++slot) {
    uint32_t total = 0;
    for (unsigned k = begin; k < end; ++k)
      if (!used[k]) total += weight[order[k]];
    seed = mix(seed + 0x9E3779B9u);
    uint32_t ticket = total == 0 ? 0 : seed % total;
    for (unsigned k = begin; k < end; ++k) {
      if (used[k]) continue;
      if (total == 0 || ticket < weight[order[k]]) {
        used[k] = true;
        if (slot == position) {
          bassOut = &bassTable[bass[order[k]]];
          leadOut = &leadTable[lead[order[k]]];
        }
        break;
      }
      ticket -= weight[order[k]];
    }
  }
}

// The pitch class of a chord function at one step (0xFF: the chord has no such tone).
inline uint8_t tonePc(const StepChord& chord, uint8_t tone, bool bass) {
  switch (tone) {
    case kRoot:
    case kOctave: return chord.rootPc;
    case kSecond:
    case kNinth: return bass ? chord.rootPc : chord.ninthPc;
    case kThird: return chord.thirdPc;
    case kFourth: return bass ? chord.fifthPc : chord.fourthPc;
    case kFifth: return chord.fifthPc;
    case kSeventh:
    case kApproach: return chord.seventhPc != kNoPc ? chord.seventhPc : chord.fifthPc;
    default: return chord.rootPc;
  }
}

// Semitones above the root at which a chord function sounds (before the register fold).
inline int toneHeight(const StepChord& chord, uint8_t tone, uint8_t pc) {
  int interval = (static_cast<int>(pc) - chord.rootPc + 12) % 12;
  if (tone == kOctave) interval = 12;
  if (tone == kNinth) interval += 12;
  return interval;
}

// The pitch of a tone: the root in [low, low + 11], the tone above it, folded an octave down
// while it is above `high` and up while it is below `low`.
inline int tonePitch(const StepChord& chord, uint8_t tone, bool bass, Register reg) {
  uint8_t pc = tonePc(chord, tone, bass);
  if (pc > 11) pc = chord.rootPc;
  const int root = reg.low + (static_cast<int>(chord.rootPc) - reg.low % 12 + 12) % 12;
  int pitch = root + toneHeight(chord, tone, pc);
  while (pitch > reg.high) pitch -= 12;
  while (pitch < reg.low) pitch += 12;
  return pitch;
}

inline uint16_t onsetMask(const SynthPattern& pattern) {
  uint16_t mask = 0;
  for (int s = 0; s < SynthPattern::kSteps; ++s) {
    const SynthStep& st = pattern.steps[s];
    const bool tied = s > 0 && st.slide && st.note >= 0 && pattern.steps[s - 1].note == st.note;
    if (st.note >= 0 && !tied) mask = static_cast<uint16_t>(mask | (1u << s));
  }
  return mask;
}

inline uint16_t kickMaskOf(const DrumPatternSet& drums) {
  uint16_t mask = 0;
  for (int s = 0; s < DrumPattern::kSteps && s < 16; ++s)
    if (drums.voices[0].steps[s].hit) mask = static_cast<uint16_t>(mask | (1u << s));
  return mask;
}

// The phrase role of this bar (A A' A B); a single looping bar plays role 0.
inline uint8_t roleOf(const Request& request) {
  if (request.barOrdinal == kNoBarOrdinal) return 0;
  if (request.phraseBars == 2) return (request.barOrdinal % 2) ? 3 : 0;
  return static_cast<uint8_t>(request.barOrdinal % 4);
}

// The tonic chord of the project key when the caller gave no harmony.
inline StepChord tonicChord(const Request& request) {
  StepChord chord{};
  const auto scale = GroovePuterRhythm::scaleDefinitionFor(request.scale);
  const int root = request.rootPitchClass % 12;
  auto degreePc = [&](int degree, int fallback) -> uint8_t {
    if (scale.intervals == nullptr || scale.count != 7)
      return static_cast<uint8_t>((root + fallback) % 12);
    return static_cast<uint8_t>((root + scale.intervals[degree % 7]) % 12);
  };
  chord.rootPc = static_cast<uint8_t>(root);
  chord.ninthPc = degreePc(1, 2);
  chord.thirdPc = degreePc(2, 3);
  chord.fourthPc = degreePc(3, 5);
  chord.fifthPc = degreePc(4, 7);
  chord.seventhPc = degreePc(6, 10);
  chord.chordPcs = static_cast<uint16_t>((1u << chord.rootPc) | (1u << chord.thirdPc) |
                                         (1u << chord.fifthPc) | (1u << chord.seventhPc));
  return chord;
}

inline const StepChord& chordAt(const Request& request, const StepChord& fallback, uint8_t step) {
  if (request.chords == nullptr || !request.chords->valid) return fallback;
  return request.chords->steps[step & 15u];
}

// Writes one bar of notes into `pattern` (cleared first). `avoid`: steps the part must not
// attack (a note there moves one step later when that step is free, else one step earlier, else
// it is dropped).
// `force`: steps that must attack the root (length 1, the kick lock) when the cell leaves them
// empty. rootOnChordChange: the first note of the bar and the first note under each new chord
// root play that root. Returns the onset mask actually written.
inline uint16_t writePart(const Request& request, const Note* notes, uint8_t count, bool bass,
                          Register reg, uint16_t avoid, uint16_t force, uint8_t forceVelocity,
                          bool rootOnChordChange, SynthPattern& pattern) {
  for (auto& st : pattern.steps) st = SynthStep{};
  const StepChord fallback = tonicChord(request);
  struct Planned {
    uint8_t step, len, tone, velocity, flags;
  } planned[16];
  uint8_t plannedCount = 0;
  uint16_t used = 0;
  for (uint8_t i = 0; i < count && plannedCount < 16; ++i) {
    uint8_t step = notes[i].step;
    if (step > 15) continue;
    if (avoid >> step & 1u) {
      // One step later, else one step earlier, else the note is dropped.
      const uint8_t later = static_cast<uint8_t>(step + 1);
      const uint8_t earlier = static_cast<uint8_t>(step - 1);
      if (later <= 15 && !(avoid >> later & 1u) && !(used >> later & 1u))
        step = later;
      else if (step > 0 && !(avoid >> earlier & 1u) && !(used >> earlier & 1u))
        step = earlier;
      else
        continue;
    }
    if (used >> step & 1u) continue;
    used = static_cast<uint16_t>(used | (1u << step));
    planned[plannedCount++] = {step, notes[i].len, notes[i].tone, notes[i].velocity, notes[i].flags};
  }
  for (uint8_t s = 0; s < 16 && plannedCount < 16; ++s) {
    if (!(force >> s & 1u) || (used >> s & 1u) || (avoid >> s & 1u)) continue;
    used = static_cast<uint16_t>(used | (1u << s));
    planned[plannedCount++] = {s, 1, kRoot, forceVelocity, 0};
  }
  // In step order, so every length is cut at the next onset.
  for (uint8_t a = 1; a < plannedCount; ++a) {
    const Planned value = planned[a];
    uint8_t b = a;
    while (b > 0 && planned[b - 1].step > value.step) {
      planned[b] = planned[b - 1];
      --b;
    }
    planned[b] = value;
  }
  int pitch[16];
  uint8_t lastRoot = kNoPc;
  for (uint8_t i = 0; i < plannedCount; ++i) {
    Planned& p = planned[i];
    const uint8_t rootHere = chordAt(request, fallback, p.step).rootPc;
    if (rootOnChordChange && rootHere != lastRoot && p.tone != kOctave) p.tone = kRoot;
    lastRoot = rootHere;
    pitch[i] = tonePitch(chordAt(request, fallback, p.step), p.tone, bass, reg);
  }
  uint8_t slideOut[16] = {};
  for (uint8_t i = 0; i < plannedCount; ++i) {
    const Planned& p = planned[i];
    const uint8_t next = i + 1 < plannedCount ? planned[i + 1].step : 16;
    uint8_t len = p.len == 0 ? 1 : p.len;
    if (p.step + len > next) len = static_cast<uint8_t>(next - p.step);
    detail::place(pattern, p.step, pitch[i], len, p.velocity, (p.flags & kAccent) != 0);
    // A slide into the same pitch would tie the two notes and eat the second attack (an
    // octave folded back onto the root): slide only into another pitch.
    if ((p.flags & kSlide) && next < 16 && pitch[i + 1] != pitch[i]) slideOut[p.step] = 1;
  }
  detail::connectSlides(pattern, slideOut);
  return used;
}

}  // namespace cells
}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_CELL_SYNTHS_H
