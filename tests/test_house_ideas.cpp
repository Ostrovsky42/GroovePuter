#include "paired_groove_ideas.h"

#include <cassert>
#include <cstdio>
#include <set>

namespace {
using namespace GenreIdiom;

struct Input {
  uint32_t press;
  uint32_t deckSeed;
};

int count(uint16_t mask) {
  int n = 0;
  for (; mask; mask &= mask - 1) ++n;
  return n;
}

void checkWindow(unsigned first, unsigned stride, unsigned depth, unsigned bars) {
  std::set<uint64_t> bass, answers;
  std::set<std::pair<uint64_t, uint64_t>> pairs;
  uint64_t past[2]{}, prevAnswer = 0;
  unsigned families = 0, repeats = 0, contrast = 0;
  for (unsigned t = 0; t < 16; ++t) {
    const auto press = first + stride * t;
    const auto idea = chooseGrooveIdea(Input{press, 2});
    const auto moved = chooseGrooveIdea(Input{press, 42});
    assert(idea.bass == moved.bass && idea.answer == moved.answer &&
           idea.ending == moved.ending && idea.accents == moved.accents);
    families |= 1u << (idea.bass / 2);
    uint64_t a = 0, b = 0;
    bool changed = false;
    for (unsigned i = 0; i < bars; ++i) {
      const auto bar = grooveBar(idea, i, bars, depth, 1);
      const auto other = grooveBar(idea, i, bars, 3 - depth, 1);
      changed |= count(bar.bass ^ other.bass) >= 2 || count(bar.answer ^ other.answer) >= 2;
      a = (a << 16) | bar.bass;
      b = (b << 16) | bar.answer;
    }
    contrast += changed;
    repeats += t >= 2 && a == past[t % 2];
    assert(!t || a != past[(t + 1) % 2] || b != prevAnswer);
    past[t % 2] = a;
    prevAnswer = b;
    bass.insert(a);
    answers.insert(b);
    pairs.emplace(a, b);
  }
  assert(families == 7 && repeats <= 7 && contrast >= 12);
  assert(bass.size() >= 6 && answers.size() >= 6 && pairs.size() >= 8);
}

void checkPhrase(GrooveIdea idea, int depth, int density) {
  const auto start = grooveBar(idea, 0, 4, depth, density);
  const auto loop = grooveBar(idea, 255, 0, depth, density);
  assert(start.bass == loop.bass && start.answer == loop.answer);
  const auto reprise = grooveBar(idea, 2, 4, depth, density);
  const int common = count(start.bass & reprise.bass);
  assert(common >= 2 && common * 2 >= count(start.bass | reprise.bass));
  const auto end = grooveBar(idea, 3, 4, depth, density);
  assert(start.bass != end.bass || start.answer != end.answer);
  for (int i = 0; i < 8; ++i) {
    const auto bar = grooveBar(idea, i, 8, depth, density);
    assert(bar.bass && bar.answer && !(bar.bass & bar.answer));
    assert(!(bar.pickups & ~bar.bass) && !(bar.accents & ~bar.bass));
    assert(bar.accents && !(bar.accents & bar.pickups));
    assert(bar.bassLength >= 1 && bar.bassLength <= 4);
  }
}
} // namespace

int main() {
  using namespace GenreIdiom;
  unsigned choices[6]{};
  for (unsigned t = 0; t < 52; ++t) {
    const auto idea = chooseGrooveIdea(Input{t, 0});
    assert(idea.bass < 6 && idea.answer <= 1 && idea.ending <= 1);
    choices[idea.bass] |= 1u << (2 * idea.answer + idea.ending);
    for (int depth = 0; depth <= 2; ++depth) {
      for (int density = 0; density <= 2; ++density) checkPhrase(idea, depth, density);
      const auto calm = grooveBar(idea, 0, 1, depth, 0);
      const auto normal = grooveBar(idea, 0, 1, depth, 1);
      for (unsigned bar = 0; bar < 8; ++bar) {
        const auto base = grooveBar(idea, bar, 8, depth, 1);
        const auto busy = grooveBar(idea, bar, 8, depth, 2);
        // Density may add an ornament, never trade a stab for a bass note.
        assert((busy.bass & base.bass) == base.bass);
        assert((busy.answer & base.answer) == base.answer);
        assert(busy.accents == base.accents);
        if (bar % 4 == 3) {
          assert(!((busy.bass | busy.answer) & 0x8000));
        } else {
          assert(count(busy.bass) == count(base.bass) + 1);
          assert((busy.bass ^ base.bass) & busy.pickups);
        }
      }
      if (!depth) {
        constexpr uint16_t expected[] = {0x6161, 0x1101, 0x4444};
        assert(normal.bass == expected[idea.bass / 2]);
      }
      const auto lively = grooveBar(idea, 0, 1, depth, 2);
      assert(count(calm.bass) < count(normal.bass) && count(normal.bass) < count(lively.bass));
    }
    for (int stride : {1, 2})
      for (int depth : {1, 2})
        for (int bars : {1, 4}) checkWindow(t, stride, depth, bars);
  }
  for (auto mask : choices) assert(mask == 15);
  std::puts("House ideas: all cells, answers, endings, 416 windows and phrase checks passed");
}
