#include "arduino_compat.h"
#include "src/generation/migration/rhythm_vocabulary.h"

#include <cassert>
#include <cstdio>
#include <cstring>

SerialMock Serial;
SDMock SD;
using namespace GroovePuterRhythm;
using GenreIdiom::genre_lab::cells::onsetMask;

static bool same(const SynthPattern& a, const SynthPattern& b) {
  return std::memcmp(a.steps, b.steps, sizeof(a.steps)) == 0;
}

static void check(unsigned mode, unsigned recipe, unsigned depth) {
  GenreIdiom::Request r{};
  r.genreVocabulary = true;
  r.generativeMode = mode;
  r.recipe = recipe;
  r.realizationDepth = depth;
  bool dry = false, glide = false, sustain = false, displaced = false;
  bool chopped = false, muted = false, clipped = false;
  for (r.press = 0; r.press < 32; ++r.press) {
    SynthPattern a{}, original{};
    DrumPatternSet kit{};
    assert(GenreIdiom::apply(r, a, original, nullptr, &kit));
    const auto low = onsetMask(a);
    const auto blocked = low | GenreIdiom::genre_lab::cells::kickMaskOf(kit);
    auto vary = [&](GenreIdiom::Request request, SynthPattern b, uint16_t rest = 0) {
      rhythm_vocabulary::apply(request, stepBit(0) | stepBit(8), rest, low, a, kit, b);
      return b;
    };
    const auto b = vary(r, original);
    assert(same(b, vary(r, original)));
    assert(!onsetMask(vary(r, SynthPattern{})));
    assert(same(original, vary(r, original, 0xffffu)));
    auto other = r;
    other.genreVocabulary = false;
    assert(same(original, vary(other, original)));
    other = r;
    other.takeReply = true;
    assert(same(original, vary(other, original)));
    other = r;
    other.barFunction = BarFunction::Break;
    assert(same(original, vary(other, original)));
    // No pickup may borrow the wrong chord, even if the space is free.
    auto shortChords = original;
    rhythm_vocabulary::apply(r, 0xffffu, 0, low, a, kit, shortChords);
    if (mode == 14) {
      // Closing a gate is harmless across chords. Moving an attack is not.
      assert(onsetMask(shortChords) == onsetMask(original));
      auto noSnare = original;
      rhythm_vocabulary::apply(r, 0, 0, low, a, DrumPatternSet{}, noSnare);
      assert(same(original, noSnare));
    } else assert(same(original, shortChords));
    const auto before = onsetMask(original), after = onsetMask(b);
    assert(!(after & ~before & blocked));
    assert(bool(before) == bool(after));
    dry |= same(b, original);
    displaced |= (after & ~before) && (before & ~after);
    for (int i = 0; i < 16; ++i) {
      const auto& old = original.steps[i];
      const auto& note = b.steps[i];
      if (note.note < 0) {
        clipped |= old.note >= 0 && old.slide;
        continue;
      }
      bool found = false;
      for (const auto& source : original.steps) found |= source.note == note.note;
      assert(found);
      if (note.slide) {
        assert(i && b.steps[i-1].note >= 0);
        glide |= !old.slide && note.note != b.steps[i-1].note;
        sustain |= old.note < 0 && note.note == b.steps[i-1].note;
      }
      if ((after & ~before) & (1u << i)) {
        muted |= i && note.note == b.steps[i-1].note && note.velocity < b.steps[i-1].velocity;
        chopped |= i >= 2 && old.slide && b.steps[i-1].note < 0 &&
                   b.steps[i-2].note == note.note && note.velocity < old.velocity;
      }
    }
    if (mode == 0) assert(before == after);
    if (mode == 7 || mode == 14)
      assert(__builtin_popcount(before) == __builtin_popcount(after));
  }
  assert(dry);
  if (mode == 0) assert(glide && sustain);
  if (mode == 7) assert(displaced);
  if (mode == 11) assert(chopped);
  if (mode == 12) assert(sustain && muted);
  if (mode == 14) assert(clipped && displaced);
}

int main() {
  constexpr unsigned templates[][2] = {
      {0, 0}, {0, 25}, {7, 0}, {7, 32}, {11, 0}, {11, 16}, {11, 34},
      {12, 0}, {12, 35}, {14, 0}, {14, 20}, {14, 27}};
  for (const auto& entry : templates)
    for (unsigned depth : {1, 2}) check(entry[0], entry[1], depth);
  puts("GENRE rhythmic variation: PASS");
}
