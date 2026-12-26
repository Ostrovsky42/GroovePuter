#ifndef GROOVEPUTER_GENERATION_IDIOM_GENRE_IDIOM_H
#define GROOVEPUTER_GENERATION_IDIOM_GENRE_IDIOM_H

#include <cstdint>
#include "src/state/generation_shape_state.h"
#include <cstdlib>

#include "../../../scenes.h"
#include "../tonal/scale_catalog.h"
#include "genre_idiom_tables.h"
#include "../rhythm/rhythm_types.h"
#include "paired_groove_ideas.h"

// 0.9.18 genre idioms (prototype: Acid, LoFi, HipHop, UK garage, House).
//
// Bass (Synth A) and lead (Synth B) come from one template, so they interlock
// by construction. Synth B plays the chord stabs as one moving top voice (the
// internal synth is mono) with the template's melody notes as its peaks.
// Over a phrase the bars follow A A' A B: A' keeps the rhythm and moves the
// voice to another chord tone, B changes the ending and lands on the tonic.
// Templates are in C minor and are mapped degree by degree onto the project
// key and scale. Research: docs/superpowers/plans/2026-10-08-0918-genre-idioms-research.md
namespace GenreIdiom {

constexpr uint8_t kNoBarOrdinal = 0xFF;

// Genre-lab "Corpus+" synths (recipes 38..43): the chord of each step as absolute pitch
// classes, resolved by the caller from the current harmony (the Graph route when it is active,
// otherwise the recipe's progression). kNoPc: the chord has no such tone.
constexpr uint8_t kNoPc = 0xFF;
struct StepChord {
  uint8_t rootPc = 0;
  uint8_t thirdPc = 3;
  uint8_t fourthPc = 5;
  uint8_t fifthPc = 7;
  uint8_t seventhPc = kNoPc;
  uint8_t ninthPc = 2;
  uint16_t chordPcs = 0;  // bit n = pitch class n
  uint16_t scalePcs = 0;
};
struct StepChords {
  bool valid = false;
  StepChord steps[16]{};
};

// The "Corpus+" recipes 40..43 whose Synth B is one line built from phrase tables
// (genre_lab_motif.h); their bass may lead into the root of the next bar.
constexpr bool writesMotifSynths(uint8_t generativeMode, uint8_t recipe) {
  return (generativeMode == 15 && recipe == 40) || (generativeMode == 6 && recipe == 41) ||
         (generativeMode == 11 && recipe == 42) || (generativeMode == 1 && recipe == 43);
}

constexpr bool writesOstinato(uint8_t mode, uint8_t recipe) {
  return mode == 10 && (recipe == 0 || recipe == 23);
}

constexpr bool writesPairedGroove(uint8_t mode, uint8_t recipe) {
  return mode == 9 && (recipe == 0 || recipe == 22);
}

// The recipes whose bass and Synth B are written as chord functions of each step (they read
// Request::chords and Request::keptKickMask).
constexpr bool writesStepChordSynths(uint8_t generativeMode, uint8_t recipe) {
  return writesPairedGroove(generativeMode, recipe) || (generativeMode == 13 && recipe == 38) || (generativeMode == 8 && recipe == 39) ||
         writesMotifSynths(generativeMode, recipe);
}

struct Request {
  uint8_t generativeMode = 0;
  uint8_t recipe = 0;
  uint8_t rootPitchClass = 0;
  uint8_t scale = GroovePuterRhythm::kScaleMinor;
  uint8_t level = 1;  // template level 0..2 (P1, P2, P3)
  uint8_t barOrdinal = kNoBarOrdinal;
  uint8_t liveliness = 1;  // 0 CALM, 1 NORMAL, 2 LIVELY
  uint8_t phraseBars = 0;  // 0 = unknown (read as 4); 2 plays A B
  uint32_t salt = 0;
  uint32_t press = 0;     // successive presses walk the idea deck
  uint32_t deckSeed = 0;  // the deck's order (stable for one slot / one Melody)
  // House and Genre-lab "Corpus+" (38..43): the harmony of each step (nullptr = the key's tonic);
  // the kick of the drums this G keeps (bit s = step s), read when no drums are written or when
  // kickFromKept says the written drums are thrown away (Melody); the onsets of the bass that
  // keeps playing when only Synth B is regenerated (hasKeptBass).
  const StepChords* chords = nullptr;
  uint16_t keptKickMask = 0;
  bool kickFromKept = false;
  bool hasKeptBass = false;
  uint16_t keptBassMask = 0;
  bool draftReroll = false;
  uint8_t realizationDepth = 1;  // 0 faithful, 1 variant, 2 rework; independent of density
  GroovePuterRhythm::BarFunction barFunction = GroovePuterRhythm::BarFunction::Statement;
  uint8_t nextRootPc = kNoPc;  // motif approach or House voicing, when a next root is known
  bool takeReply = false;  // a prepared TAKE draw against the actual A, never Melody
  bool genreVocabulary = false;  // GENRE STEPS or a TAKE reply at P2/P3 NORMAL
};

namespace detail {

inline int floorDiv12(int value) {
  return value >= 0 ? value / 12 : -((11 - value) / 12);
}

// A C-minor semitone onto the project scale: same degree, same octave; a
// chromatic note keeps its offset from the degree below it.
inline int mapSemi(int semi, uint8_t scale) {
  static constexpr int8_t kMinorDegree[12] = {0, -1, 1, 2, -1, 3, -1, 4, 5, -1, 6, -1};
  const auto definition = GroovePuterRhythm::scaleDefinitionFor(scale);
  if (definition.intervals == nullptr || definition.count >= 12) return semi;
  const int octave = floorDiv12(semi);
  int pc = semi - octave * 12;
  int chroma = 0;
  while (kMinorDegree[pc] < 0) {
    --pc;
    ++chroma;
  }
  const int degree = kMinorDegree[pc];
  int mapped = 0;
  if (definition.count == 7) {
    mapped = definition.intervals[degree];
  } else {
    // Pentatonic: the scale tone nearest to the minor degree.
    static constexpr int8_t kMinor[7] = {0, 2, 3, 5, 7, 8, 10};
    int best = 99;
    for (uint8_t i = 0; i < definition.count; ++i) {
      const int distance = std::abs(definition.intervals[i] - kMinor[degree]);
      if (distance < best) {
        best = distance;
        mapped = definition.intervals[i];
      }
    }
  }
  return octave * 12 + mapped + chroma;
}

// Moves a C-minor template semitone by whole scale degrees (a chromatic note
// keeps its offset from the degree below it), so a bar follows its chord.
inline int transposeDegrees(int semi, int steps) {
  if (steps == 0) return semi;
  static constexpr int8_t kMinorDegree[12] = {0, -1, 1, 2, -1, 3, -1, 4, 5, -1, 6, -1};
  static constexpr int8_t kMinor[7] = {0, 2, 3, 5, 7, 8, 10};
  int octave = floorDiv12(semi);
  int pc = semi - octave * 12;
  int chroma = 0;
  while (kMinorDegree[pc] < 0) {
    --pc;
    ++chroma;
  }
  int degree = kMinorDegree[pc] + steps;
  while (degree < 0) {
    degree += 7;
    --octave;
  }
  octave += degree / 7;
  degree %= 7;
  return octave * 12 + kMinor[degree] + chroma;
}

inline void clear(SynthPattern& pattern) {
  for (auto& step : pattern.steps) step = SynthStep{};
}

inline void place(SynthPattern& pattern, uint8_t step, int pitch, uint8_t len,
                  uint8_t velocity, bool accent) {
  if (step >= SynthPattern::kSteps || pitch < 0 || pitch > 127) return;
  SynthStep note{};
  note.note = static_cast<int8_t>(pitch);
  note.velocity = velocity;
  note.accent = accent;
  pattern.steps[step] = note;
  for (uint8_t k = 1; k < len && step + k < SynthPattern::kSteps; ++k) {
    if (pattern.steps[step + k].note >= 0) break;
    SynthStep tie = note;
    tie.accent = false;
    tie.slide = true;  // a held note: same pitch, slid into
    pattern.steps[step + k] = tie;
  }
}

// The dataset marks a slide on the note it leaves (303); here the slide flag
// sits on the note it reaches, and the gap between them is held.
inline void connectSlides(SynthPattern& pattern, const uint8_t (&slideOut)[16]) {
  for (int step = 0; step < SynthPattern::kSteps; ++step) {
    if (!slideOut[step] || pattern.steps[step].note < 0) continue;
    int next = step + 1;
    while (next < SynthPattern::kSteps &&
           (pattern.steps[next].note < 0 ||
            (pattern.steps[next].slide && pattern.steps[next].note == pattern.steps[step].note))) {
      ++next;
    }
    if (next >= SynthPattern::kSteps) break;
    for (int gap = step + 1; gap < next; ++gap) {
      SynthStep tie = pattern.steps[step];
      tie.accent = false;
      tie.slide = true;
      pattern.steps[gap] = tie;
    }
    pattern.steps[next].slide = true;
  }
}

}  // namespace detail

// The template for a genre/recipe, or nullptr where the genre keeps the
// regular generator. House walks the same phrase deck for both recipes.
inline const IdiomVariant* variantFor(uint8_t generativeMode, uint8_t recipe,
                                      uint32_t salt, uint32_t press = 0) {
  switch (generativeMode) {
    case 0:  // Acid
      // recipe 25 (genre-lab Corpus) keeps the same bass/Synth B idioms as BASE.
      if (recipe != 0 && recipe != 25) return nullptr;
      return (press & 1u) ? &k_acid_rolling : &k_acid_chicago_jack;  // H2: alternates per G press
    case 1:  // Outrun
      // recipe 29 (genre-lab Corpus) keeps the Outrun bass/Synth B idiom of BASE.
      return (recipe == 0 || recipe == 29) ? &k_outrun_drive : nullptr;
    case 2:  // Darksynth
      // recipe 28 (genre-lab Corpus) keeps the Darksynth bass/Synth B idiom of BASE.
      return (recipe == 0 || recipe == 28) ? &k_darksynth_drive : nullptr;
    case 3:  // Electro
      // recipe 26 (genre-lab Corpus) keeps the same bass/Synth B idiom as BASE.
      return (recipe == 0 || recipe == 26) ? &k_electro_machine : nullptr;
    case 7:  // Broken
      // recipe 32 (genre-lab Corpus) keeps the Broken bass/Synth B idiom of BASE.
      return (recipe == 0 || recipe == 32) ? &k_broken_bruk : nullptr;
    case 8:  // Chip
      // recipe 33 (genre-lab Corpus) keeps the Chip bass/Synth B idiom of BASE.
      return (recipe == 0 || recipe == 33) ? &k_chip_arp : nullptr;
    case 10:  // Techno: dub-techno stab and repetition
      // recipe 23 (genre-lab Corpus) keeps the same bass/Synth B idioms as BASE.
      if (recipe != 0 && recipe != 23) return nullptr;
      return (press & 1u) ? &k_dub_minimal_space : &k_dub_deep_chord;  // H2: alternates per G press
    case 12:  // FunkSoul
      // recipe 35 (genre-lab Corpus) keeps the FunkSoul bass/Synth B idiom of BASE.
      return (recipe == 0 || recipe == 35) ? &k_funk_pocket : nullptr;
    case 14:  // DnB: four poles on one two-step core; BASE plays the dance pole.
      switch (recipe) {
        case 0: return &k_dnb_dance;
        case 18: return &k_dnb_atmos;
        case 19: return &k_dnb_funk;
        case 20: return &k_dnb_dance;
        case 21: return &k_dnb_neuro;
        case 27: return &k_dnb_dance;  // genre-lab Corpus: bass/Synth B of BASE
        default: return nullptr;
      }
    case 9:  // House: one family per phrase, shared by Original and Club Groove
      // recipe 22 (genre-lab Corpus) keeps the same bass/Synth B idioms as BASE.
      if (recipe != 0 && recipe != 22) return nullptr;
      {
        Request choice{};
        choice.press = press;
        switch (chooseGrooveIdea(choice).bass / 2) {
          case 1: return &k_house_organ_stab;
          case 2: return &k_house_deep_offbeat;
          default: return &k_house_piano_bass;
        }
      }
    case 11:  // HipHop
      // recipe 34 (genre-lab Corpus) keeps the HipHop bass/Synth B idiom of BASE.
      if (recipe == 0 || recipe == 16 || recipe == 34) return &k_boombap_golden_era;
      if (recipe == 17) return &k_boombap_dusty_jazz;
      return nullptr;
    case 13:  // UK garage
      // recipe 36 (genre-lab Corpus) keeps the UKG bass/Synth B idioms of BASE (same salt choice).
      if (recipe != 0 && recipe != 36) return nullptr;
      return (salt & 1u) ? &k_ukg_dark_skippy : &k_ukg_classic_2step;
    case 15:  // LoFi
      // recipe 37 (genre-lab Corpus) keeps the LoFi bass/Synth B idiom of BASE.
      if (recipe == 0 || recipe == 12 || recipe == 37) return &k_lofi_classic_chill;
      if (recipe == 13) return &k_lofi_drunken;
      return nullptr;
    default:
      return nullptr;
  }
}

// ---- Phrase ideas -------------------------------------------------------
//
// A press picks one IdeaPlan for the whole phrase before any bar is written;
// bass and lead read the same plan. The plan is a musical strategy over the
// same template (one primary idea, at most one secondary touch), not new
// notes: the reference corpus (docs/midi, Hotline Miami OST) varies a 4-bar
// group by repetition, a lifted or dropped register, shortening and silence,
// and keeps the bass rhythm whole.

enum class Idea : uint8_t {
  Original = 0,       // A A' A B
  LowHighAnswer,      // bar 2 lifted an octave, back down to close
  MotifSubstitution,  // one template degree swapped for another, phrase-wide
  CallResponse,       // bar 3 cut to its first half, bar 4 answers
  RegisterArc,        // a directed rise or dip over the four bars, then home
  DelayedAnswer,      // bar 4 opens with silence, the answer comes late
  Turnaround,         // bar 4 turns back into bar 1
  ReducedMotif,       // bar 3 thinned to its strong steps, bar 4 minimal
  Count,
};

enum class Ending : uint8_t {
  Tonic = 0,   // rings on the tonic
  Fifth,       // rings on the fifth
  RunUp,       // scale run into the next bar's first note
  Late,        // silence, then the tonic late in the bar
  Minimal,     // a single tonic, bass on the downbeat only
};

enum class Secondary : uint8_t {
  None = 0,
  LeadStart,     // the line starts from another chord tone
  PrimeDown,     // A' moves the line down instead of up
  FifthEnding,   // the answer lands on the fifth
};

// Phrase-wide interaction topology. The existing Idea deck remains the
// deterministic selector; this names the call/space/answer contract that all
// paired materializers share.
enum class InteractionShape : uint8_t {
  Repeat = 0,
  CallResponse,
  ShortCall,
  DelayedResponse,
  Antiphony,  // Reserved until role-level activity can be expressed safely.
};

struct IdeaPlan {
  Idea idea = Idea::Original;
  InteractionShape interactionShape = InteractionShape::Repeat;
  Secondary secondary = Secondary::None;
  uint8_t leadStart = 0;
  int8_t primeShift = 1;
  Ending ending = Ending::Tonic;
  bool arcRises = true;
  int8_t substituteFrom = -1;  // pitch class (C-minor template space)
  int8_t substituteTo = -1;
  // A set bit owns silence at that step for the corresponding phrase bar.
  // Materializers must not treat these steps as available filler capacity.
  uint16_t protectedBassSilence[4]{};
  uint16_t protectedLeadSilence[4]{};
};

inline InteractionShape interactionShapeForIdea(Idea idea) {
  switch (idea) {
    case Idea::CallResponse: return InteractionShape::CallResponse;
    case Idea::ReducedMotif: return InteractionShape::ShortCall;
    case Idea::DelayedAnswer: return InteractionShape::DelayedResponse;
    default: return InteractionShape::Repeat;
  }
}

inline const char* ideaName(Idea idea) {
  switch (idea) {
    case Idea::Original: return "ORIGINAL";
    case Idea::LowHighAnswer: return "LOW/HIGH ANSWER";
    case Idea::MotifSubstitution: return "MOTIF SUBSTITUTION";
    case Idea::CallResponse: return "CALL/RESPONSE";
    case Idea::RegisterArc: return "REGISTER ARC";
    case Idea::DelayedAnswer: return "DELAYED ANSWER";
    case Idea::Turnaround: return "TURNAROUND";
    case Idea::ReducedMotif: return "REDUCED MOTIF";
    case Idea::Count: break;
  }
  return "?";
}

inline uint32_t mix(uint32_t value) {
  value ^= value >> 16;
  value *= 0x7FEB352Du;
  value ^= value >> 15;
  value *= 0x846CA68Bu;
  value ^= value >> 16;
  return value;
}

namespace detail {

inline uint32_t field(uint32_t salt, uint32_t index) {
  return mix(salt * 0x9E3779B1u + index * 0x85EBCA77u + 1u);
}

// Idea weights by genre character and LIVELY (CALM leans to space and
// reduction, LIVELY to motion and turnarounds; NORMAL is even). Acid keeps its
// running line: a delayed answer is rare there; UKG, LoFi and HipHop favour
// space; House avoids register arcs that would turn stabs into a moving lead.
inline uint8_t ideaWeight(uint8_t generativeMode, uint8_t liveliness, Idea idea) {
  static constexpr uint8_t kBase[3][8] = {
      // ORIG LOWHI SUBST CALL ARC DELAY TURN REDUCE
      {3, 2, 3, 4, 2, 5, 2, 6},   // CALM
      {4, 4, 4, 4, 4, 4, 4, 4},   // NORMAL
      {3, 6, 4, 3, 6, 2, 6, 2},   // LIVELY
  };
  uint8_t weight = kBase[liveliness > 2 ? 2 : liveliness][static_cast<uint8_t>(idea)];
  // Genre-specific interaction-shape bias, kept beside the phrase decision
  // weights rather than the timbre/recipe tables.
  if (generativeMode == 0) {  // Acid: protect the running 303 identity.
    if (idea == Idea::CallResponse || idea == Idea::DelayedAnswer) weight = 1;
    if (idea == Idea::ReducedMotif) weight = weight > 2 ? weight - 2 : 1;
  } else if (generativeMode == 9) {  // House: repeat first, use compact replies.
    if (idea == Idea::CallResponse) weight += 1;
    if (idea == Idea::DelayedAnswer) weight = weight > 1 ? weight - 1 : 1;
  } else if (generativeMode == 13) {  // UKG: space and late pickup.
    if (idea == Idea::CallResponse) weight += 2;
    if (idea == Idea::DelayedAnswer) weight += 2;
  } else if (generativeMode == 11) {  // HipHop: short call / answer.
    if (idea == Idea::ReducedMotif || idea == Idea::CallResponse) weight += 2;
  } else if (generativeMode == 15) {  // LoFi: shortened phrases and space.
    if (idea == Idea::ReducedMotif || idea == Idea::DelayedAnswer) weight += 2;
  }
  const bool spacious = generativeMode == 11 || generativeMode == 13 || generativeMode == 15;
  if (generativeMode == 0 && idea == Idea::DelayedAnswer) weight = 1;
  if (spacious && (idea == Idea::DelayedAnswer || idea == Idea::CallResponse)) weight += 2;
  if (generativeMode == 9 && idea == Idea::RegisterArc) weight = weight > 2 ? weight - 2 : 1;
  // DnB: the lead needs silence, so call and response leads the deck.
  if (generativeMode == 14 && idea == Idea::CallResponse) weight += 4;
  if (generativeMode == 14 && idea == Idea::DelayedAnswer) weight += 2;
  return weight;
}

}  // namespace detail

// Pitch classes (C-minor template space) the level actually uses: a motif
// substitution only swaps one of them for another, so it never leaves the
// template's material.
inline uint16_t templatePitchClasses(const IdiomLevel& level, bool bassPart) {
  uint16_t mask = 0;
  const IdiomNote* notes = bassPart ? level.bass : level.melody;
  const uint8_t count = bassPart ? level.bassCount : level.melodyCount;
  for (uint8_t i = 0; i < count; ++i) mask |= 1u << (((notes[i].semi % 12) + 12) % 12);
  return mask;
}

// Successive presses deal from a deck of ten: every idea once plus two
// extra picks by weight (so CALM/LIVELY and the genre lean the deck), in a
// weighted order that never deals the same idea twice in a row. Independent
// draws repeated one idea three times in eight presses.
inline Idea ideaFromDeck(uint8_t generativeMode, uint8_t liveliness, uint32_t deckSeed,
                         uint32_t press, bool* repeatOut = nullptr) {
  constexpr uint8_t kIdeas = static_cast<uint8_t>(Idea::Count);
  constexpr uint8_t kDeck = kIdeas + 2;
  const uint32_t cycle = press / kDeck;
  const uint32_t position = press % kDeck;
  uint32_t seed = mix(deckSeed * 0x9E3779B1u + cycle * 0x85EBCA77u +
                      generativeMode * 0xC2B2AE3Du + liveliness * 0x27D4EB2Fu + 7u);
  auto next = [&]() {
    seed = mix(seed + 0x9E3779B9u);
    return seed;
  };
  auto weightOf = [&](uint8_t idea) {
    return detail::ideaWeight(generativeMode, liveliness, static_cast<Idea>(idea));
  };
  uint8_t items[kDeck];
  for (uint8_t i = 0; i < kIdeas; ++i) items[i] = i;
  uint32_t total = 0;
  for (uint8_t i = 0; i < kIdeas; ++i) total += weightOf(i);
  for (uint8_t extra = kIdeas; extra < kDeck; ++extra) {
    uint32_t pick = next() % total;
    uint8_t idea = 0;
    while (pick >= weightOf(idea)) pick -= weightOf(idea++);
    items[extra] = idea;
  }
  uint8_t order[kDeck];
  bool used[kDeck] = {};
  int last = -1;
  for (uint8_t slot = 0; slot < kDeck; ++slot) {
    uint32_t sum = 0;
    bool alternative = false;
    for (uint8_t i = 0; i < kDeck; ++i) {
      if (!used[i] && items[i] != last) alternative = true;
    }
    for (uint8_t i = 0; i < kDeck; ++i) {
      if (!used[i] && (!alternative || items[i] != last)) sum += weightOf(items[i]);
    }
    uint32_t pick = next() % sum;
    for (uint8_t i = 0; i < kDeck; ++i) {
      if (used[i] || (alternative && items[i] == last)) continue;
      if (pick < weightOf(items[i])) {
        used[i] = true;
        order[slot] = items[i];
        last = items[i];
        break;
      }
      pick -= weightOf(items[i]);
    }
  }
  if (repeatOut != nullptr) {
    *repeatOut = false;
    for (uint32_t earlier = 0; earlier < position; ++earlier) {
      if (order[earlier] == order[position]) *repeatOut = true;
    }
  }
  return static_cast<Idea>(order[position]);
}

inline IdeaPlan ideaPlanFor(const Request& request, const IdiomLevel& level) {
  IdeaPlan plan{};
  bool repeat = false;
  // A density adjustment must preserve which bar answers and which rests.
  const auto planDensity = writesPairedGroove(request.generativeMode, request.recipe)
      ? 1u : request.liveliness;
  plan.idea = ideaFromDeck(request.generativeMode, planDensity, request.deckSeed,
                           request.press, &repeat);
  // Walk the same deck. Preserve the answer/rest shape of the original idea.
  if(request.level && request.realizationDepth && GroovePuterState::liveChaos &&
     mix(request.salt ^ 0x4ed870b7u)%100 < GroovePuterState::liveChaos) {
    for (unsigned i=1;i<12;++i) {
      const auto other=ideaFromDeck(request.generativeMode,planDensity,request.deckSeed,
                                    request.press+i,nullptr);
      if(other!=plan.idea && interactionShapeForIdea(other)==interactionShapeForIdea(plan.idea)){
        plan.idea=other;
        break;
      }
    }
  }
  plan.interactionShape = interactionShapeForIdea(plan.idea);
  // One voice keeps the space, the other keeps the groove: the upper voice
  // falls silent and the bass owns that bar (CR-P0: "one voice intentionally
  // silent"; the docs/midi corpus leaves lead bars empty, never the bass).
  // protectedBassSilence stays for ANTIPHONY, which hands the call to the bass.
  if (plan.interactionShape == InteractionShape::CallResponse) {
    plan.protectedLeadSilence[2] = 0xFFFFu;   // A | A' | _ | B
  } else if (plan.interactionShape == InteractionShape::ShortCall) {
    plan.protectedLeadSilence[1] = 0xFFFFu;   // A | _ | A' | B
  } else if (plan.interactionShape == InteractionShape::DelayedResponse) {
    plan.protectedLeadSilence[2] = 0x00FFu;   // A | A' | [space + pickup] | B
  }
  plan.arcRises = (detail::field(request.salt, 2) % 2u) == 0;

  // At most one secondary touch.
  const uint32_t secondary = detail::field(request.salt, 3) % 6u;
  plan.secondary = secondary < 3 ? static_cast<Secondary>(secondary + 1) : Secondary::None;
  if (plan.secondary == Secondary::LeadStart) {
    plan.leadStart = static_cast<uint8_t>(1 + detail::field(request.salt, 4) % 3u);
  }
  if (plan.secondary == Secondary::PrimeDown) plan.primeShift = -1;

  switch (plan.idea) {
    case Idea::DelayedAnswer: plan.ending = Ending::Late; break;
    case Idea::Turnaround: plan.ending = Ending::RunUp; break;
    // A running 303 line is never cut to one note: it reduces bar 3 only.
    case Idea::ReducedMotif:
      plan.ending = level.bassCount >= 10 ? Ending::Tonic : Ending::Minimal;
      break;
    default:
      plan.ending = plan.secondary == Secondary::FifthEnding ? Ending::Fifth : Ending::Tonic;
      break;
  }

  // A fifth ending means nothing to an idea with its own ending: it starts
  // the line from another chord tone instead.
  if (plan.secondary == Secondary::FifthEnding && plan.ending != Ending::Tonic &&
      plan.ending != Ending::Fifth) {
    plan.secondary = Secondary::LeadStart;
    plan.leadStart = static_cast<uint8_t>(1 + detail::field(request.salt, 4) % 3u);
  }

  // The second deal of an idea in one deck plays it the other way round.
  if (repeat) {
    plan.primeShift = static_cast<int8_t>(-plan.primeShift);
    plan.leadStart = static_cast<uint8_t>((plan.leadStart + 2u) & 3u);
    plan.arcRises = !plan.arcRises;
  }

  if (plan.idea == Idea::MotifSubstitution) {
    // Swap one non-root degree of the bass for another degree the template
    // already uses (root stays the anchor).
    const uint16_t used = templatePitchClasses(level, true) | templatePitchClasses(level, false);
    int8_t from[12];
    int fromCount = 0;
    for (int pc = 1; pc < 12; ++pc) {
      if (templatePitchClasses(level, true) & (1u << pc)) from[fromCount++] = static_cast<int8_t>(pc);
    }
    int8_t to[12];
    int toCount = 0;
    for (int pc = 1; pc < 12; ++pc) {
      if (used & (1u << pc)) to[toCount++] = static_cast<int8_t>(pc);
    }
    if (fromCount > 0 && toCount > 1) {
      plan.substituteFrom = from[detail::field(request.salt, 5) % fromCount];
      for (int attempt = 0; attempt < toCount; ++attempt) {
        const int8_t candidate = to[(detail::field(request.salt, 6) + attempt) % toCount];
        if (candidate != plan.substituteFrom) {
          plan.substituteTo = candidate;
          break;
        }
      }
    }
    if (plan.substituteTo < 0) plan.idea = Idea::Original;
  }
  return plan;
}

// Per-bar shape of an idea: octave offsets, chord-tone rank shift of the
// lead, how much of the bar plays, and whether this is the answer bar.
struct BarShape {
  int bassOctave = 0;
  int leadRank = 0;
  uint8_t keepFrom = 0;   // first step that plays
  uint8_t keepTo = 16;    // steps from here on are silent (before the ending)
  bool strongOnly = false;
  bool answer = false;
};

inline BarShape barShapeFor(const IdeaPlan& plan, int role, int bassBase) {
  BarShape shape{};
  shape.answer = role == 3;
  const int prime = plan.primeShift;
  switch (plan.idea) {
    case Idea::Original:
    case Idea::MotifSubstitution:
    case Idea::Turnaround:
    case Idea::DelayedAnswer:
      if (role == 1) shape.leadRank = prime;
      break;
    case Idea::LowHighAnswer:
      if (role == 1) {
        shape.bassOctave = 12;
        shape.leadRank = prime > 0 ? 2 : 1;
      }
      break;
    case Idea::CallResponse:
      if (role == 1) shape.leadRank = prime;
      break;
    case Idea::RegisterArc:
      if (plan.arcRises) {
        static constexpr int kRank[4] = {-1, 0, 1, 0};
        shape.leadRank = kRank[role];
        if (role == 2) shape.bassOctave = 12;
      } else {
        static constexpr int kRank[4] = {0, -1, 0, 0};
        shape.leadRank = kRank[role];
        if (role == 1 && bassBase - 12 >= 28) shape.bassOctave = -12;
      }
      break;
    case Idea::ReducedMotif:
      if (role == 1) shape.leadRank = prime;
      if (role == 2) shape.strongOnly = true;
      break;
    case Idea::Count:
      break;
  }
  return shape;
}

inline void applyTwoStepBreakDrums(const Request& request, const IdeaPlan& plan, int role,
                                   bool singleBar, DrumPatternSet& drums);
namespace genre_lab {
// Genre-lab House recipe 22: drums from the corpus profile (genre_lab_recipe22_drums.h).
inline void applyRecipe22Drums(const Request& request, const IdeaPlan& plan, int role,
                                  bool singleBar, DrumPatternSet& drums);
// Genre-lab Techno recipe 23: drums from genre tables (genre_lab_recipe23_drums.h).
inline void applyRecipe23Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Rave recipe 24: drums from genre tables (genre_lab_recipe24_drums.h).
inline void applyRecipe24Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Acid recipe 25: drums from genre tables (genre_lab_recipe25_drums.h).
inline void applyRecipe25Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Electro recipe 26: drums from genre tables (genre_lab_recipe26_drums.h).
inline void applyRecipe26Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab DnB recipe 27: drums from genre tables (genre_lab_recipe27_drums.h).
inline void applyRecipe27Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Darksynth recipe 28: drums from genre tables (genre_lab_recipe28_drums.h).
inline void applyRecipe28Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Synthwave recipe 29: drums from genre tables (genre_lab_recipe29_drums.h).
inline void applyRecipe29Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Reggae recipe 30: drums from genre tables (genre_lab_recipe30_drums.h).
inline void applyRecipe30Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Trip-Hop recipe 31: drums from genre tables (genre_lab_recipe31_drums.h).
inline void applyRecipe31Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Broken recipe 32: drums from genre tables (genre_lab_recipe32_drums.h).
inline void applyRecipe32Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Chip recipe 33: drums from genre tables (genre_lab_recipe33_drums.h).
inline void applyRecipe33Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab HipHop recipe 34: drums from genre tables (genre_lab_recipe34_drums.h).
inline void applyRecipe34Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab FunkSoul recipe 35: drums from genre tables (genre_lab_recipe35_drums.h).
inline void applyRecipe35Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab UK garage recipe 36: drums from genre tables (genre_lab_recipe36_drums.h).
inline void applyRecipe36Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab Lo-Fi recipe 37: drums from genre tables (genre_lab_recipe37_drums.h).
inline void applyRecipe37Drums(const Request& request, DrumPatternSet& drums);
// Genre-lab UK garage recipe 38 ("Corpus+"): Corpus 36 drums, then bass and Synth B from the
// cell tables of genre_lab_recipe38_synths.h over the harmony of each step.
inline void applyRecipe38Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums);
// Genre-lab Chip recipe 39 ("Corpus+"): Corpus 33 drums, then bass and Synth B from the cell
// tables of genre_lab_recipe39_synths.h over the harmony of each step.
inline void applyRecipe39Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums);
// Genre-lab recipes 40..43 ("Corpus+"): Corpus drums, then bass and a Synth B line from the
// phrase tables of genre_lab_recipeNN_synths.h (writer: genre_lab_motif.h).
inline void applyRecipe40Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums);
inline void applyRecipe41Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums);
inline void applyRecipe42Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums);
inline void applyRecipe43Synths(const Request& request, SynthPattern& bass, SynthPattern& lead,
                                DrumPatternSet* drums);
}  // namespace genre_lab

