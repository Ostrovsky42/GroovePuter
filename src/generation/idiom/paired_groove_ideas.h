#ifndef GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_IDEAS_H
#define GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_IDEAS_H

#include <cstdint>

namespace GenreIdiom {

// One plan per phrase. bass / 2 indexes Piano Bass, Organ Stab, Deep Offbeat.
struct GrooveIdea {
  uint8_t bass, answer, ending, accents;
};

// Both recipes share the same walk. Request::press must be the logical attempt
// (before any seed | 1). Neither salt nor deckSeed is stable across placements.
// A prime cycle keeps all cells reachable even on a stride of two and moves
// against the six-kit hat cycle. The thirteenth card revisits the piano hook.
template <class RequestLike>
constexpr GrooveIdea chooseGrooveIdea(const RequestLike& request) {
  constexpr uint8_t cards[] = {0, 4, 2, 1, 5, 3, 6, 11, 8, 7, 10, 9, 1};
  const unsigned turn = request.press % 13u;
  const unsigned cycle = request.press / 13u;
  const uint8_t card = cards[turn];
  return {static_cast<uint8_t>(card % 6), static_cast<uint8_t>(card / 6),
          static_cast<uint8_t>((cycle + turn) % 2),
          static_cast<uint8_t>((cycle / 2 + turn / 2) % 2)};
}

struct GrooveBar {
  uint16_t bass, answer, pickups, accents; // bit 0 is the first sixteenth
  uint8_t bassLength; // nominal gate in steps, pickups are always short
  bool exchange; // P3 statement and reprise
};

namespace groove_detail {
constexpr uint16_t steps(const char (&grid)[17]) {
  uint16_t mask = 0;
  for (unsigned s = 0; s < 16; ++s)
    if (grid[s] == 'x') mask |= 1u << s;
  return mask;
}

// Positions in the gaps of the matching bass line. P2 plays call → answer.
// P3 keeps the call and moves the answer around a higher middle note.
struct Reply {
  uint8_t call, answer, lift, close;
};

constexpr uint16_t replyMask(Reply r, bool rework) {
  return (1u << r.call) | (rework ? (1u << r.lift) | (1u << r.close) : (1u << r.answer));
}

// The first reply leaves a long space, the second starts late, and the
// third lets the floor breathe after a compact syncopated answer. Each
// row fits the P2 and P3 bass of one cell before optional pickups.
struct Placement {
  Reply early, late, compact;
};

inline constexpr Placement placements[] = {
    {{1, 13, 9, 14}, {7, 13, 11, 14}, {7, 10, 9, 11}},
    {{1, 15, 10, 13}, {7, 11, 10, 15}, {7, 9, 10, 13}},
    {{1, 11, 10, 13}, {5, 15, 9, 13}, {5, 9, 7, 10}},
    {{1, 15, 10, 13}, {5, 14, 10, 13}, {5, 10, 9, 11}},
    {{1, 11, 9, 14}, {5, 14, 11, 15}, {5, 9, 6, 11}},
    {{1, 15, 10, 13}, {7, 14, 10, 15}, {7, 9, 10, 13}},
};

// Placement happens after bass fitting. Never feed the new reply mask
// back into the bass pickup or the kick collision search.
constexpr uint16_t placeReply(GrooveIdea idea, uint32_t press, bool club, bool rework,
                              uint16_t occupied, uint16_t original) {
  const auto& choices = placements[idea.bass];
  const auto turn = press % 7u;
  if (turn == 0 || turn == 5) return original;
  const bool early = turn == 1 || turn == 6;
  // The alternate bass pickup takes step 5 or 7 in at least one of the
  // two levels. Reserve both entry positions before choosing a late call.
  if (idea.answer && !early) return original;
  const auto full = replyMask(early ? choices.early : turn == 3 ? choices.compact : choices.late,
                              rework);
  const auto shortReply = early ? full : replyMask(choices.compact, rework);
  // On a crowded grid keep the existing call in both recipes. Otherwise
  // Club closes the late figure early without moving the shared entry.
  return ((full | shortReply) & occupied) ? original : club ? shortReply : full;
}

struct Cell {
  uint16_t anchors, variant, rework, extra;
  uint16_t reply[2];
  uint8_t length;
  Reply hook[2];
};

// Author-written rhythmic complements to the three House idioms. Anchors
// survive every depth. P3 redistributes the syncopation around those anchors.
inline constexpr Cell cells[] = {
  {steps("x.......x......."), steps(".....xx....x..x."), steps("...x..x...x..x.."), steps(".......x.......x"),
   {steps("...x.....x.x...."), steps("..x....x.......x")}, 2, {{1, 10, 7, 11}, {2, 9, 5, 11}}},
  {steps("x.....x........."), steps("...x....x.x..x.."), steps(".....x...x.x..x."), steps(".......x.......x"),
   {steps("..x....x...x...."), steps(".....x...x....x.")}, 2, {{7, 14, 10, 13}, {2, 11, 7, 13}}},
  {steps("x.......x......."), steps(".......x......x."), steps("......x....x...."), steps("...x...........x"),
   {steps(".x...x.......x.."), steps("...x.....x.....x")}, 4, {{5, 10, 9, 13}, {3, 9, 5, 10}}},
  {steps("x...........x..."), steps("......x..x......"), steps("...x...x........"), steps(".....x........x."),
   {steps(".x.....x..x....."), steps("...x.x.......x..")}, 4, {{1, 10, 6, 11}, {2, 13, 9, 14}}},
  {steps("..x.......x....."), steps("......x........x"), steps(".......x.....x.."), steps("...x...........x"),
   {steps(".......x.......x"), steps("...x.......x....")}, 1, {{5, 13, 9, 14}, {3, 11, 6, 9}}},
  {steps("..x...x........."), steps("...x......x....."), steps(".........x....x."), steps(".......x.......x"),
   {steps(".....x.....x...."), steps(".......x.....x..")}, 1, {{7, 13, 10, 15}, {5, 11, 10, 13}}},
};
// Preserve the three P1 bass grids from genre_idiom_tables.h. Organ's
// third downbeat is sustained, Deep's four notes are short offbeats.
inline constexpr uint16_t faithful[] = {
  steps("x....xx.x....xx."), steps("x.......x...x..."), steps("..x...x...x...x.")
};
} // namespace groove_detail

// Zero-based bar (255 for a standalone loop), 0 bars means unknown/4.
// depth 0/1/2 = P1/P2/P3, liveliness 0/1/2 = CALM/NORMAL/LIVELY.
// The writer resolves pitches from each step's harmony, clips gates at
// attacks/chord changes, and reconciles the masks with actual KEEP tracks.
constexpr GrooveBar grooveBar(GrooveIdea idea, uint8_t bar, uint8_t bars,
                            uint8_t depth, uint8_t liveliness, uint16_t keptKicks = 0) {
  using namespace groove_detail;
  const Cell& cell = cells[depth ? idea.bass : idea.bass & ~1u];
  const unsigned role = bar == 255 || bars == 1 ? 0 :
                        bars == 2 ? (bar % 2) * 3 : bar % 4;
  const bool second = bar != 255 && bars >= 8 && (bar % 8 >= 4);
  const bool rework = depth == 2;
  const bool answer = role == 1 || (bars == 2 && role == 3);
  const bool swap = rework ^ answer ^ second ^ (role == 2 && depth > 0);
  uint16_t b = cell.reply[(depth ? idea.answer : 0) ^ swap];
  uint16_t a = cell.anchors;
  if (liveliness) {
    if (!depth) a = faithful[idea.bass / 2];
    else a |= (rework ^ (second && role != 2)) ? cell.rework : cell.variant;
    if (answer && depth) a = (a & 0x0fffu) | cell.anchors;
  }
  // The statement comes back in bar three, subject to the plan's rests.
  // The second half of an extended phrase swaps the two bass patterns.
  const bool hook = depth && liveliness && !second && (role == 0 || role == 2);
  if (hook) {
    b = replyMask(cell.hook[idea.answer], rework);
  }
  // The alternate reply leaves the low voice a pickup before beat three.
  if (depth && liveliness && idea.answer && role != 3) {
    const uint16_t pickup = (a & 0x0080u) ? 0x0020u : 0x0080u;
    if (!(pickup & b)) a |= pickup;
  }
  if (role == 3) {
    // Leave the last sixteenth open. Let one voice take the cadence.
    const bool shortEnd = idea.ending ^ second;
    a = (a & 0x00ffu) | cell.anchors;
    b = shortEnd ? 0x0800u : 0x4000u;
    // A short upbeat announces the final stab. Keep the last sixteenth free.
    if (depth && liveliness) b |= shortEnd ? 0x0080u : 0x0020u;
    if (liveliness) a |= shortEnd ? 0x4000u : 0x0800u;
  }
  b &= ~a;
  // The answer bar echoes the stab once on a free offbeat before the reprise.
  if (role == 1 && liveliness && depth) {
    const uint16_t room = 0x4444u & ~(a | b);
    if (room) b |= room & -room;
  }
  if (!b) {
    // Leave a reply even when every planned stab meets a bass attack.
    b = 0xaaaau & ~a;
    b &= -b;
  }
  if (!liveliness) b &= -b;
  // Reserve the response before adding density. Prefer the cell's own
  // upbeat, then an unoccupied sixteenth. Leave the cadence alone.
  if (liveliness == 2 && role != 3) {
    const uint16_t free = 0xaaaau & ~(a | b | keptKicks);
    const uint16_t preferred = free & cell.extra;
    const uint16_t room = preferred ? preferred : free;
    a |= room & -room;
  }
  const uint16_t anchors = cell.anchors;
  const uint16_t accents = idea.accents ? anchors : anchors & -anchors;
  const uint16_t pickups = a & ~anchors & 0xaaaau;
  return {a, b, pickups, accents, cell.length, hook && rework};
}
} // namespace GenreIdiom

#endif  // GROOVEPUTER_GENERATION_IDIOM_PAIRED_GROOVE_IDEAS_H
