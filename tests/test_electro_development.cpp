#include "arduino_compat.h"
#include "src/generation/migration/machine_development.h"

#include <cassert>
#include <cstdio>
#include <cstring>

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterRhythm;
using GenreIdiom::Request;
namespace cells = GenreIdiom::genre_lab::cells;

bool same(const SynthPattern& a, const SynthPattern& b) {
  return !std::memcmp(&a, &b, sizeof a);
}

void check(Request r, uint16_t blocked, const SynthPattern& input, StepMask clock,
           SynthPattern& output) {
  output = input;
  auto copy = input;
  bool changed = machine_development::apply(r, clock, blocked, output);
  assert(changed == !same(input, output));
  assert(changed == machine_development::apply(r, clock, blocked, copy));
  assert(same(copy, output));
  assert(cells::onsetMask(input) == cells::onsetMask(output));
  for (int s = 0; s < 16; ++s) {
    const auto& a = input.steps[s];
    const auto& b = output.steps[s];
    if (!s || ((blocked | r.keptKickMask) & (1u << s)) || a.accent || a.ghost)
      assert(!std::memcmp(&a, &b, sizeof a));
    if (b.note != a.note) {
      assert(s && !(clock & stepBit(s)));
      assert(a.note < 0 && b.slide && b.note == input.steps[s-1].note);
    }
  }
}
// The looping bass and a phrase's opening both need a response that can
// be heard before bar two. Echo the opening octave across the snare on four.
void octaveAnswer(int recipe) {
  Request r{};
  r.generativeMode = 3;
  r.recipe = recipe;
  r.keptKickMask = 0x0441;  // Kick at 0, 6 and 10.
  const uint16_t lead = 0x4454;
  const auto clock = stepBit(0) | stepBit(8);
  SynthPattern riff{};
  for (const auto& n : GenreIdiom::k_electro_machine_P2_bass) {
    riff.steps[n.step].note = 36 + n.semi;
    riff.steps[n.step].velocity = n.velocity;
  }
  riff.steps[12].timing = -2;
  const auto attacks = cells::onsetMask(riff);
  for (int bars : {1, 4}) {
    r.phraseBars = bars;
    r.barOrdinal = bars == 1 ? GenreIdiom::kNoBarOrdinal : 0;
    for (int press = 0; press < 8; ++press) {
      r.press = press;
      r.realizationDepth = 1;
      auto p2 = riff;
      machine_development::apply(r, clock, lead, p2);
      assert(cells::onsetMask(p2) == attacks);
      assert(p2.steps[12].note == 36);
      r.realizationDepth = 2;
      auto p3 = riff;
      assert(machine_development::apply(r, clock, lead, p3));
      assert(p3.steps[12].note < 0);
      const int to = p3.steps[11].note >= 0 ? 11 : 13;
      auto expected = riff;
      expected.steps[to] = riff.steps[12];
      expected.steps[to].note = 48;
      expected.steps[12] = SynthStep{};
      assert(same(p3, expected));  // No new attacks, no change to timing or velocity.
      // A new opening must leave both destinations available to the
      // following TAKE, even when the previous reply used the other side.
      GenreIdiom::IdeaPlan plan{};
      SynthPattern hook{};
      hook.steps[2].note = 67;
      machine_development::writeHook(r, plan, clock, cells::onsetMask(p3), hook);
      assert(cells::onsetMask(hook));
      for (int i : {11, 12, 13}) assert(hook.steps[i].note == -1);
      // Only the existing material at step zero is playable. Do not erase it.
      SynthPattern reserved{};
      reserved.steps[0].note = 63;
      auto kept = reserved;
      machine_development::writeHook(r, plan, clock, 0xfffe, kept);
      assert(same(kept, reserved));
      if (bars == 4) {
        r.barOrdinal = 2;
        auto reprise = riff;
        machine_development::apply(r, clock, lead, reprise);
        assert(same(reprise, p3));
        r.barOrdinal = 0;
      }
      auto guarded = riff;
      machine_development::apply(r, clock, lead | (1u << to), guarded);
      assert(guarded.steps[to].note < 0);
      assert(guarded.steps[to == 11 ? 13 : 11].note == 48);
      auto boundary = riff;
      machine_development::apply(r, clock | stepBit(12), lead, boundary);
      assert(boundary.steps[12].note == 36);
      assert(!(cells::onsetMask(boundary) & ((1u << 11) | (1u << 13))));
    }
  }
}