// Writes Synth A (bass) and Synth B (lead) for one bar of the phrase. False
// (and nothing written) when the genre has no idiom.
// A bar's chord as a scale-degree shift of the template (variant progression
// by the bar's phrase role, folded to at most three degrees either way). A
// single looping bar has no phrase and keeps the template's own degrees.
inline int barDegreeShift(const IdiomVariant& variant, uint8_t barOrdinal, uint8_t phraseBars) {
  if (barOrdinal == kNoBarOrdinal) return 0;
  int role = barOrdinal % 4;
  // A two-bar phrase is statement and answer: A B.
  if (phraseBars == 2) role = (barOrdinal % 2) ? 3 : 0;
  int degreeShift = variant.progression[role];
  if (degreeShift > 3) degreeShift -= 7;
  if (degreeShift < -3) degreeShift += 7;
  return degreeShift;
}

namespace two_step {
inline void varyTemplate(const Request&, const IdeaPlan&, SynthPattern&, SynthPattern&);
}
inline void writeOstinato(const Request&, const IdeaPlan&, SynthPattern&, SynthPattern&);
inline void writePairedGroove(const Request&, uint8_t, SynthPattern&, SynthPattern&,
                              const IdeaPlan*, const DrumPatternSet* = nullptr);

inline bool apply(const Request& request, SynthPattern& bass, SynthPattern& lead,
                  IdeaPlan* planOut = nullptr, DrumPatternSet* drums = nullptr) {
  // Genre-lab "Corpus+" UK garage 38 and Chip 39: drums first (the Corpus drums of the same
  // press), then bass and Synth B as chord functions of each step, the bass coupled to the kick.
  if (request.generativeMode == 13 && request.recipe == 38) {
    genre_lab::applyRecipe38Synths(request, bass, lead, drums);
    return true;
  }
  if (request.generativeMode == 8 && request.recipe == 39) {
    genre_lab::applyRecipe39Synths(request, bass, lead, drums);
    return true;
  }
  if (request.generativeMode == 15 && request.recipe == 40) {
    genre_lab::applyRecipe40Synths(request, bass, lead, drums);
    return true;
  }
  if (request.generativeMode == 6 && request.recipe == 41) {
    genre_lab::applyRecipe41Synths(request, bass, lead, drums);
    return true;
  }
  if (request.generativeMode == 11 && request.recipe == 42) {
    genre_lab::applyRecipe42Synths(request, bass, lead, drums);
    return true;
  }
  if (request.generativeMode == 1 && request.recipe == 43) {
    genre_lab::applyRecipe43Synths(request, bass, lead, drums);
    return true;
  }
  // Genre-lab Rave recipe 24: Rave has no bass/lead idiom; only the drums are written and
  // false keeps bass and Synth B as the Rave route made them.
  if (request.generativeMode == 4 && request.recipe == 24) {
    if (drums != nullptr) genre_lab::applyRecipe24Drums(request, *drums);
    return false;
  }
  // Genre-lab Reggae recipe 30: Reggae has no bass/lead idiom either; only the drums are
  // written and false keeps bass and Synth B as the Reggae route made them.
  if (request.generativeMode == 5 && request.recipe == 30) {
    if (drums != nullptr) genre_lab::applyRecipe30Drums(request, *drums);
    return false;
  }
  // Genre-lab Trip-Hop recipe 31: Trip-Hop has no bass/lead idiom; only the drums are written
  // and false keeps bass and Synth B as the Stage 7 composition (seeded like BASE) made them.
  if (request.generativeMode == 6 && request.recipe == 31) {
    if (drums != nullptr) genre_lab::applyRecipe31Drums(request, *drums);
    return false;
  }
  const IdiomVariant* variant =
      variantFor(request.generativeMode, request.recipe, mix(request.salt) >> 7, request.press);
  if (variant == nullptr) return false;
  const IdiomLevel& level = variant->levels[request.level > 2 ? 2 : request.level];
  if (level.bass == nullptr) return false;
  const IdeaPlan plan = ideaPlanFor(request, level);
  if (planOut != nullptr) *planOut = plan;

  // A single looping bar (G on STEPS) has no phrase: the idea picks which of
  // its bars that loop plays, and no answer ending (it would loop).
  const bool singleBar = request.barOrdinal == kNoBarOrdinal;
  int role = singleBar ? 0 : request.barOrdinal % 4;
  // A two-bar phrase is statement and answer: A B.
  if (!singleBar && request.phraseBars == 2) role = (request.barOrdinal % 2) ? 3 : 0;
  if (singleBar) {
    switch (plan.idea) {
      case Idea::LowHighAnswer:
      case Idea::Turnaround: role = 1; break;
      case Idea::CallResponse:
      case Idea::ReducedMotif: role = 2; break;
      case Idea::RegisterArc: role = plan.arcRises ? 2 : 1; break;
      default: role = 0; break;
    }
  }
  if (request.generativeMode == 10 && request.recipe == 23 && drums != nullptr)
    genre_lab::applyRecipe23Drums(request, *drums);
  if (writesOstinato(request.generativeMode, request.recipe) && request.realizationDepth != 0) {
    writeOstinato(request, plan, bass, lead);
    return true;
  }
  if (writesPairedGroove(request.generativeMode, request.recipe)) {
    // Both kits share the bass and see the base kick before Club replaces it.
    // Club can shorten its late reply after the bass positions are fixed.
    writePairedGroove(request, request.realizationDepth, bass, lead, &plan, drums);
    if (request.generativeMode == 9 && request.recipe == 22 && drums != nullptr)
      genre_lab::applyRecipe22Drums(request, plan, role, singleBar, *drums);
    return true;
  }
  const int root = request.rootPitchClass % 12;
  const int shift = root >= 6 ? root - 12 : root;  // keep registers near C
  const int bassBase = 36 + shift;
  const int leadBase = 60 + shift;
  // This bar's chord: a degree shift from the variant's progression, folded so
  // the line moves at most three degrees either way.
  const int degreeShift = barDegreeShift(*variant, request.barOrdinal, request.phraseBars);
  auto map = [&](int semi) {
    return detail::mapSemi(detail::transposeDegrees(semi, degreeShift), request.scale);
  };
  auto mapHome = [&](int semi) { return detail::mapSemi(semi, request.scale); };
  auto substitute = [&](int semi) {
    if (plan.substituteFrom < 0) return semi;
    const int pc = ((semi % 12) + 12) % 12;
    return pc == plan.substituteFrom ? semi - pc + plan.substituteTo : semi;
  };
  BarShape shape = barShapeFor(plan, role, bassBase);
  if (singleBar) {
    shape.answer = false;
    // Delayed answer as a loop: the lead enters a beat late.
    if (plan.idea == Idea::DelayedAnswer) shape.keepFrom = 4;
  }
  const bool acid = request.generativeMode == 0;
  const bool dnb = request.generativeMode == 14;
  // DnB: fast drums, never a sixteenth bass run, even in an answer.
  const bool runningBass = level.bassCount >= 8 && !dnb;
  // keepFrom delays only the lead; the bass keeps its downbeat.
  auto plays = [&](uint8_t step, uint8_t flags, bool leadPart = false) {
    // A single looping bar (G on STEPS) has no phrase to leave space in: a
    // protected bar there would loop as an empty synth.
    const uint16_t silence = singleBar ? 0
        : leadPart ? plan.protectedLeadSilence[role] : plan.protectedBassSilence[role];
    if ((silence & (1u << step)) != 0) return false;
    if ((leadPart && step < shape.keepFrom) || step >= shape.keepTo) return false;
    if (shape.strongOnly && (flags & kAccent) == 0) {
      // Thinned to the beats; a running line keeps its eighths; each part
      // keeps its first note, so an off-beat line is thinned, never emptied.
      const uint8_t first = leadPart
          ? (level.melodyCount > 0 ? level.melody[0].step : 0xFF)
          : level.bass[0].step;
      if (step != first && step % (runningBass ? 2 : 4) != 0) return false;
    }
    return true;
  };

  // How bar 4 ends decides how much of it the template still plays.
  uint8_t answerFrom = 16;
  if (shape.answer) {
    switch (plan.ending) {
      case Ending::Tonic:
      case Ending::Fifth: answerFrom = 12; break;
      case Ending::RunUp: answerFrom = 12; break;
      case Ending::Late: answerFrom = acid ? 12 : 8; break;
      case Ending::Minimal: answerFrom = 4; break;
    }
  }

  // ---- Synth A
  detail::clear(bass);
  uint8_t slideOut[16] = {};
  for (uint8_t i = 0; i < level.bassCount; ++i) {
    const IdiomNote& note = level.bass[i];
    if (note.step >= answerFrom && !(plan.ending == Ending::Minimal && note.step == 0)) continue;
    if (plan.ending == Ending::Minimal && shape.answer && note.step != 0) continue;
    if (!plays(note.step, note.flags)) continue;
    const int semi = substitute(note.semi) + shape.bassOctave;
    detail::place(bass, note.step, bassBase + mapHome(semi), note.len, note.velocity,
                  (note.flags & kAccent) != 0);
    if (note.flags & kSlideOut) slideOut[note.step] = 1;
  }
  if (shape.answer) {
    switch (plan.ending) {
      case Ending::RunUp:
        if (runningBass) {
          // Octave run with a glide back into the downbeat.
          detail::place(bass, 12, bassBase + mapHome(0), 1, 104, true);
          detail::place(bass, 13, bassBase + mapHome(12), 1, 84, false);
          detail::place(bass, 14, bassBase + mapHome(0), 1, 92, false);
          detail::place(bass, 15, bassBase + mapHome(12), 1, 96, false);
          slideOut[14] = 1;
        } else {
          // Fifth, then b7 stepping up into the root of bar 1.
          detail::place(bass, 12, bassBase + mapHome(-5), 2, 90, false);
          detail::place(bass, 14, bassBase + mapHome(-2), 2, 86, false);
        }
        break;
      case Ending::Minimal:
        detail::place(bass, 14, bassBase + mapHome(-2), 2, 80, false);
        break;
      case Ending::Late:
        if (acid) {
          detail::place(bass, 12, bassBase + mapHome(0), 1, 100, true);
          detail::place(bass, 14, bassBase + mapHome(-2), 2, 88, false);
        } else {
          detail::place(bass, 12, bassBase + mapHome(0), 2, 92, false);
          detail::place(bass, 15, bassBase + mapHome(-2), 1, 80, false);
        }
        break;
      default:
        if (runningBass) {
          detail::place(bass, 12, bassBase + mapHome(0), 1, 104, true);
          detail::place(bass, 14, bassBase + mapHome(12), 1, 92, false);
          slideOut[12] = 1;
        } else {
          detail::place(bass, 14, bassBase + mapHome(plan.ending == Ending::Fifth ? 7 : -2), 2, 88, false);
        }
        break;
    }
  }
  detail::connectSlides(bass, slideOut);

  // ---- Synth B: stabs as one moving top voice, melody notes as its peaks.
  detail::clear(lead);
  static constexpr int kTargets[4] = {7, 10, 3, 12};
  // `previous` follows the unshifted line (as in A); a shifted bar plays that
  // same line one chord tone up or down, so its contour survives.
  int previous = leadBase + kTargets[plan.leadStart & 3u];
  int sounding = previous;
  const int lo = leadBase - 3;
  const int hi = leadBase + 19;
  bool inScale[12] = {};
  {
    static constexpr int8_t kMinor[7] = {0, 2, 3, 5, 7, 8, 10};
    for (int degree : kMinor) inScale[((map(degree) % 12) + 12) % 12] = true;
  }
  auto scaleStep = [&](int pitch, int direction) {
    if (direction == 0) return pitch;
    for (int next = pitch + direction; std::abs(next - pitch) <= 4; next += direction) {
      if (inScale[((next - leadBase) % 12 + 12) % 12]) return next;
    }
    return pitch;
  };
  int8_t melodyAt[16];
  for (auto& m : melodyAt) m = -1;
  for (uint8_t i = 0; i < level.melodyCount; ++i) melodyAt[level.melody[i].step] = static_cast<int8_t>(i);
  int firstPitch = -1;
  for (uint8_t step = 0; step < SynthPattern::kSteps; ++step) {
    if (step >= answerFrom) break;
    int placed = -1;
    if (melodyAt[step] >= 0) {
      const IdiomNote& note = level.melody[melodyAt[step]];
      if (!plays(step, note.flags, true)) continue;
      int pitch = leadBase + map(substitute(note.semi));
      for (int r = 0; r < std::abs(shape.leadRank); ++r) pitch = scaleStep(pitch, shape.leadRank > 0 ? 1 : -1);
      detail::place(lead, step, pitch, note.len, note.velocity, (note.flags & kAccent) != 0);
      placed = leadBase + map(substitute(note.semi));
      sounding = pitch;
    } else {
      for (uint8_t i = 0; i < level.stabCount; ++i) {
        const IdiomStab& stab = level.stabs[i];
        if (stab.step != step) continue;
        // Reduced bars keep the stabs on the beat grid only.
        if (shape.strongOnly && (step % 4) != 0 && step != level.stabs[0].step) continue;
        // Protected silence wins over everything, the thinned bar included.
        const uint16_t silence = singleBar ? 0 : plan.protectedLeadSilence[role];
        if ((silence & (1u << step)) != 0) continue;
        if (!plays(step, 0, true) && !shape.strongOnly) continue;
        bool tone[12] = {};
        for (int interval = 0; interval < 24; ++interval) {
          if ((stab.intervalMask & (1u << interval)) == 0) continue;
          tone[((map(stab.root + interval) % 12) + 12) % 12] = true;
        }
        int candidates[24];
        int count = 0;
        for (int pitch = lo; pitch <= hi && count < 24; ++pitch) {
          if (tone[((pitch - leadBase) % 12 + 12) % 12]) candidates[count++] = pitch;
        }
        int bestIndex = -1;
        int bestCost = 1 << 30;
        for (int c = 0; c < count; ++c) {
          const int cost = std::abs(candidates[c] - previous) + (candidates[c] == previous ? 3 : 0);
          if (cost < bestCost) {
            bestCost = cost;
            bestIndex = c;
          }
        }
        if (bestIndex >= 0) {
          int index = bestIndex + shape.leadRank;
          if (index >= count) index = count - 1;
          if (index < 0) index = 0;
          detail::place(lead, step, candidates[index], stab.len, stab.velocity, false);
          placed = candidates[bestIndex];
          sounding = candidates[index];
        }
      }
    }
    if (placed >= 0) {
      previous = placed;
      if (firstPitch < 0) firstPitch = placed;
    }
    (void)sounding;
  }
  if (shape.answer) {
    int tonic = leadBase;
    while (tonic + 12 <= previous + 6) tonic += 12;
    int fifth = tonic + mapHome(7);
    if (fifth > previous + 7) fifth -= 12;
    switch (plan.ending) {
      case Ending::Tonic: detail::place(lead, 12, tonic, 4, 92, true); break;
      case Ending::Fifth: detail::place(lead, 12, fifth, 4, 90, true); break;
      case Ending::Late: detail::place(lead, acid ? 13 : 11, tonic, acid ? 3 : 5, 94, true); break;
      case Ending::Minimal: detail::place(lead, 12, tonic, 4, 84, false); break;
      case Ending::RunUp: {
        // Neuro keeps the lead a rare stab: one pickup note, the bass turns.
        if (dnb && request.recipe == 21) {
          detail::place(lead, 14, tonic, 2, 90, true);
          break;
        }
        // A scale run that ends one step under bar 1's first note, so the
        // phrase turns back into its own beginning.
        const int target = firstPitch >= 0 ? firstPitch : tonic;
        int pitch = scaleStep(scaleStep(scaleStep(scaleStep(target, -1), -1), -1), -1);
        for (uint8_t step = 12; step < 16; ++step) {
          detail::place(lead, step, pitch, 1, static_cast<uint8_t>(74 + (step - 12) * 6), step == 15);
          pitch = scaleStep(pitch, 1);
        }
        break;
      }
    }
  }
  if (dnb && request.recipe != 27 && drums != nullptr)
    applyTwoStepBreakDrums(request, plan, role, singleBar, *drums);
  if (dnb && request.recipe == 27 && drums != nullptr)
    genre_lab::applyRecipe27Drums(request, *drums);
  if (request.generativeMode == 0 && request.recipe == 25 && drums != nullptr)
    genre_lab::applyRecipe25Drums(request, *drums);
  if (request.generativeMode == 3 && request.recipe == 26 && drums != nullptr)
    genre_lab::applyRecipe26Drums(request, *drums);
  if (request.generativeMode == 2 && request.recipe == 28 && drums != nullptr)
    genre_lab::applyRecipe28Drums(request, *drums);
  if (request.generativeMode == 1 && request.recipe == 29 && drums != nullptr)
    genre_lab::applyRecipe29Drums(request, *drums);
  if (request.generativeMode == 7 && request.recipe == 32 && drums != nullptr)
    genre_lab::applyRecipe32Drums(request, *drums);
  if (request.generativeMode == 8 && request.recipe == 33 && drums != nullptr)
    genre_lab::applyRecipe33Drums(request, *drums);
  if (request.generativeMode == 11 && request.recipe == 34 && drums != nullptr)
    genre_lab::applyRecipe34Drums(request, *drums);
  if (request.generativeMode == 12 && request.recipe == 35 && drums != nullptr)
    genre_lab::applyRecipe35Drums(request, *drums);
  if (request.generativeMode == 13 && (request.recipe == 0 || request.recipe == 36))
    two_step::varyTemplate(request, plan, bass, lead);
  if (request.generativeMode == 13 && request.recipe == 36 && drums != nullptr)
    genre_lab::applyRecipe36Drums(request, *drums);
  if (request.generativeMode == 15 && request.recipe == 37 && drums != nullptr)
    genre_lab::applyRecipe37Drums(request, *drums);
  return true;
}

