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

// Weighted pick among the cells allowed for `family`; the weights of the allowed cells are
// renormalised. Returns the first allowed cell when the hash lands nowhere.
template <unsigned N>
inline const Cell& pickCell(const Cell (&table)[N], uint8_t family, uint32_t hash) {
  unsigned total = 0;
  for (unsigned i = 0; i < N; ++i)
    if (table[i].familyMask & (1u << family)) total += table[i].weight;
  if (total == 0) return table[0];
  unsigned ticket = hash % total;
  for (unsigned i = 0; i < N; ++i) {
    if (!(table[i].familyMask & (1u << family))) continue;
    if (ticket < table[i].weight) return table[i];
    ticket -= table[i].weight;
  }
  return table[0];
}

// Deck order of a table: heaviest cell first, ties in table order.
constexpr unsigned kMaxDeck = 8;
template <unsigned N>
inline void weightOrder(const Cell (&table)[N], uint8_t (&order)[kMaxDeck]) {
  static_assert(N <= kMaxDeck, "a cell deck fits its stack arrays");
  for (unsigned i = 0; i < N; ++i) order[i] = static_cast<uint8_t>(i);
  for (unsigned i = 1; i < N; ++i)
    for (unsigned k = i; k > 0 && table[order[k]].weight > table[order[k - 1]].weight; --k) {
      const uint8_t swap = order[k];
      order[k] = order[k - 1];
      order[k - 1] = swap;
    }
}

// One (bass cell, Synth B cell) pair per press, walked by press like the Corpus drum decks
// (the MATERIAL phrase path changes deckSeed with every press, so a deck seeded by it would not
// walk). Bass: slot (2 * press + press / 6) % A over the A cells the kick `family` allows, in
// weight order. Synth B: slot (3 * press + press / 6) % NL in weight order. The walk was chosen by
// enumerating every window of 8 presses, consecutive (MATERIAL, steps G) and odd only (Song
// TAKE), for every table size used here: at least 7 of 8 pairs differ in each window for 5 x 4,
// 3 x 5 and 2 x 5 cells. The weights set the order of the deck, not how often a cell sounds.
// No parity alternation.
template <unsigned NB, unsigned NL>
inline void dealPair(const Cell (&bassTable)[NB], const Cell (&leadTable)[NL], uint8_t family,
                     const Request& request, const Cell*& bassOut, const Cell*& leadOut) {
  uint8_t bassOrder[kMaxDeck];
  uint8_t leadOrder[kMaxDeck];
  weightOrder(bassTable, bassOrder);
  weightOrder(leadTable, leadOrder);
  uint8_t allowed[kMaxDeck];
  unsigned allowedCount = 0;
  for (unsigned k = 0; k < NB; ++k)
    if (bassTable[bassOrder[k]].familyMask & (1u << family)) allowed[allowedCount++] = bassOrder[k];
  const uint32_t press = request.press;
  const uint32_t walk = press / 6u;
  bassOut = &bassTable[allowedCount == 0 ? 0 : allowed[(2u * press + walk) % allowedCount]];
  leadOut = &leadTable[leadOrder[(3u * press + walk) % NL]];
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
  uint8_t slideOut[16] = {};
  uint8_t lastRoot = kNoPc;
  for (uint8_t i = 0; i < plannedCount; ++i) {
    Planned p = planned[i];
    const uint8_t rootHere = chordAt(request, fallback, p.step).rootPc;
    if (rootOnChordChange && rootHere != lastRoot && p.tone != kOctave) p.tone = kRoot;
    lastRoot = rootHere;
    const uint8_t next = i + 1 < plannedCount ? planned[i + 1].step : 16;
    uint8_t len = p.len == 0 ? 1 : p.len;
    if (p.step + len > next) len = static_cast<uint8_t>(next - p.step);
    const int pitch = tonePitch(chordAt(request, fallback, p.step), p.tone, bass, reg);
    detail::place(pattern, p.step, pitch, len, p.velocity, (p.flags & kAccent) != 0);
    if ((p.flags & kSlide) && next < 16) slideOut[p.step] = 1;
  }
  detail::connectSlides(pattern, slideOut);
  return used;
}

}  // namespace cells
}  // namespace genre_lab
}  // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_LAB_CELL_SYNTHS_H
