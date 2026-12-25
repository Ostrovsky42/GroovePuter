#include "arduino_compat.h"
#include "src/generation/migration/chop_development.h"

#include <cassert>
#include <cstdio>
#include <cstring>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterRhythm;
using GenreIdiom::genre_lab::cells::onsetMask;
using chop_development::apply;

SynthPattern phrase() {
  SynthPattern p{};
  GenreIdiom::detail::place(p, 0, 60, 1, 90, true);
  GenreIdiom::detail::place(p, 2, 63, 3, 78, false);
  GenreIdiom::detail::place(p, 8, 67, 1, 81, false);
  GenreIdiom::detail::place(p, 14, 70, 2, 93, true);
  return p;
}

void unchanged(GenreIdiom::Request r, const SynthPattern& src, uint16_t blocked = 0) {
  auto p = src;
  apply(r, stepBit(8), blocked, p);
  assert(!std::memcmp(&p, &src, sizeof p));
}

void checkFragment() {
  GenreIdiom::Request r{};
  r.generativeMode = 11;
  r.realizationDepth = 2;
  SynthPattern src{};
  GenreIdiom::detail::place(src, 0, 60, 1, 90, false);
  GenreIdiom::detail::place(src, 1, 64, 1, 80, false);
  GenreIdiom::detail::place(src, 12, 67, 3, 92, true);
  // Only the two slots before the next chord can take the fragment.
  const uint16_t blocked = 0xff3f;
  r.press = 1;
  auto p = src;
  apply(r, stepBit(8), blocked, p);
  assert(p.steps[6].note == 60 && p.steps[7].note == 64);
  assert(p.steps[6].velocity < 90 && p.steps[7].velocity < p.steps[6].velocity);
  assert(p.steps[12].accent && p.steps[13].slide && p.steps[14].slide);
  p = src;
  apply(r, stepBit(7), blocked, p);
  assert(p.steps[6].note == 64 && p.steps[7].note < 0);
  r.keptKickMask = 0x00c0;
  unchanged(r, src, blocked);
}

void check(uint8_t recipe) {
  GenreIdiom::Request r{};
  r.generativeMode = 11;
  r.recipe = recipe;
  const auto src = phrase();
  r.realizationDepth = 0;
  unchanged(r, src);
  r.realizationDepth = 2;
  r.barFunction = BarFunction::Break;
  unchanged(r, src);
  r.barFunction = BarFunction::Statement;
  unchanged(r, SynthPattern{});
  unchanged(r, src, 0xffff);
  int changes[2]{}, different = 0, cuts = 0, repeats = 0;
  for (unsigned press = 0; press < 24; ++press) {
    r.press = press;
    r.keptKickMask = 0x0202;
    SynthPattern pair[] = {src, src};
    for (int depth = 1; depth <= 2; ++depth) {
      r.realizationDepth = depth;
      auto& p = pair[depth-1];
      auto repeat = src;
      for (auto part : {&p, &repeat}) apply(r, stepBit(8), 0x0400, *part);
      assert(!std::memcmp(&p, &repeat, sizeof p));
      changes[depth-1] += std::memcmp(&p, &src, sizeof p) != 0;
      auto added = onsetMask(p) & ~onsetMask(src);
      assert(!(added & (0x0400 | r.keptKickMask)));
      assert(__builtin_popcount(added) <= 2);
      repeats += added != 0;
      cuts += p.steps[4].note < 0;
      for (int i = 0; i < 16; ++i) {
        const auto& note = p.steps[i];
        if (onsetMask(src) & (1u << i) || i >= 14)
          assert(!std::memcmp(&note, &src.steps[i], sizeof note));
        if (note.slide) assert(i && p.steps[i-1].note == note.note);
        if (added & (1u << i)) {
          assert(!note.accent && !note.slide && note.velocity < 78);
          assert(i < 8 ? note.note == 60 || note.note == 63 : note.note == 67);
        }
      }
      auto split = src;
      apply(r, 0xffff, 0, split);
      assert(onsetMask(split) == onsetMask(src));
    }
    different += std::memcmp(&pair[0], &pair[1], sizeof src) != 0;
  }
  assert(changes[0] && changes[1] && cuts && repeats && different);
}
} // namespace

int main() {
  checkFragment();
  GenreIdiom::Request loop{};
  loop.generativeMode = 11;
  loop.realizationDepth = 2;
  loop.barOrdinal = 1;
  SynthPattern held{};
  GenreIdiom::detail::place(held, 0, 60, 6, 90, false);
  GenreIdiom::detail::place(held, 12, 64, 2, 90, true);
  auto cut = held;
  apply(loop, stepBit(8), 0, cut);
  assert((onsetMask(cut) & 0x14) == 0x14 && cut.steps[5].slide);
  cut = held;
  apply(loop, stepBit(4), 0, cut);
  assert(!(onsetMask(cut) & 0x14));
  for (uint8_t recipe : {0, 16, 17, 34, 42}) check(recipe);
  GenreIdiom::Request other{};
  for (int mode = 0; mode < 16; ++mode) {
    other.generativeMode = mode;
    other.recipe = mode == 11 ? 23 : 0;
    unchanged(other, phrase());
  }
  std::puts("Hip-Hop development: PASS");
}