// DnB drums: deterministic two-step anchors (kick 1 + 11, snare 5 + 13),
// eighth hats, and probabilistic ghosts on top -- anchors fixed, ghosts
// chance, never the reverse. The idea shapes the bar: a neuro push, a late
// second snare in A', a half-time bar 3 in a reduced phrase, a snare fill
// into bar 1.
inline void applyTwoStepBreakDrums(const Request& request, const IdeaPlan& plan, int role,
                                   bool singleBar, DrumPatternSet& drums) {
  // Voice order of DrumPatternSet (8 voices; the kit has no cymbal lane).
  enum : int { kKick = 0, kSnare, kClosedHat, kOpenHat, kMidTom, kHighTom, kRim, kClap };
  const bool neuro = request.recipe == 21;
  const bool atmos = request.recipe == 18;
  const bool funk = request.recipe == 19;
  const bool dance = !neuro && !atmos && !funk;
  for (auto& voice : drums.voices) {
    for (auto& step : voice.steps) step = DrumStep{};
  }
  auto hit = [&](int voice, int step, uint8_t velocity, uint8_t probability = 100,
                 bool accent = false) {
    if (voice >= DrumPatternSet::kVoices || step < 0 || step >= DrumPattern::kSteps) return;
    DrumStep& s = drums.voices[voice].steps[step];
    s.hit = 1;
    s.accent = accent;
    s.velocity = velocity;
    s.probability = probability;
  };
  const bool halfTime = plan.idea == Idea::ReducedMotif && role == 2;
  const bool fill = !singleBar && role == 3 &&
                    (plan.idea == Idea::Turnaround || plan.idea == Idea::Original ||
                     plan.idea == Idea::LowHighAnswer);
  const bool lateSnare = (dance || funk) && role == 1 &&
                         (plan.idea == Idea::LowHighAnswer || plan.idea == Idea::RegisterArc);

  // Anchors.
  hit(kKick, 0, 118, 100, true);
  if (!halfTime) hit(kKick, neuro ? 7 : 10, 108);
  if (halfTime) {
    hit(kSnare, 8, 116, 100, true);
  } else {
    hit(kSnare, 4, 116, 100, true);
    hit(kSnare, lateSnare ? 14 : 12, 116, 100, true);
  }
  if (fill) {
    // Snare roll into the next bar's downbeat.
    hit(kSnare, 13, 62);
    hit(kSnare, 14, 78);
    hit(kSnare, 15, 94);
  }

  // Hats: eighths, then quiet sixteenths by chance (more with LIVELY).
  const uint8_t ghostChance = request.liveliness == 0 ? 0 : request.liveliness == 2 ? 60 : 35;
  for (int step = 0; step < 16; step += 2) hit(kClosedHat, step, (step % 4) == 2 ? 92 : 70);
  if (ghostChance > 0 && !atmos) {
    for (int step = 1; step < 16; step += 2) {
      if (fill && step >= 13) continue;
      hit(kClosedHat, step, 40, ghostChance);
    }
  }
  // Ghost snares between the anchors.
  if (funk) {
    hit(kRim, 7, 46, 70);
    hit(kRim, 15, 42, 60);
  } else if (dance) {
    hit(kRim, 15, 40, 50);
    hit(kOpenHat, 14, 70);
    if (!singleBar && role == 0) hit(kOpenHat, 0, 96, 100, true);  // opens the phrase
  } else if (atmos) {
    hit(kRim, 7, 36, 40);
  }
}

