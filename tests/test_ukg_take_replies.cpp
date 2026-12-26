// Draft B is written against the actual occupied steps of A, including its ties.
#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GenreIdiom;
namespace cells = genre_lab::cells;

uint16_t sounding(const SynthPattern& p) {
  uint16_t mask = 0;
  for (int s = 0; s < 16; ++s)
    if (p.steps[s].note >= 0) mask |= 1u << s;
  return mask;
}

void draftOpenings(int recipe, int depth) {
  Request r{};
  r.generativeMode = 13;
  r.takeReply = true;
  r.recipe = recipe;
  r.realizationDepth = depth;
  r.phraseBars = 4;
  r.barOrdinal = 0;
  std::set<std::pair<uint16_t, int>> replies;
  bool sparse = false;
  for (unsigned draw = 1; draw <= 32; ++draw) {
    r.press = draw;
    r.salt = draw * 977u;
    r.hasKeptBass = false;
    SynthPattern a{}, original{};
    assert(apply(r, a, original));
    r.hasKeptBass = true;
    r.keptBassMask = sounding(a);
    SynthPattern low{}, high{};
    assert(apply(r, low, high));
    assert(!std::memcmp(&a, &low, sizeof a));
    const uint16_t mask = cells::onsetMask(high);
    assert(!(mask & r.keptBassMask));
    sparse |= __builtin_popcount(mask) == 1;
    if (__builtin_popcount(mask) < 2) continue;
    const int first = __builtin_ctz(mask);
    const int next = __builtin_ctz(mask & (mask - 1));
    const int interval = high.steps[next].note - high.steps[first].note;
    if (interval) replies.emplace(mask, interval);
  }
  std::printf("UKG %d P%d: %zu moving replies\n", recipe, depth + 1, replies.size());
  assert(sparse && replies.size() > 1);
}

void gaps(int depth) {
  Request r{};
  r.generativeMode = 13;
  r.takeReply = true;
  r.realizationDepth = depth;
  r.phraseBars = 4;
  r.barOrdinal = 0;
  r.hasKeptBass = true;
  r.keptBassMask = 0xffffu ^ ((1u << 3) | (1u << 7) | (1u << 15));
  IdeaPlan plan{};
  SynthPattern a{}, b{};
  a.steps[1].note = 41;
  b.steps[3].note = 67;
  b.steps[6].note = 70;
  b.steps[9].note = 67;
  const auto original = b;
  auto check = [&](bool answer) {
    b = original;
    two_step::varyTemplate(r, plan, a, b);
    assert(b.steps[3].note == 67);
    assert(b.steps[7].note == (answer ? 70 : -1));
    const unsigned tail = r.barOrdinal == 3 ? 0 : 0x8000u;
    assert(cells::onsetMask(b) == (tail | (answer ? 0x88u : 0x08u)));
  };
  // One gap between the repeated notes. A protected gap,
  // break, or ending may not be spent on a displaced stab.
  check(true);
  r.takeReply = false; // Melody also supplies four bars and an actual bass.
  check(false);
  r.takeReply = true;
  for (int bars : {0, 1, 2, 3, 8}) {
    r.phraseBars = bars;
    check(false);
  }
  r.phraseBars = 4;
  r.barOrdinal = 1;
  check(false);
  r.barOrdinal = 2;
  check(true);
  r.draftReroll = true;
  check(false);
  r.barOrdinal = 0;
  check(true);
  r.draftReroll = false;
  r.liveliness = 2;
  check(false);
  r.liveliness = 1;
  plan.protectedLeadSilence[0] = 0x80;
  check(false);
  plan.protectedLeadSilence[0] = 0;
  r.barFunction = GroovePuterRhythm::BarFunction::Break;
  check(false);
  r.barFunction = GroovePuterRhythm::BarFunction::Statement;
  r.barOrdinal = 3;
  check(false);
  r.barOrdinal = 0;
  // Neither a fully occupied bar nor an empty B should produce an attack.
  b = {};
  two_step::varyTemplate(r, plan, a, b);
  assert(!sounding(b));
  r.keptBassMask = 0xffffu;
  b = original;
  two_step::varyTemplate(r, plan, a, b);
  assert(!sounding(b));
}

void blockedStab() {
  Request r{};
  r.generativeMode = 13;
  r.takeReply = true;
  r.hasKeptBass = true;
  r.keptBassMask = 1u << 6;
  SynthPattern b{};
  b.steps[3].note = 67;
  b.steps[6].note = 70;
  auto unchanged = [&](uint16_t rest = 0) {
    const auto before = b;
    assert(!two_step::rescueReply(r, two_step::reply(r), cells::onsetMask(b), rest, b));
    assert(!std::memcmp(&before, &b, sizeof b));
  };
  // Only the next template chord is free. A tied or accented note is
  // also ineligible, even if the current chord still has a gap.
  unchanged(0x0380u);
  b.steps[7].note = 70;
  b.steps[7].slide = true;
  unchanged();
  b.steps[7] = {};
  b.steps[6].accent = true;
  unchanged();
  b.steps[6].accent = false;
  b.steps[12].note = 65;
  unchanged(); // the retained line already moves
}
} // namespace

int main() {
  blockedStab();
  for (int depth : {1, 2}) {
    for (int recipe : {0, 36}) draftOpenings(recipe, depth);
    gaps(depth);
  }
}
