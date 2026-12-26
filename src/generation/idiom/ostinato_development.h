#ifndef GROOVEPUTER_GENERATION_IDIOM_OSTINATO_DEVELOPMENT_H
#define GROOVEPUTER_GENERATION_IDIOM_OSTINATO_DEVELOPMENT_H

// Included after paired_groove_writer.h. Only gate and chord validation are
// shared with House. These cells develop the 0,3,8,11 bass of both Dub idioms.
namespace GenreIdiom {
namespace ostinato {
namespace cells = genre_lab::cells;

struct Figure {
  uint16_t stabs;   // bit 0 = first sixteenth
  uint8_t pickup;   // low, quiet anticipation
  uint8_t accent;   // one of the four original attacks
  uint8_t gate;
};

// Eleven figures walk independently of the five Warehouse hat kits. Odd-only
// TAKE presses visit the entire sequence. Neither slot nor bar changes the hook.
inline constexpr Figure figures[] = {
    {0x0444, 14, 0, 3}, {0x4040, 5, 3, 1},  {0x2084, 10, 8, 2},
    {0x0420, 15, 11, 3}, {0x4084, 6, 0, 2}, {0x2040, 2, 8, 1},
    {0x4024, 7, 3, 2},  {0x0480, 13, 0, 3}, {0x2044, 15, 11, 1},
    {0x4004, 10, 8, 3}, {0x0422, 14, 3, 2},
};
constexpr uint16_t hook = 0x0909;

inline void write(const Request& r, const Figure& f, uint16_t attacks, uint16_t rests,
                  bool bass, SynthPattern& out) {
  const StepChord fallback = cells::tonicChord(r);
  cells::Note notes[16]{};
  uint8_t n = 0;
  for (uint8_t s = 0; s < 16; ++s) {
    if (!(attacks & (1u << s))) continue;
    const bool anchor = (hook & (1u << s)) != 0;
    const bool accent = bass ? s == f.accent : n == 0;
    // Resolve the last stab against the actual chord, including GRAPH substitutions.
    const bool close = !bass && cells::roleOf(r) == 3 && (attacks >> (s + 1)) == 0;
    const uint8_t tone = close ? cells::kRoot : bass ? (s == 0 || s == 8 ? cells::kRoot : cells::kFifth)
                              : (n % 2 ? cells::kSeventh : cells::kThird);
    // Let an exposed first stab ring across the next sixteenth.
    const uint8_t length = bass ? (anchor ? f.gate : 1) : (!n && f.gate > 1 ? 2 : 1);
    const uint8_t velocity = bass ? (accent ? 106 : anchor ? 86 : 63) : (accent ? 84 : 64);
    const auto& chord = cells::chordAt(r, fallback, s);
    notes[n++] = {s, groove_detail::gate(r, fallback, s, length, rests),
                  groove_detail::chordTone(chord, tone, bass), velocity,
                  static_cast<uint8_t>(accent ? cells::kAccent : 0)};
  }
  const auto reg = bass ? cells::Register{30, 47} : cells::Register{55, 76};
  cells::writePart(r, notes, n, bass, reg, 0, 0, 0, bass, out);
}
} // namespace ostinato

inline void writeOstinato(const Request& r, const IdeaPlan& plan,
                          SynthPattern& bass, SynthPattern& lead) {
  using namespace ostinato;
  const auto role = cells::roleOf(r);
  const bool phrase = r.barOrdinal != kNoBarOrdinal && r.phraseBars != 1;
  const uint16_t restA = phrase ? plan.protectedBassSilence[role] : 0;
  const uint16_t restB = phrase ? plan.protectedLeadSilence[role] : 0;
  Figure f = figures[r.press % (sizeof figures / sizeof figures[0])];
  uint16_t a = hook, b = f.stabs;
  const bool rework = r.realizationDepth == 2;
  if (rework) {
    // Move a secondary attack into the following gap and let the upper
    // voice enter half a beat later. The third bar restores the full loop.
    if (role != 2) {
      const bool late = (f.accent >= 8) != (role == 1);
      a &= ~(1u << (late ? 3 : 11));
      a |= 1u << (late ? 5 : 13);
    }
    b = static_cast<uint16_t>((b << 2) | (b >> 14));
    f.gate = 4 - f.gate;
    f.accent = f.accent < 8 ? 8 : 0;
  }
  if (role == 1) {
    // One echo. Keep the following downbeat clear.
    const uint16_t room = 0x4444u & ~(b | a);
    b |= room & -room;
  }
  if (role == 3) {
    a &= 0x07ffu;
    b = (b & 0x00ffu) | (rework ? 0x2000u : 0x4000u);
    f.accent = 8;
  }
  const uint16_t kick = r.kickFromKept ? r.keptKickMask : 0;
  if (!r.liveliness) {
    a &= hook;
    b &= -b;
  } else if (role != 3) {
    a |= (1u << f.pickup) & ~(kick | b);
    if (r.liveliness == 2) {
      const uint16_t room = 0xaaaa & ~(kick | a | b);
      a |= room & -room;
    }
  }
  a &= ~restA;
  if (!r.hasKeptBass) write(r, f, a, restA, true, bass);
  const uint16_t avoid = (r.hasKeptBass ? r.keptBassMask : a) | restB;
  b &= ~avoid;
  if (!b) {
    const uint16_t room = 0x4444u & ~avoid;
    b = room & -room;
  }
  // A held bass can leave a single stab in a new TAKE. Answer in the
  // opposite half, an eighth or a sixteenth before the next half-bar.
  // Keep the sparse figure if that pickup is busy, even on the reprise.
  uint16_t gateStops = restB;
  if (r.takeReply && rework && r.liveliness == 1 && r.phraseBars == 4 &&
      (r.barOrdinal == 0 || r.barOrdinal == 2) && r.hasKeptBass &&
      r.kickFromKept && !r.draftReroll && !restB &&
      r.barFunction != GroovePuterRhythm::BarFunction::Break &&
      b && !(b & (b - 1u))) {
    const uint16_t opposite = b & 0xffu ? 0xff00u : 0x00ffu;
    constexpr uint16_t replies[] = {0x4040u, 0, 0x8080u};
    const uint16_t pickup = replies[r.press % 3] & opposite & ~(avoid | kick);
    if (pickup) {
      // A pickup before the main stab is short. A leading main stab
      // keeps its usual gate up to the next bass note or kick.
      if (pickup < b) f.gate = 1;
      b |= pickup;
      gateStops |= avoid | kick;
    }
  }
  write(r, f, b, gateStops, false, lead);
}
} // namespace GenreIdiom
#endif  // GROOVEPUTER_GENERATION_IDIOM_OSTINATO_DEVELOPMENT_H