// ---- CALL/RESPONSE phase 8: the template's chord at a step (read only) -----
//
// Every template, in a fixed order, so an origin can name the template that
// wrote its bars in one byte. Flash only (constexpr pointers to constexpr data).
inline constexpr const IdiomVariant* kIdiomVariants[] = {
    &k_acid_chicago_jack, &k_acid_rolling, &k_lofi_classic_chill, &k_lofi_drunken,
    &k_boombap_golden_era, &k_boombap_dusty_jazz, &k_ukg_classic_2step, &k_ukg_dark_skippy,
    &k_dub_deep_chord, &k_dub_minimal_space, &k_jungle_classic_amen, &k_jungle_atmospheric,
    &k_house_deep_offbeat, &k_outrun_drive, &k_darksynth_drive, &k_funk_pocket,
    &k_electro_machine, &k_broken_bruk, &k_dnb_dance, &k_dnb_neuro,
    &k_dnb_funk, &k_dnb_atmos, &k_chip_arp,
    &k_house_piano_bass, &k_house_organ_stab,
};
constexpr uint8_t kIdiomVariantCount =
    static_cast<uint8_t>(sizeof(kIdiomVariants) / sizeof(kIdiomVariants[0]));
constexpr uint8_t kNoIdiomVariant = 0xFF;

