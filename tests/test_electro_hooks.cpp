#include "arduino_compat.h"
#include "src/generation/migration/machine_development.h"
#include "hook_checks.h"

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

// The first M2 cell in C minor shares the call across levels, then turns
// back from the leap and returns to the opening pitch.
bool firstLeapCell(const SynthPattern& intro, int recipe, int depth) {
  const bool funk = recipe == 26;
  const int start = funk ? 1 : 2;
  const int land = depth == 1 ? 7 : 8;
  const int reply = depth == 1 ? 9 : 15;
  // The old cell crossed the internal octave at 72. Voice the entire
  // call down an octave, retaining its attack, leap and resolution.
  const int landingNote = depth == 1 ? (funk ? 55 : 60) : 58;
  const uint16_t attacks = (1u << start) | (1u << 5) | (1u << land) | (1u << reply);
  const auto& s = intro.steps;
  return cells::onsetMask(intro) == attacks &&
         s[start].note == (funk ? 60 : 55) && s[5].note == (funk ? 51 : 63) &&
         s[land].note == landingNote && s[reply].note == s[start].note &&
         s[start].velocity == 88 && s[5].velocity == 100 &&
         s[land].velocity == 82 && s[reply].velocity == 74;
}

bool clearOpening(const SynthPattern& intro, uint16_t bass) {
  if (!cells::onsetMask(intro)) return false;
  for (int i = 0; i < SynthPattern::kSteps; ++i)
    if ((bass & (1u << i)) && hook_test::soundingPitch(intro, i) >= 0) return false;
  return true;
}

uint16_t shiftedBass(int recipe) {
  return (low & ~(1u << 12)) | (1u << (recipe ? 13 : 11));
}

void checkFirstLeap(Request r) {
  for (int depth : {1, 2}) {
    r.realizationDepth = depth;
    const auto intro = draw(r);
    assert(firstLeapCell(intro, r.recipe, depth));
    if (depth == 2) assert(firstLeapCell(draw(r, shiftedBass(r.recipe)), r.recipe, depth));
    auto retrigger = intro;
    retrigger.steps[5].note = intro.steps[r.recipe ? 1 : 2].note;
    assert(!firstLeapCell(retrigger, r.recipe, depth));
    assert(clearOpening(retrigger, low));
    auto lively = r;
    lively.liveliness = 2;
    assert(__builtin_popcount(cells::onsetMask(draw(lively))) == 5);
    auto ending = r;
    ending.barOrdinal = 3;
    assert(cells::onsetMask(draw(ending)) != cells::onsetMask(intro));
  }
}

struct Coverage {
  std::set<uint16_t> rhythms;
  // M2 counted the attack mask and first two absolute pitches together.
  std::set<uint32_t> configurations;

  void add(const SynthPattern& intro) {
    const auto bits = cells::onsetMask(intro);
    rhythms.insert(bits);
    if (__builtin_popcount(bits) < 2) return;
    const int start = __builtin_ctz(bits), next = __builtin_ctz(bits & (bits - 1));
    configurations.insert(bits | (uint32_t(intro.steps[start].note) << 16) |
                                 (uint32_t(intro.steps[next].note) << 24));
  }

  bool enoughRhythms() const { return rhythms.size() >= 8; }
};

void checkCoverageBoundary(int depth) {
  const int reply = depth == 1 ? 9 : 15;
  Coverage varied, repeated;
  SynthPattern cell{};
  for (int start : {2, 1}) for (int jump : {5, 4}) for (int land : {7, 8}) {
    cell = SynthPattern{};
    cell.steps[start].note = 65;
    cell.steps[jump].note = 74;
    cell.steps[land].note = depth == 1 ? 70 : 68;
    cell.steps[reply].note = 65;
    assert(clearOpening(cell, low));
    assert(!varied.enoughRhythms());
    varied.add(cell);
  }
  assert(varied.rhythms.size() == 8 && varied.enoughRhythms());
  // The audit's ninth rhythm moves just the reply, leaving the bass clear.
  const int moved = depth == 1 ? 11 : 13;
  cell.steps[moved] = cell.steps[reply];
  cell.steps[reply] = SynthStep{};
  assert(clearOpening(cell, low));
  varied.add(cell);
  assert(varied.rhythms.size() == 9 && varied.enoughRhythms());
  // Different notes can pass the old configuration count on a single rhythm.
  for (int start : {60, 62, 63, 65}) for (int jump : {70, 72, 74, 75}) {
    cell.steps[1].note = start;
    cell.steps[4].note = jump;
    repeated.add(cell);
  }
  assert(repeated.configurations.size() == 16 && !repeated.enoughRhythms());
  cell.steps[12] = cell.steps[moved];
  assert(!clearOpening(cell, low));
  assert(!clearOpening(SynthPattern{}, low));
  SynthPattern held{};
  held.steps[15].note = 65;
  assert(clearOpening(held, low));
  held.steps[0].note = -2;
  assert(!clearOpening(held, low));
  held.steps[15] = SynthStep{};
  held.steps[13].note = 65;
  assert(clearOpening(held, low));  // a rest before the TIE breaks the chain
}

