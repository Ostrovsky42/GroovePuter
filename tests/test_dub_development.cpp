#include "arduino_compat.h"
#include "src/generation/migration/skank_development.h"
#include <cassert>
#include <cstdio>
#include <cstring>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterRhythm;
using GenreIdiom::genre_lab::cells::onsetMask;

SynthPattern line(uint16_t attacks) {
  SynthPattern p{};
  for (unsigned i = 0; i < 16; ++i) {
    if (!(attacks & (1u << i))) continue;
    p.steps[i].note = i < 8 ? 60 : 65;
    p.steps[i].velocity = 83;
  }
  return p;
}

void unchanged(GenreIdiom::Request r, const SynthPattern& original, uint16_t blocked = 0) {
  auto p = original;
  skank_development::apply(r, stepBit(8), blocked, p);
  assert(!std::memcmp(&p, &original, sizeof p));
}

void checkRecipe(uint8_t recipe) {
  GenreIdiom::Request r{};
  r.generativeMode = 5;
  r.recipe = recipe;
  const auto sparse = line(0x4004);
  const auto dense = line(0x4444);
  r.realizationDepth = 0;
  unchanged(r, sparse);
  unchanged(r, dense);
  r.realizationDepth = 2;
  r.barFunction = BarFunction::Break;
  unchanged(r, sparse);
  unchanged(r, dense);
  r.barFunction = BarFunction::Statement;
  unchanged(r, SynthPattern{});
  unchanged(r, sparse, 0xffff);
  unchanged(r, dense, 0xffff);
  // A one-bar rework leaves the gap between two offbeats open.
  unchanged(r, line(0x4048));
  unchanged(r, line(0x4410));
  auto onBeat = line(0x0410);
  skank_development::apply(r, stepBit(8), 0, onBeat);
  assert(onsetMask(onBeat) == 0x0450 && onBeat.steps[6].note == 60);
  auto split = line(0x0410);
  skank_development::apply(r, stepBit(5), 0, split);
  assert(onsetMask(split) == 0x0410);
  for (int depth : {1, 2}) {
    int replies = 0, breaths = 0;
    r.realizationDepth = depth;
    for (int draw = 0; draw < 32; ++draw) {
      r.press = draw;
      for (auto src : {sparse, dense}) {
        auto p = src;
        auto repeat = src;
        for (auto part : {&p, &repeat})
          skank_development::apply(r, stepBit(8), 0, *part);
        assert(!std::memcmp(&p, &repeat, sizeof p));
        for (int s : {2, 14}) assert(!std::memcmp(&p.steps[s], &src.steps[s], sizeof(SynthStep)));
        const auto added = onsetMask(p) & ~onsetMask(src);
        const auto lost = onsetMask(src) & ~onsetMask(p);
        assert(!(added & ~0x4444u) && __builtin_popcount(added | lost) <= 1);
        if (added) {
          ++replies;
          const auto i = __builtin_ctz(added);
          assert(i == 6 && p.steps[i].note == 60);
          assert(!p.steps[i].accent && !p.steps[i].slide && p.steps[i].velocity < 83);
        }
        breaths += lost != 0;
      }
      unchanged(r, sparse, 0x0040); // the other gap lies across a chord change
      auto held = dense;
      held.steps[6].accent = true;
      held.steps[11] = held.steps[10];
      held.steps[11].slide = true;
      unchanged(r, held);
    }
    assert(replies > 0);
    if (depth == 2) assert(breaths > 0);
  }
}
} // namespace

int main() {
  for (int recipe : {0, 5, 10, 11, 30}) checkRecipe(recipe);
  GenreIdiom::Request other{};
  for (int mode = 0; mode < 16; ++mode) {
    other.generativeMode = mode;
    other.recipe = mode == 5 ? 23 : 0;
    for (int i = 0; i < 16; ++i) {
      other.press = i;
      unchanged(other, line(0x4004));
    }
  }
  std::puts("Dub development: PASS");
}