inline uint8_t idiomVariantIndex(const IdiomVariant* variant) {
  for (uint8_t i = 0; variant != nullptr && i < kIdiomVariantCount; ++i)
    if (kIdiomVariants[i] == variant) return i;
  return kNoIdiomVariant;
}

inline const IdiomVariant* idiomVariantAt(uint8_t index) {
  return index < kIdiomVariantCount ? kIdiomVariants[index] : nullptr;
}

// Template + level in one byte for the origins: bits 0..4 the variant index,
// bits 5..6 the level 0..2; 0xFF = none.
constexpr uint8_t kNoIdiomTemplate = 0xFF;
inline uint8_t packIdiomTemplate(uint8_t variantIndex, uint8_t level) {
  if (variantIndex >= kIdiomVariantCount) return kNoIdiomTemplate;
  return static_cast<uint8_t>(variantIndex | ((level > 2 ? 2 : level) << 5));
}
inline const IdiomVariant* idiomTemplateVariant(uint8_t packed, uint8_t& level) {
  level = static_cast<uint8_t>((packed >> 5) & 3u);
  if (packed == kNoIdiomTemplate || level > 2) return nullptr;
  return idiomVariantAt(static_cast<uint8_t>(packed & 31u));
}
static_assert(kIdiomVariantCount <= 31, "idiom template index must fit 5 bits");

