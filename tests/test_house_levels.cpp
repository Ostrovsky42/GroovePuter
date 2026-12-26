#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"
#include "hook_checks.h"

#include <cassert>
#include <cstdio>
#include <cstring>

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

bool checkOpening(Request r) {
  Parts p[3]{};
  for (unsigned depth = 0; depth < 3; ++depth) {
    r.realizationDepth = depth;
    r.level = depth ? 1 : 0;
    auto& v = p[depth];
    assert(GenreIdiom::apply(r, v.a, v.b));
    v.bass = onsetMask(v.a);
    v.reply = onsetMask(v.b);
    assert(v.bass && house_test::validLead(r, v.b, v.bass));
    if (!depth) continue;
    const auto& previous = p[depth - 1];
    const int first = __builtin_ctz(previous.bass);
    assert(first == __builtin_ctz(v.bass));
    assert(__builtin_popcount(previous.bass & v.bass) >= 2);
    // An explicit drum-locked reroll can transpose the first bass note.
    if (!r.draftReroll) assert(previous.a.steps[first].note == v.a.steps[first].note);
    // The bass changes its pickup. P2 develops P1's rhythm, while P3
    // can also develop the call by changing pitch on the same attacks.
    assert(__builtin_popcount(previous.bass ^ v.bass) >= 2);
    if (depth == 1) assert(__builtin_popcount(previous.reply ^ v.reply) >= 2);
    assert(!(v.reply & 0x1111u));
  }
  assert(house_test::developsCall(p[1].b, p[2].b));
  // A pickup reserved by either bass part must not split the shared entry.
  if (!r.draftReroll)
    assert(__builtin_ctz(p[1].reply) == __builtin_ctz(p[2].reply));
  return house_test::isM2Lift(p[1].b, p[2].b, r.recipe);
}

void checkTimingChoices(uint8_t depth) {
  Request r{};
  r.generativeMode = 9;
  r.realizationDepth = depth;
  r.phraseBars = 4;
  r.barOrdinal = 0;
  bool early = false, late = false, compact = false, syncopated = false;
  SynthPattern reference{};
  for (r.press = 0; r.press < 52 * 7; r.press += 52) {
    r.recipe = 0;
    SynthPattern bass{}, original{}, otherBass{}, club{};
    writePairedGroove(r, depth, bass, original, nullptr);
    if (!r.press) reference = bass;
    assert(!std::memcmp(&reference, &bass, sizeof bass));
    r.recipe = 22;
    writePairedGroove(r, depth, otherBass, club, nullptr);
    assert(!std::memcmp(&bass, &otherBass, sizeof bass));
    const auto a = onsetMask(original), b = onsetMask(club);
    assert(__builtin_popcount(a) == depth + 1 && __builtin_popcount(b) == depth + 1);
    assert(!(a & onsetMask(bass)) && !(b & onsetMask(bass)));
    const int start = __builtin_ctz(a), end = 31 - __builtin_clz(a);
    const int next = __builtin_ctz(a & (a - 1));
    assert(__builtin_ctz(b) == start);
    early |= start <= 2 && next - start >= 8;
    late |= start >= 5 && end >= 13;
    compact |= end - start <= 4;
    syncopated |= start >= 5 && 31 - __builtin_clz(b) < end && !(b & 0x1111u);
  }
  assert(early && late && compact && syncopated);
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
  checkTimingChoices(1);
  checkTimingChoices(2);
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
    unsigned lifts = 0;
    for (r.press = 0; r.press < 52; ++r.press) lifts += checkOpening(r);
    assert(lifts);  // The M2 figure remains available on every path.
  }
  std::puts("House P1/P2/P3 openings: 624 same-idea comparisons passed");
}