void cycles(Request r, SynthPattern input) {
  r.realizationDepth = 2;
  input.steps[3].note = 54;
  input.steps[3].timing = 2;
  input.steps[6].accent = true;  // Isolate one movable source.
  input.steps[3].velocity = 81;
  const auto dense = input;
  input.steps[10] = SynthStep{};
  const auto original = cells::onsetMask(input);
  for (int bars : {1, 2, 4, 8}) {
    r.phraseBars = bars;
    unsigned shifted = 0, repeated = 0, varied = 0;
    for (unsigned pass = 0; pass < 16; ++pass) {
      r.press = pass;
      uint16_t firstReply = 0;
      for (int bar = 0; bar < bars; ++bar) {
        r.barOrdinal = bars == 1 ? GenreIdiom::kNoBarOrdinal : bar;
        auto out = input;
        machine_development::apply(r, stepBit(0), 0, out);
        const auto now = cells::onsetMask(out);
        if (bars > 1 && !(bar & 1)) assert(now == original);
        if (now != original) {
          ++shifted;
          assert((original & ~now) == (1u << 3));
          const int to = __builtin_ctz(now & ~original);
          assert(to == 2 || to == 4);
          assert(!std::memcmp(&out.steps[to], &input.steps[3], sizeof(SynthStep)));
          assert(__builtin_popcount(now) == __builtin_popcount(original));
        }
        if (bar == 1) firstReply = now;
        if (bars >= 4 && bar == bars-1) {
          repeated += firstReply == now;
          varied += firstReply != now;
        }
        if (bars == 8 && bar == 3) assert(now == firstReply);
        auto p2 = input;
        auto old = r;
        old.realizationDepth = 1;
        machine_development::apply(old, stepBit(0), 0, p2);
        assert(cells::onsetMask(p2) == original);
      }
    }
    assert(shifted && (bars < 4 || (repeated && varied)));
  }
  // A dense response may leave a rest, but never erase an accent, a
  // tied onset or an FX event. The same decision recurs in the second half.
  const auto full = cells::onsetMask(dense);
  assert(__builtin_popcount(full) == 6);
  r.phraseBars = 8;
  unsigned rests = 0;
  for (unsigned pass = 0; pass < 16; ++pass) {
    r.press = pass;
    r.barOrdinal = 1;
    auto out = dense;
    machine_development::apply(r, stepBit(0), 0, out);
    if (__builtin_popcount(cells::onsetMask(out)) != 6) {
      ++rests;
      assert(cells::onsetMask(out) == (full & ~(1u << 3)));
      r.barOrdinal = 5;
      auto repeat = dense;
      machine_development::apply(r, stepBit(0), 0, repeat);
      assert(same(out, repeat));
      auto blocked = dense;
      machine_development::apply(r, stepBit(0), 1u << 3, blocked);
      assert(cells::onsetMask(blocked) == full);
    }
  }
  assert(rests > 0 && rests < 8);
  r.phraseBars = 2;
  r.barOrdinal = 1;
  for (int reason = 0; reason < 7; ++reason) {
    auto guarded = input;
    if (reason == 0) guarded.steps[3].accent = true;
    if (reason == 1) guarded.steps[3].ghost = true;
    if (reason == 2) guarded.steps[4].slide = true;
    if (reason == 3) guarded.steps[3].slide = true;
    auto req = r;
    if (reason == 4) req.keptKickMask |= 1u << 3;
    auto initial = cells::onsetMask(guarded);
    machine_development::apply(req, reason == 5 ? stepBit(3) : 0,
                               reason == 6 ? 0x0014 : 0, guarded);
    assert(cells::onsetMask(guarded) == initial);
  }
}
}  // namespace

int main() {
  Request r{};
  r.generativeMode = 3;
  r.realizationDepth = 1;
  r.phraseBars = 4;
  r.keptKickMask = 0x4481;
  SynthPattern p{}, result{};
  check(r, 0, p, 0, result);
  assert(same(p, result));
  // Constant sentinel pitch makes any transposition a test failure.
  for (unsigned i = 0; i < 16; ++i)
    if (0x5449 & (1u << i)) p.steps[i].note = 42;
  for (int reason = 0; reason < 7; ++reason) {
    auto off = r;
    if (reason == 0) off.hasKeptBass = true;
    if (reason == 1) off.barFunction = BarFunction::Break;
    if (reason == 2) off.generativeMode = 2;
    if (reason == 3) off.recipe = 27;
    if (reason == 4) off.realizationDepth = 0;
    if (reason == 5) off.liveliness = 0;
    check(off, reason == 6 ? 0xffff : 0, p, 0, result);
    assert(same(p, result));
  }
  // A pitched interior response may move a single step, never across a chord.
  r.realizationDepth = 2;
  r.barOrdinal = 1;
  auto shifted = p;
  shifted.steps[3].note = 54;
  auto anchored = shifted;
  machine_development::apply(r, stepBit(0), 0, shifted);
  assert(shifted.steps[3].note < 0);
  assert(shifted.steps[2].note == 54 || shifted.steps[4].note == 54);
  machine_development::apply(r, stepBit(3) | stepBit(4), 0, anchored);
  assert(anchored.steps[3].note == 54);
  for (int recipe : {0, 26}) {
    r.recipe = recipe;
    cycles(r, p);
    octaveAnswer(recipe);
    int contrast = 0, gates = 0, answers = 0;
    for (unsigned press = 0; press < 32; ++press) {
      r.press = press;
      SynthPattern bars[4][2]{};
      for (int bar = 0; bar < 4; ++bar) {
        r.barOrdinal = bar;
        for (int depth = 0; depth < 2; ++depth) {
          r.realizationDepth = depth + 1;
          auto& out = bars[bar][depth];
          check(r, 0x0002, p, stepBit(0) | stepBit(8), out);
          for (int i = 0; i < 16; ++i) gates += out.steps[i].note != p.steps[i].note;
          check(r, 0, p, 0xffff, result);
        }
        contrast += !same(bars[bar][0], bars[bar][1]);
      }
      for (int d = 0; d < 2; ++d) {
        assert(same(bars[0][d], bars[2][d]));
        answers += !same(bars[1][d], bars[3][d]);
      }
    }
    std::printf("recipe %d contrast %d/128, gates %d, answers %d/64\n",
                recipe, contrast, gates, answers);
    assert(contrast >= 96 && gates && answers);
  }
}