// The template apply() uses for this request (the same selection).
inline const IdiomVariant* variantForRequest(const Request& request) {
  return variantFor(request.generativeMode, request.recipe, mix(request.salt) >> 7, request.press);
}

namespace detail {

// One stab as absolute pitch classes over the project key: the same degree
// mapping apply() uses for Synth B (template degree + bar shift, then the
// project scale, then the project root). rootPc = the stab's mapped root.
inline void stabPitchClasses(const IdiomStab& stab, int degreeShift, uint8_t scale,
                             uint8_t rootPitchClass, uint16_t& pcs, uint8_t& rootPc) {
  const int root = rootPitchClass % 12;
  auto absolutePc = [&](int semi) {
    const int mapped = mapSemi(transposeDegrees(semi, degreeShift), scale) + root;
    return static_cast<uint8_t>(((mapped % 12) + 12) % 12);
  };
  pcs = 0;
  for (int interval = 0; interval < 24; ++interval) {
    if ((stab.intervalMask & (1u << interval)) == 0) continue;
    pcs = static_cast<uint16_t>(pcs | (1u << absolutePc(stab.root + interval)));
  }
  rootPc = absolutePc(stab.root);
}

// A template level without stabs (lead-line templates: Outrun, Darksynth,
// Electro, Chip, DnB dance) implies the bar's triad from the bass degree: a
// minor triad on the template tonic, moved by the bar's degree shift (so it
// becomes the diatonic triad of that degree in the project scale).
inline constexpr IdiomStab kImpliedTriad = {0, 0, 0x89u, 16, 0};

// Last stab at or before step in this level; nullptr when none.
inline const IdiomStab* lastStabAtOrBefore(const IdiomLevel& level, uint8_t step) {
  if (level.stabCount == 0 || level.stabs == nullptr) return step < 16 ? &kImpliedTriad : nullptr;
  const IdiomStab* found = nullptr;
  for (uint8_t i = 0; i < level.stabCount; ++i)
    if (level.stabs[i].step <= step) found = &level.stabs[i];
  return found;
}

}  // namespace detail

