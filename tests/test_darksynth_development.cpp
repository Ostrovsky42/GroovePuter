#include "arduino_compat.h"
#include "src/generation/migration/pulse_development.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <set>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterRhythm;
using GenreIdiom::genre_lab::cells::onsetMask;
using pulse_development::apply;

// The two GENRE masks in the 123456 control. Retain the octave jumps,
// the chromatic approach and the actual accent/velocity pattern.
SynthPattern drive(uint16_t mask) {
  SynthPattern p{};
  const int notes[] = {36,36,36,36,36,36,36,36,48,36,36,37,36,36,48,36};
  const int velocities[] = {112,70,74,100,72,70,104,72,108,70,74,96,100,72,106,74};
  for (int s = 0; s < 16; ++s)
    if (mask & (1u << s))
      GenreIdiom::detail::place(p, s, notes[s], 1, velocities[s], (0x0149u >> s) & 1u);
  return p;
}

void unchanged(const GenreIdiom::Request& r, const SynthPattern& original,
               StepMask harmony = 0, uint16_t blocked = 0) {
  auto p = original;
  assert(!apply(r, harmony, blocked, p));
  assert(!std::memcmp(&p, &original, sizeof p));
}

void check(uint8_t recipe) {
  GenreIdiom::Request r{};
  r.generativeMode = 2;
  r.recipe = recipe;
  const auto full = drive(0xffff);
  r.realizationDepth = 0;
  unchanged(r, full);
  r.realizationDepth = 2;
  r.hasKeptBass = true;
  unchanged(r, full);
  r.hasKeptBass = false;
  r.barFunction = BarFunction::Break;
  unchanged(r, full);
  r.barFunction = BarFunction::Statement;
  unchanged(r, SynthPattern{});
  unchanged(r, full, 0, 0xffff);
  unchanged(r, full, 0xffff);
  unchanged(r, drive(0x555d), 0xffff);
  auto held = full;
  held.steps[2].slide = true;
  unchanged(r, held, 0, 0xfffd);
  int rests = 0, ties = 0, replies = 0, contrasts = 0;
  std::set<uint16_t> rhythms[2];
  for (unsigned draw = 0; draw < 32; ++draw) {
    r.press = draw;
    r.keptKickMask = recipe == 28 ? 0x0501 : 0x1111;
    const uint16_t blocked = 0x8949;
    for (auto mask : {0xffff, 0x555d}) {
      auto original = drive(mask);
      SynthPattern pair[] = {original, original};
      for (int d = 0; d < 2; ++d) {
        auto& p = pair[d];
        r.realizationDepth = d+1;
        auto repeat = original;
        const bool changed = apply(r, stepBit(8), blocked, p);
        assert(apply(r, stepBit(8), blocked, repeat) == changed);
        assert(!std::memcmp(&p, &repeat, sizeof p));
        assert(changed == !!std::memcmp(&p, &original, sizeof p));
        rhythms[d].insert(onsetMask(p));
        for (int s = 0; s < 16; ++s) {
          const auto& from = original.steps[s];
          const auto& to = p.steps[s];
          if (!std::memcmp(&from, &to, sizeof from)) continue;
          assert(s > 0 && s < 14 && !((blocked | r.keptKickMask) & (1u << s)));
          assert(!from.accent && !from.slide);
          if (from.note >= 0) {
            assert(original.steps[s-1].note == from.note && from.velocity < 80);
          }
          if (to.slide) {
            assert(to.note >= 0 && to.note == p.steps[s-1].note);
            ++ties;
          } else if (to.note < 0) {
            ++rests;
          } else {
            assert(from.note < 0 && to.note % 12 == p.steps[s-1].note % 12);
            ++replies;
          }
        }
      }
      contrasts += onsetMask(pair[0]) != onsetMask(pair[1]);
    }
  }
  assert(rests && ties && replies && contrasts >= 32);
  for (const auto& seen : rhythms) assert(seen.size() >= 4);
}
} // namespace

int main() {
  check(0);
  check(28);
  GenreIdiom::Request other{};
  for (int mode = 0; mode < 16; ++mode) {
    other.generativeMode = mode;
    other.recipe = mode == 2 ? 23 : 0;
    unchanged(other, drive(0xffff));
  }
  std::puts("Darksynth pulse development: PASS");
}