void calls(int recipe, bool material) {
  Request r{};
  r.generativeMode = 3;
  r.recipe = recipe;
  r.phraseBars = 4;
  r.barOrdinal = material ? 0 : GenreIdiom::kNoBarOrdinal;
  Coverage levels[2];
  bool foundFirstLeap = false;
  for (unsigned press = 0; press < 16; ++press) {
    r.press = press;
    r.deckSeed = material ? press : 0;
    // Both levels must offer the M2 cell on the same press, in any order of the deck.
    bool pairedLeap = true;
    for (int depth : {1, 2}) {
      r.realizationDepth = depth;
      const auto intro = draw(r);
      assert(clearOpening(intro, low));
      pairedLeap &= firstLeapCell(intro, recipe, depth);
      if (depth == 2) {
        const auto bass = shiftedBass(recipe);
        assert(clearOpening(draw(r, bass), bass));
      }
      levels[depth - 1].add(intro);
      const auto again = draw(r);
      assert(!std::memcmp(&intro, &again, sizeof intro));
      auto lively = r;
      lively.liveliness = 2;
      assert(clearOpening(draw(lively), low));
      auto ending = r;
      ending.barOrdinal = 3;
      const auto close = draw(ending);
      assert(cells::onsetMask(close) & 0xf800u);
    }
    if (pairedLeap && !foundFirstLeap) {
      checkFirstLeap(r);
      foundFirstLeap = true;
    }
  }
  assert(foundFirstLeap);
  for (const auto& coverage : levels) {
    assert(coverage.enoughRhythms());
    assert(coverage.configurations.size() >= 14);
  }
}

// Compare intervals rather than absolute pitches here. The same call may
// move down as a unit to keep its high point on both outputs.
void openings(int recipe, bool material) {
  static constexpr int original[2][4][4] = {
      {{7,15,12,10}, {3,12,7,5}, {7,14,10,12}, {0,10,7,5}},
      {{12,3,7,10}, {15,7,12,10}, {10,3,7,5}, {17,10,15,12}},
  };
  Request r{};
  r.generativeMode = 3;
  r.recipe = recipe;
  r.phraseBars = 4;
  r.barOrdinal = material ? 0 : GenreIdiom::kNoBarOrdinal;
  unsigned seen[2] = {};
  bool common = false, pivot = false;
  bool repeated[2] = {}, space[2] = {};
  for (unsigned press = 0; press < 128; ++press) {
    r.press = press;
    int pos[2][4], note[2][4];
    for (int d = 0; d < 2; ++d) {
      r.realizationDepth = d + 1;
      const auto call = draw(r);
      auto bits = cells::onsetMask(call);
      assert(__builtin_popcount(bits) == 4);
      for (int i = 0; i < 4; ++i) {
        pos[d][i] = __builtin_ctz(bits);
        note[d][i] = call.steps[pos[d][i]].note;
        if (!material) assert(note[d][i] >= 48 && note[d][i] <= 71);
        bits &= bits - 1;
      }
      const auto* n = note[d];
      const auto* t = pos[d];
      if (n[0] == n[1] && t[1] == t[0]+1 && std::abs(n[2]-n[1]) >= 5) {
        assert(!call.steps[t[1]].slide && call.steps[t[1]].velocity);
        repeated[d] = true;
      }
      if (t[1]-t[0] >= 5 && n[0] != n[1]) {
        for (int j = t[0]+2; j < t[1]; ++j) assert(hook_test::soundingPitch(call, j) < 0);
        space[d] = true;
      }
      for (int i = 0; i < 4; ++i) {
        const auto& c = original[recipe == 26][i];
        if (n[0] == n[3] && n[1]-n[0] == c[1]-c[0] && n[2]-n[0] == c[2+d]-c[0] &&
            (n[0] - c[0]) % 12 == 0) seen[d] |= 1u << i;
      }
    }
    const auto shared = [&](int i) {
      return pos[0][i] == pos[1][i] && note[0][i] == note[1][i];
    };
    common |= shared(0) && shared(1);
    pivot |= note[0][0] != note[1][0] && shared(1);
  }
  assert(common && pivot);
  for (int d = 0; d < 2; ++d) {
    assert(seen[d] == 15);
    assert(repeated[d] && space[d]);
  }
}