// The chord (absolute pitch-class mask, bit n = pc n) that the template's
// stabs give at step (0..15) of a bar, and its root pc. The chord of a step is
// the last stab at or before it; before the bar's first stab it is the last
// stab of the previous bar (bar ordinal - 1; ordinal 0 wraps to the phrase's
// last bar, a single looping bar to itself). barOrdinal = kNoBarOrdinal for a
// single looping bar (Pattern mode), phraseBars as in Request, barCount = bars
// in the phrase (0/1 = no previous bar). Pure: no file system, no allocation.
inline bool idiomChordAt(const IdiomVariant& variant, uint8_t level, uint8_t rootPitchClass,
                         uint8_t scale, uint8_t barOrdinal, uint8_t phraseBars,
                         uint8_t barCount, uint8_t step, uint16_t& pcs, uint8_t& rootPc) {
  pcs = 0;
  rootPc = 0xFF;
  if (step >= 16) return false;
  const IdiomLevel& bar = variant.levels[level > 2 ? 2 : level];
  uint8_t ordinal = barOrdinal;
  const IdiomStab* stab = detail::lastStabAtOrBefore(bar, step);
  if (stab == nullptr) {
    // Carried over the bar line: the previous bar's last stab.
    stab = detail::lastStabAtOrBefore(bar, 15);
    if (barOrdinal != kNoBarOrdinal && barCount > 1)
      ordinal = static_cast<uint8_t>(barOrdinal % barCount == 0 ? barCount - 1 : barOrdinal - 1);
  }
  if (stab == nullptr) return false;
  detail::stabPitchClasses(*stab, barDegreeShift(variant, ordinal, phraseBars), scale,
                           rootPitchClass, pcs, rootPc);
  return pcs != 0;
}

}  // namespace GenreIdiom

