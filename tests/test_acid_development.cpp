#include "arduino_compat.h"
#include "src/generation/migration/glide_development.h"

#include <cassert>
#include <cstdio>
#include <cstring>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterRhythm;
using GenreIdiom::Request;
namespace cells = GenreIdiom::genre_lab::cells;

SynthPattern hook() {
  SynthPattern p{};
  for (int i : {0, 1, 2, 3, 6, 7, 8, 9, 11, 14, 15}) {
    p.steps[i].note = 36 + (i % 4) * 3;
    p.steps[i].velocity = 78;
  }
  p.steps[0].accent = true;
  p.steps[7].note = p.steps[6].note;
  p.steps[7].slide = true; // tied continuation
  p.steps[15].slide = true; // existing legato
  return p;
}

void unchanged(Request r, SynthPattern p, uint16_t blocked = 0) {
  const auto before = p;
  assert(!glide_development::apply(r, stepBit(0), blocked, p));
  assert(!std::memcmp(&before, &p, sizeof p));
}

void safety(Request r, SynthPattern p, StepMask harmony, uint16_t blocked) {
  const auto before = p;
  const bool changed = glide_development::apply(r, harmony, blocked, p);
  auto again = before;
  assert(glide_development::apply(r, harmony, blocked, again) == changed);
  assert(!std::memcmp(&p, &again, sizeof p));
  assert(changed == (std::memcmp(&p, &before, sizeof p) != 0));
  assert(cells::onsetMask(p) == cells::onsetMask(before));
  for (int i = 0; i < 16; ++i) {
    const auto& s = p.steps[i];
    const auto& old = before.steps[i];
    assert(s.note == old.note);
    if (old.note < 0 || old.slide || (blocked & (1u << i)))
      assert(!std::memcmp(&s, &old, sizeof s));
    if (s.slide && !old.slide) {
      assert(r.realizationDepth == 2 && i > 0 && !(harmony & stepBit(i)));
      assert(p.steps[i-1].note >= 0 && p.steps[i-1].note != s.note);
    }
  }
}
}

int main() {
  Request r{};
  r.realizationDepth = 0;
  unchanged(r, hook());
  r.realizationDepth = 2;
  r.hasKeptBass = true;
  unchanged(r, hook());
  r.hasKeptBass = false;
  r.barFunction = BarFunction::Break;
  unchanged(r, hook());
  r.barFunction = BarFunction::Statement;
  r.generativeMode = 14;
  unchanged(r, hook());
  r.generativeMode = 0;
  r.recipe = 23;
  unchanged(r, hook());
  r.recipe = 0;
  unchanged(r, hook(), 0xffff);
  unchanged(r, {});
  SynthPattern single{};
  single.steps[3].note = 42;
  unchanged(r, single);
  // The same phrase card marks the same hook on the return. Explicit recipes
  // prefer opposite sides of the beat even on identical input pitches.
  r.realizationDepth = 1;
  for (int recipe : {6, 7}) {
    r.recipe = recipe;
    r.barOrdinal = 0;
    auto opening = hook();
    assert(glide_development::apply(r, stepBit(0), 0x1111, opening));
    assert(opening.steps[recipe == 6 ? 3 : 1].accent);
    r.barOrdinal = 2;
    auto reprise = hook();
    assert(glide_development::apply(r, stepBit(0), 0x1111, reprise));
    assert(!std::memcmp(&opening, &reprise, sizeof opening));
  }
  // Never turn a unison into a tie, glide through a rest, or connect
  // different harmonic events. The destination is deliberately unblocked.
  r.realizationDepth = 2;
  for (int kind = 0; kind < 3; ++kind) {
    SynthPattern pair{};
    pair.steps[kind == 0 ? 1 : 2].note = 40;
    pair.steps[3].note = kind == 1 ? 40 : 43;
    assert(glide_development::apply(r, stepBit(0) | (kind == 2 ? stepBit(3) : 0), 0, pair));
    assert(!pair.steps[3].slide && pair.steps[3].accent);
  }
  for (int recipe : {0, 6, 7, 25}) {
    r.recipe = recipe;
    int accents = 0, slides = 0;
    for (unsigned press = 0; press < 16; ++press) {
      r.press = press;
      for (unsigned bar = 0; bar < 4; ++bar) {
        r.barOrdinal = bar;
        for (int depth : {1, 2}) {
          r.realizationDepth = depth;
          const auto original = hook();
          auto p = original;
          assert(glide_development::apply(r, stepBit(0) | stepBit(8), 0x1111, p));
          for (int i = 0; i < 16; ++i) {
            accents += depth == 1 && !original.steps[i].accent && p.steps[i].accent;
            slides += depth == 2 && !original.steps[i].slide && p.steps[i].slide;
          }
          for (int boundary = 0; boundary < 16; ++boundary)
            safety(r, original, stepBit(0) | stepBit(boundary), 0x1111u | (1u << boundary));
          safety(r, original, 0xffff, 0);
          if (recipe == 0 || recipe == 25) {
            SynthPattern a{}, b{};
            assert(GenreIdiom::apply(r, a, b));
            safety(r, a, stepBit(0) | stepBit(8), 0x1111 | cells::onsetMask(b));
          }
        }
      }
    }
    assert(accents && slides);
    std::printf("Acid %d P2 accents=%d P3 slides=%d\n", recipe, accents, slides);
  }
}
