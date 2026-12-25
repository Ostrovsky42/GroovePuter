#include "arduino_compat.h"
#include "src/generation/migration/response_variation.h"
#include "src/generation/migration/sub_development.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <set>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterRhythm;
using GenreIdiom::Request;
namespace cells = GenreIdiom::genre_lab::cells;

bool same(const SynthPattern& a, const SynthPattern& b) {
  return std::memcmp(&a, &b, sizeof a) == 0;
}

void verify(Request r, StepMask clock, uint16_t blocked, const SynthPattern& source) {
  SynthPattern a = source, b = source;
  const bool changed = sub_development::apply(r, clock, blocked, a);
  assert(changed == !same(a, source));
  assert(sub_development::apply(r, clock, blocked, b) == changed && same(a, b));
  const auto original = cells::onsetMask(source);
  const auto attacks = cells::onsetMask(a);
  assert((attacks & original) == original);
  assert(!((attacks ^ original) & (blocked | 0x1111)));
  assert(__builtin_popcount(attacks ^ original) <= 1);
  int last = -1;
  for (unsigned s = 0; s < 16; ++s) {
    const auto bit = 1u << s;
    if (clock & stepBit(s)) last = -1;
    if (source.steps[s].note >= 0) last = source.steps[s].note;
    if ((original | blocked) & bit)
      assert(!std::memcmp(&source.steps[s], &a.steps[s], sizeof(SynthStep)));
    if (a.steps[s].note >= 0) assert(a.steps[s].note == last);
    if (source.steps[s].note < 0 && a.steps[s].slide)
      assert(s && !(clock & stepBit(s)) && a.steps[s-1].note == a.steps[s].note);
  }
}

void guards() {
  Request r{};
  r.generativeMode = 14;
  r.realizationDepth = 2;
  r.keptKickMask = 0x0401;
  SynthPattern a{};
  assert(!sub_development::apply(r, stepBit(0), 0, a));
  a.steps[0].note = 36;
  const auto before = a;
  for (unsigned i = 0; i < 16; ++i) {
    r.press = i;
    for (int guard = 0; guard < 7; ++guard) {
      Request off = r;
      if (guard == 0) off.realizationDepth = 0;
      if (guard == 1) off.hasKeptBass = true;
      if (guard == 2) off.barFunction = BarFunction::Break;
      if (guard == 3) off.generativeMode = 7;
      if (guard == 4) off.recipe = 22;
      if (guard == 5) off.liveliness = 0;
      assert(!sub_development::apply(off, stepBit(0), guard == 6 ? 0xffff : 0, a));
      assert(same(a, before));
    }
    verify(r, stepBit(0) | stepBit(3), 0x0403, before);
    assert(!sub_development::apply(r, stepBit(0) | stepBit(1), 0, a));
  }
}

void checkKickAndRelease() {
  Request r{};
  r.generativeMode = 14;
  r.realizationDepth = 1;
  SynthPattern a{};
  GenreIdiom::detail::place(a, 0, 36, 2, 104, true);
  GenreIdiom::detail::place(a, 8, 43, 2, 104, true);
  const auto source = a;
  for (int kick : {2, 10}) {
    a = source;
    r.keptKickMask = 1u << kick;
    assert(sub_development::apply(r, stepBit(0), r.keptKickMask, a));
    assert(a.steps[kick-1].note < 0);
    assert(a.steps[kick == 2 ? 9 : 1].slide);
    assert(cells::onsetMask(a) == 0x0101);
  }
  // Sparse bass anticipates the next kick once on a weak subdivision.
  r.realizationDepth = 2;
  r.press = 1;
  r.keptKickMask = 1u << 4;
  a = SynthPattern{};
  a.steps[0].note = 40;
  assert(sub_development::apply(r, stepBit(0), r.keptKickMask, a));
  assert(cells::onsetMask(a) == 9 && a.steps[3].note == 40);
}

void profile(int recipe) {
  Request r{};
  r.generativeMode = 14;
  r.recipe = recipe;
  r.phraseBars = 4;
  std::set<uint16_t> rhythms[2];
  int changes[2]{}, gates = 0, syncopations = 0;
  for (unsigned press = 0; press < 32; ++press) {
    r.press = press;
    r.salt = press * 977;
    for (unsigned bar = 0; bar < 4; ++bar) {
      r.barOrdinal = bar;
      for (int depth = 1; depth <= 2; ++depth) {
        r.realizationDepth = depth;
        SynthPattern bass{}, lead{};
        DrumPatternSet drums{};
        GenreIdiom::IdeaPlan plan{};
        assert(GenreIdiom::apply(r, bass, lead, &plan, &drums));
        r.keptKickMask = cells::kickMaskOf(drums);
        const StepMask clock = stepBit(0) | stepBit(8);
        response_variation::apply(r, clock, plan.protectedLeadSilence[bar],
                                  cells::onsetMask(bass), lead);
        const uint16_t blocked = cells::onsetMask(lead) | r.keptKickMask |
                                 plan.protectedBassSilence[bar];
        response_variation::subPickup(r, clock, blocked, bass);
        verify(r, clock, blocked, bass);
        const auto mask = cells::onsetMask(bass);
        if (sub_development::apply(r, clock, blocked, bass)) {
          ++changes[depth-1];
          gates += mask == cells::onsetMask(bass);
          syncopations += mask != cells::onsetMask(bass);
        }
        rhythms[depth-1].insert(cells::onsetMask(bass));
      }
    }
  }
  std::printf("recipe %d: changed %d/%d of 128 each, rhythms %zu/%zu, gates %d\n",
              recipe, changes[0], changes[1], rhythms[0].size(), rhythms[1].size(), gates);
  assert(changes[0] && changes[1] && gates && syncopations);
  assert(rhythms[0].size() >= 4 && rhythms[1].size() >= 4);
}
} // namespace

int main() {
  guards();
  checkKickAndRelease();
  for (int recipe : {0, 18, 19, 20, 21, 27}) profile(recipe);
}
