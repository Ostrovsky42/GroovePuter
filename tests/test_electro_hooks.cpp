#include "arduino_compat.h"
#include "src/generation/migration/machine_development.h"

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

constexpr uint16_t low = 0x5449;  // Base riff, with the tonic on beat four.
constexpr StepMask clockMask = stepBit(0) | stepBit(8);

SynthPattern draw(Request r, uint16_t blocked = low) {
  SynthPattern bass{}, lead{};
  GenreIdiom::IdeaPlan plan{};
  assert(GenreIdiom::apply(r, bass, lead, &plan));
  machine_development::writeHook(r, plan, clockMask, blocked, lead);
  return lead;
}

void calls(int recipe, bool material) {
  Request r{};
  r.generativeMode = 3;
  r.recipe = recipe;
  r.phraseBars = 4;
  std::set<uint16_t> rhythms[2];
  std::set<unsigned> motifs[2];
  for (unsigned press = 0; press < 16; ++press) {
    r.press = press;
    r.deckSeed = material ? press : 0;
    r.barOrdinal = material ? 0 : GenreIdiom::kNoBarOrdinal;
    r.realizationDepth = 1;
    const auto p2 = draw(r);
    r.realizationDepth = 2;
    const auto p3 = draw(r, (low & ~(1u << 12)) | (1u << (recipe ? 13 : 11)));
    const auto a = cells::onsetMask(p2), b = cells::onsetMask(p3);
    assert(__builtin_popcount(a & b) == 2);
    assert(__builtin_popcount(a ^ b) == 4);
    for (int i = 0; i < 16; ++i)
      if ((a & b) >> i & 1u) assert(p2.steps[i].note == p3.steps[i].note);
    for (int depth : {1, 2}) {
      r.realizationDepth = depth;
      r.barOrdinal = material ? 0 : GenreIdiom::kNoBarOrdinal;
      const auto intro = draw(r);
      const auto bits = cells::onsetMask(intro);
      rhythms[depth - 1].insert(bits);
      assert(__builtin_popcount(bits) == 4 && !(bits & low));
      const int start = __builtin_ctz(bits);
      const int jump = __builtin_ctz(bits & (bits - 1));
      assert(bits & 0x180);
      const int land = __builtin_ctz(bits & 0x180);
      motifs[depth - 1].insert(bits | (uint32_t(intro.steps[start].note) << 16) |
                                (uint32_t(intro.steps[jump].note) << 24));
      assert((intro.steps[jump].note - intro.steps[start].note) * (recipe ? -1 : 1) >= 5);
      assert((intro.steps[jump].note - intro.steps[land].note) * (recipe ? -1 : 1) > 0);
      const auto again = draw(r);
      assert(!std::memcmp(&intro, &again, sizeof intro));
      r.liveliness = 2;
      const auto lively = draw(r);
      assert(__builtin_popcount(cells::onsetMask(lively)) == 5);
      r.liveliness = 1;
      r.barOrdinal = 3;
      const auto close = draw(r);
      assert(cells::onsetMask(close) != bits);
      assert(cells::onsetMask(close) & 0xf800u);
    }
  }
  assert(rhythms[0].size() == 8 && rhythms[1].size() == 8);
  assert(motifs[0].size() >= 14 && motifs[1].size() >= 14);
}

void guards() {
  Request r{};
  r.generativeMode = 3;
  r.phraseBars = 4;
  r.barOrdinal = 0;
  GenreIdiom::IdeaPlan plan{};
  SynthPattern input{};
  input.steps[2].note = 67;
  for (int reason = 0; reason < 6; ++reason) {
    auto off = r;
    if (reason == 0) off.generativeMode = 4;
    if (reason == 1) off.recipe = 25;
    if (reason == 2) off.realizationDepth = 0;
    if (reason == 3) off.liveliness = 0;
    if (reason == 4) off.barFunction = BarFunction::Break;
    auto result = reason == 5 ? SynthPattern{} : input;
    const auto before = result;
    machine_development::writeHook(off, plan, clockMask, low, result);
    assert(!std::memcmp(&before, &result, sizeof before));
  }
  auto reserved = input;
  machine_development::writeHook(r, plan, clockMask, 0xffff, reserved);
  assert(!std::memcmp(&input, &reserved, sizeof input));
  // Keep the whole call clear when only the last two hits remain free.
  r.barOrdinal = 2;
  plan.idea = GenreIdiom::Idea::ReducedMotif;
  machine_development::writeHook(r, plan, clockMask, 0x003fu, reserved);
  assert(!std::memcmp(&input, &reserved, sizeof input));
  for (int key = 0; key < 12; ++key) {
    r.rootPitchClass = key;
    for (int scale = 0; scale < kScaleTypeCount; ++scale) {
      r.scale = scale;
      for (unsigned press = 0; press < 16; ++press) {
        r.press = press;
        r.recipe = press & 1u ? 26 : 0;
        for (int ordinal = 0; ordinal < 4; ++ordinal) {
          r.barOrdinal = ordinal;
          SynthPattern lead{}, bass{};
          assert(GenreIdiom::apply(r, bass, lead, &plan));
          const auto before = lead;
          machine_development::writeHook(r, plan, clockMask, low, lead);
          for (int s = 0; s < 16; ++s) {
            const auto& step = lead.steps[s];
            if (ordinal == 3 && s >= 11)
              assert(!std::memcmp(&step, &before.steps[s], sizeof step));
            if (step.note < 0) continue;
            assert(!(plan.protectedLeadSilence[ordinal] & (1u << s)));
            if (ordinal == 3 && s >= 11) continue;  // Original cadence.
            assert(cells::scaleMask(r) & (1u << (step.note % 12)));
            if (step.slide) assert(s && !(clockMask & stepBit(s)) &&
                                   step.note == lead.steps[s - 1].note);
          }
        }
      }
    }
  }
}
}  // namespace

int main() {
  for (int recipe : {0, 26})
    for (bool material : {false, true}) calls(recipe, material);
  guards();
  std::puts("Electro hook, response, cadence, silence and scale checks passed");
}
