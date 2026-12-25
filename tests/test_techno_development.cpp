// Host-only T1 check. Count only A/B attacks, never hats, pitch or velocity.
#include "arduino_compat.h"
#include "src/generation/idiom/genre_idiom.h"

#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <set>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GenreIdiom;
namespace cells = GenreIdiom::genre_lab::cells;

using Phrase = std::array<uint16_t, 8>;
Phrase render(Request r, int bars, bool checkKeep) {
  Phrase phrase{};
  r.phraseBars = bars;
  for (int bar = 0; bar < bars; ++bar) {
    r.barOrdinal = bars == 1 ? kNoBarOrdinal : bar;
    SynthPattern a{}, b{};
    DrumPatternSet drums{};
    drums.voices[0].steps[7].hit = 1;
    assert(apply(r, a, b, nullptr, &drums));
    const auto kick = cells::kickMaskOf(drums);
    if (r.recipe == 23) assert((kick & 0x1111) == 0x1111);
    else assert(kick == 0x0080); // Original may have a broken kick.
    phrase[2*bar] = cells::onsetMask(a);
    phrase[2*bar+1] = cells::onsetMask(b);
    if (!checkKeep) continue;
    assert(!(phrase[2*bar] & phrase[2*bar+1]));
    Request kept = r;
    kept.hasKeptBass = true;
    kept.kickFromKept = true;
    kept.keptBassMask = 0x44a4;
    kept.keptKickMask = 0x0409;
    SynthPattern sentinel{};
    sentinel.steps[0].note = 95;
    const auto original = sentinel;
    assert(apply(kept, sentinel, b));
    assert(!std::memcmp(&sentinel, &original, sizeof original));
    assert(!(cells::onsetMask(b) & kept.keptBassMask));
    kept.keptBassMask = 0xffff;
    assert(apply(kept, sentinel, b));
    assert(!cells::onsetMask(b));
  }
  return phrase;
}

void checkFaithfulAndHarmony(int recipe) {
  Request r{};
  r.generativeMode = 10;
  r.recipe = recipe;
  r.level = r.realizationDepth = 0;
  SynthPattern a{}, b{};
  assert(apply(r, a, b));
  // First P1 of the original deep-chord table, including its held low notes.
  assert(cells::onsetMask(a) == 0x0909 && cells::onsetMask(b) == 0xc4c4);
  const int expected[] = {36,36,36,31,31,-1,-1,-1,34,34,34,31,31,-1,-1,-1};
  for (int i = 0; i < 16; ++i) assert(a.steps[i].note == expected[i]);

  StepChords chords{};
  chords.valid = true;
  for (int s = 0; s < 16; ++s) {
    Request local{};
    local.rootPitchClass = s < 2 ? 0 : s < 9 ? 5 : 7;
    chords.steps[s] = cells::tonicChord(local);
  }
  r.chords = &chords;
  r.level = 1;
  for (int d : {1, 2}) for (unsigned press = 0; press < 22; ++press) {
    r.press = press;
    r.realizationDepth = d;
    for (int density : {0, 1, 2}) {
      r.liveliness = density;
      assert(apply(r, a, b));
      for (auto part : {&a, &b}) for (int s = 0; s < 16; ++s) {
        const auto& note = part->steps[s];
        if (note.note < 0) continue;
        assert(chords.steps[s].chordPcs & (1u << (note.note % 12)));
        if (note.slide) assert(s > 0 && s != 2 && s != 9 && part->steps[s-1].note == note.note);
      }
    }
  }
}

void run(int recipe, int bars, unsigned first, unsigned stride) {
  Request r{};
  r.generativeMode = 10;
  r.recipe = recipe;
  std::set<Phrase> patterns[2];
  int returns[2]{}, contrast = 0;
  for (unsigned i = 0; i < 16; ++i) {
    r.press = first + i * stride;
    Phrase pair[2]{};
    for (int d = 0; d < 2; ++d) {
      r.realizationDepth = d + 1;
      auto& phrase = pair[d];
      phrase = render(r, bars, true);
      assert(phrase == render(r, bars, false));
      patterns[d].insert(phrase);
      int intact = 0;
      for (int bar = 0; bar < bars; ++bar)
        intact += __builtin_popcount(phrase[2*bar] & 0x0909u) >= 3;
      returns[d] += intact >= (bars == 1 ? 1 : 3);
    }
    int changes = 0;
    for (int n = 0; n < bars*2; ++n) changes += __builtin_popcount(pair[0][n] ^ pair[1][n]);
    contrast += changes >= 2;
  }
  for (int d = 0; d < 2; ++d) {
    assert(patterns[d].size() >= 8);
    assert(returns[d] >= 12);
  }
  assert(contrast >= 12);
}
} // namespace

int main() {
  for (int recipe : {0, 23}) checkFaithfulAndHarmony(recipe);
  for (int recipe : {0, 23}) for (int bars : {1, 4})
    for (int stride : {1, 2}) for (int first = 0; first < 22; ++first)
      run(recipe, bars, first, stride);
  std::puts("Techno T1: 176 windows, ostinato, P2/P3 contrast, KEEP and drums passed");
}
