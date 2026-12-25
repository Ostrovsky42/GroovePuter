#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"

#include <cassert>
#include <cstdio>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GenreIdiom;
using genre_lab::cells::onsetMask;

enum class Path { Genre, Material, Take };

struct Parts {
  SynthPattern a{}, b{};
  uint16_t bass, reply;
};

void checkOpening(Request r) {
  Parts p[3]{};
  for (unsigned depth = 0; depth < 3; ++depth) {
    r.realizationDepth = depth;
    r.level = depth ? 1 : 0;
    auto& v = p[depth];
    assert(GenreIdiom::apply(r, v.a, v.b));
    v.bass = onsetMask(v.a);
    v.reply = onsetMask(v.b);
    assert(v.bass && v.reply && !(v.bass & v.reply));
    if (!depth) continue;
    const auto& previous = p[depth - 1];
    const int first = __builtin_ctz(previous.bass);
    assert(first == __builtin_ctz(v.bass));
    assert(__builtin_popcount(previous.bass & v.bass) >= 2);
    // An explicit drum-locked reroll can transpose the first bass note.
    if (!r.draftReroll) assert(previous.a.steps[first].note == v.a.steps[first].note);
    // A displaced pickup and a new answer must survive actual note writing.
    assert(__builtin_popcount(previous.bass ^ v.bass) >= 2);
    assert(__builtin_popcount(previous.reply ^ v.reply) >= 2);
    assert(!(v.reply & 0x1111u));
  }
  // Two short stabs become a three-note figure. Keep the call, displace
  // the reply, and put the high point between them, on the same chord.
  assert(__builtin_popcount(p[1].reply) == 2 && __builtin_popcount(p[2].reply) == 3);
  const auto call = __builtin_ctz(p[1].reply);
  assert(__builtin_ctz(p[2].reply) == call && (p[1].reply & p[2].reply) == (1u << call));
  const auto answer = __builtin_ctz(p[1].reply & ~(1u << call));
  const auto lift = __builtin_ctz(p[2].reply & ~(1u << call));
  const auto end = __builtin_ctz(p[2].reply & ~(1u << call) & ~(1u << lift));
  assert(call < 8 && answer >= 8 && end >= 8);
  assert(p[1].b.steps[call].note == p[2].b.steps[call].note);
  assert(p[1].b.steps[answer].note == p[2].b.steps[end].note);
  const int peak = p[2].b.steps[lift].note;
  const auto chord = genre_lab::cells::tonicChord(r);
  assert(chord.chordPcs & (1u << (peak % 12)));
  for (int s : {call, end}) {
    const int rise = peak - p[2].b.steps[s].note;
    assert(rise > 0 && rise <= 9);
  }
}

void checkKeptTracks() {
  Request r{};
  r.generativeMode = 9;
  r.recipe = 22;
  r.phraseBars = 4;
  r.barOrdinal = 0;
  r.kickFromKept = r.draftReroll = true;
  r.keptKickMask = 0x9191u;
  r.press = 3;
  SynthPattern a{}, b{};
  assert(GenreIdiom::apply(r, a, b));
  const auto normal = onsetMask(a);
  r.liveliness = 2;
  assert(GenreIdiom::apply(r, a, b));
  const auto pickup = onsetMask(a) & ~normal;
  assert(__builtin_popcount(pickup) == 1 && !(pickup & r.keptKickMask));

  // Both planned stabs and their neighbours lie under retained bass gates.
  r.press = 0;
  r.liveliness = 1;
  r.hasKeptBass = true;
  r.keptBassMask = 0x0e07u;
  assert(GenreIdiom::apply(r, a, b));
  const auto stabs = onsetMask(b);
  assert(__builtin_popcount(stabs) == 2 && (stabs & 0xff) && (stabs & 0xff00));
  assert(!(stabs & (r.keptBassMask | r.keptKickMask)));
}
} // namespace

int main() {
  checkKeptTracks();
  Request r{};
  r.generativeMode = 9;
  for (int recipe : {0, 22}) for (int root : {0, 5})
  for (Path path : {Path::Genre, Path::Material, Path::Take}) {
    r.recipe = recipe;
    r.rootPitchClass = root;
    r.phraseBars = path == Path::Genre ? 1 : 4;
    r.barOrdinal = path == Path::Genre ? kNoBarOrdinal : 0;
    r.draftReroll = r.kickFromKept = path == Path::Take;
    r.keptKickMask = r.kickFromKept ? 0x1111u : 0;
    for (r.press = 0; r.press < 52; ++r.press) checkOpening(r);
  }
  std::puts("House P1/P2/P3 openings: 624 same-idea comparisons passed");
}