// Draft rerolls compare templates with profile draws. Their selected B
// can block an octave in the next bass line. Keep the old template in that
// comparison, even on presses that vary the fresh opening.
void draftTemplate(int recipe) {
  Request r{};
  r.generativeMode = 3;
  r.recipe = recipe;
  r.phraseBars = 4;
  r.barOrdinal = 0;
  r.draftReroll = true;
  r.press = 3;
  const int start = recipe == 26 ? 2 : 1;
  for (int depth : {1, 2}) {
    r.realizationDepth = depth;
    GenreIdiom::IdeaPlan plan{};
    SynthPattern draft{};
    draft.steps[2].note = 67;
    machine_development::writeHook(r, plan, clockMask, low, draft);
    assert(draft.steps[start].note == (recipe == 26 ? 77 : 60));
    assert(draft.steps[4].note == 70);
    assert(draft.steps[depth == 1 ? 7 : 8].note ==
           (recipe == 26 ? (depth == 1 ? 75 : 72) : (depth == 1 ? 67 : 65)));
    assert(draft.steps[depth == 1 ? 9 : 15].note == draft.steps[start].note);
  }
}

// A four-bar phrase has to move together. Dropping the peak on the call
// but leaving its answer upstairs can create a two-octave jump.
void transitions(int recipe) {
  Request r{};
  r.generativeMode = 3;
  r.recipe = recipe;
  r.phraseBars = 4;
  for (int depth : {1, 2}) {
    r.realizationDepth = depth;
    for (int root = 0; root < 12; ++root) {
      r.rootPitchClass = root;
      for (auto scale : {kScaleMinor, kScaleMajor, kScaleDorian}) {
        r.scale = scale;
        for (unsigned press = 0; press < 128; ++press) {
          r.press = r.deckSeed = press;
          r.salt = 1108u * press;  // Phrase identity and generation attempt advance together.
          int end = -1;
          for (int i = 0; i < 4; ++i) {
            r.barOrdinal = i;
            const auto line = draw(r, depth == 1 ? low : shiftedBass(recipe));
            const auto bits = cells::onsetMask(line);
            if (bits && end >= 0)
              assert(std::abs(line.steps[__builtin_ctz(bits)].note - end) <= 12);
            if (i == 3) {
              int previous = -1;
              for (int step = 0; step < 16; ++step) {
                if (!(bits & (1u << step))) continue;
                const int pitch = line.steps[step].note;
                if (previous >= 0) assert(std::abs(pitch - previous) <= 12);
                previous = pitch;
              }
            }
            end = bits ? line.steps[31 - __builtin_clz(bits)].note : -1;
          }
        }
      }
    }
  }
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
            if (plan.protectedLeadSilence[ordinal] & (1u << s))
              assert(hook_test::soundingPitch(lead, s) < 0);
            if (step.note < 0) continue;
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
  for (int depth : {1, 2}) checkCoverageBoundary(depth);
  for (int recipe : {0, 26})
    for (bool material : {false, true}) calls(recipe, material);
  for (int recipe : {0, 26}) {
    for (bool material : {false, true}) openings(recipe, material);
    draftTemplate(recipe);
    transitions(recipe);
  }
  guards();
  std::puts("Electro hook, response, cadence, silence and scale checks passed");
}