#include "genre_lab_recipe22_drums.h"
#include "genre_lab_recipe23_drums.h"
#include "genre_lab_recipe24_drums.h"
#include "genre_lab_recipe25_drums.h"
#include "genre_lab_recipe26_drums.h"
#include "genre_lab_recipe27_drums.h"
#include "genre_lab_recipe28_drums.h"
#include "genre_lab_recipe29_drums.h"
#include "genre_lab_recipe30_drums.h"
#include "genre_lab_recipe31_drums.h"
#include "genre_lab_recipe32_drums.h"
#include "genre_lab_recipe33_drums.h"
#include "genre_lab_recipe34_drums.h"
#include "genre_lab_recipe35_drums.h"
#include "genre_lab_recipe36_drums.h"
#include "genre_lab_recipe37_drums.h"
#include "two_step_replies.h"
#include "genre_lab_recipe38_synths.h"
#include "genre_lab_recipe39_synths.h"
#include "genre_lab_recipe40_synths.h"
#include "genre_lab_recipe41_synths.h"
#include "genre_lab_recipe42_synths.h"
#include "genre_lab_recipe43_synths.h"
#include "paired_groove_writer.h"
#include "ostinato_development.h"

#endif  // GROOVEPUTER_GENERATION_IDIOM_GENRE_IDIOM_H
