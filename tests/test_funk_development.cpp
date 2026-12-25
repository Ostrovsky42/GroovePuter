#include "arduino_compat.h"
#include "src/generation/migration/pocket_development.h"
#include "src/generation/migration/response_variation.h"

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

bool same(const SynthPattern& x, const SynthPattern& y) {
  return std::memcmp(&x, &y, sizeof x) == 0;
}

void guards() {
  Request r{};
  r.generativeMode = 12;
  r.realizationDepth = 2;
  SynthPattern source{};
  assert(!pocket_development::apply(r, 0, 0, source));
  GenreIdiom::detail::place(source, 0, 36, 2, 108, true);
  GenreIdiom::detail::place(source, 6, 43, 1, 87, false);
  for (int reason = 0; reason < 7; ++reason) {
    auto off = r;
    if (reason == 0) off.realizationDepth = 0;
    if (reason == 1) off.hasKeptBass = true;
    if (reason == 2) off.barFunction = BarFunction::Break;
    if (reason == 3) off.generativeMode = 14;
    if (reason == 4) off.recipe = 34;
    if (reason == 5) off.liveliness = 0;
    auto p = source;
    assert(!pocket_development::apply(off, 0, reason == 6 ? 0xffff : 0, p));
    assert(same(source, p));
  }
  // Same-pitch ties may release early before a kick. Never detach a slide.
  auto p = source;
  r.keptKickMask = 1u << 2;
  r.realizationDepth = 1;
  assert(pocket_development::apply(r, stepBit(0), 0xfffd, p));
  assert(p.steps[1].note == -1 && cells::onsetMask(p) == cells::onsetMask(source));
  p = source;
  p.steps[1].note = 40;
  assert(!pocket_development::apply(r, stepBit(0), 0xfffd, p));
  // A lone pitch in the first chord must not be echoed into the next.
  p = SynthPattern{};
  p.steps[0].note = 36;
  r.realizationDepth = 2;
  for (unsigned i = 0; i < 16; ++i) {
    r.press = i;
    assert(!pocket_development::apply(r, stepBit(1), 0, p));
  }
}

void matrix(int recipe) {
  Request r{};
  r.generativeMode = 12;
  r.recipe = recipe;
  r.phraseBars = 4;
  unsigned changes[2]{}, mutes = 0, moves = 0, contrast = 0;
  std::set<uint16_t> shapes[2];
  for (unsigned i = 0; i < 32; ++i) {
    r.press = i;
    r.salt = i * 977;
    for (int bar = 0; bar < 4; ++bar) {
      r.barOrdinal = bar;
      SynthPattern outputs[2]{};
      for (int d = 0; d < 2; ++d) {
        r.realizationDepth = d + 1;
        SynthPattern a{}, b{};
        DrumPatternSet drums{};
        GenreIdiom::IdeaPlan plan{};
        assert(GenreIdiom::apply(r, a, b, &plan, &drums));
        const auto clock = StepMask(stepBit(0) | stepBit(5) | stepBit(11));
        response_variation::apply(r, clock, plan.protectedLeadSilence[bar], cells::onsetMask(a), b);
        r.keptKickMask = recipe ? cells::kickMaskOf(drums) : (i % 3 ? 0x0405 : 0x0481);
        const auto blocked = uint16_t(plan.protectedBassSilence[bar] |
                                      cells::onsetMask(b) | r.keptKickMask);
        const auto before = a;
        const bool changed = pocket_development::apply(r, clock, blocked, a);
        auto repeat = before;
        assert(pocket_development::apply(r, clock, blocked, repeat) == changed);
        assert(changed == !same(a, before) && same(a, repeat));
        outputs[d] = a;
        changes[d] += changed;
        const uint16_t old = cells::onsetMask(before), now = cells::onsetMask(a);
        shapes[d].insert(now);
        assert(!old || (now & (old & -old)));
        assert(!((now & ~old) & 0x1111));
        moves += now != old;
        for (int s = 0; s < 16; ++s) {
          const auto& x = before.steps[s];
          const auto& y = a.steps[s];
          if ((blocked & (1u << s)) || x.accent || !s)
            assert(!std::memcmp(&x, &y, sizeof x));
          if (x.note >= 0 && y.note >= 0 && y.velocity < x.velocity) ++mutes;
          if (y.note < 0 || y.note == x.note) continue;
          int first = s, last = s;
          while (first > 0 && !(clock & stepBit(first))) --first;
          while (last < 15 && !(clock & stepBit(last+1))) ++last;
          bool matched = false;
          for (int j = first; j <= last; ++j) matched |= before.steps[j].note == y.note;
          assert(matched && !y.slide);
        }
      }
      contrast += !same(outputs[0], outputs[1]);
    }
  }
  std::printf("recipe %d: changed %u/%u, P2 vs P3 %u/128, muted %u, rhythmic %u, grids %zu/%zu\n",
              recipe, changes[0], changes[1], contrast, mutes, moves, shapes[0].size(), shapes[1].size());
  assert(changes[0] && changes[1] && moves && mutes && contrast >= 64);
}
} // namespace

int main() {
  guards();
  Request r{};
  r.generativeMode = 12;
  r.realizationDepth = 2;
  r.barOrdinal = 1;
  r.keptKickMask = 0x4041;
  SynthPattern p{};
  for (int s : {0, 5, 6, 14}) { p.steps[s].note = 36; p.steps[s].velocity = 80; }
  auto cut = p;
  assert(pocket_development::apply(r, stepBit(0), 0, cut));
  assert(cells::onsetMask(cut) == 0x4041);
  cut = p;
  pocket_development::apply(r, stepBit(5), 0, cut);
  assert(cut.steps[5].note == 36);
  matrix(0);
  matrix(35);
}
