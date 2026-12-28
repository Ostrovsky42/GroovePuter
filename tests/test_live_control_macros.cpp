#include <cassert>
#include <cstdint>
#include <climits>

#include "src/performance/live_control_macros.h"

namespace {
using GroovePuterPerformance::LiveControlMacros;
using State = GroovePuterPerformance::Macros::State;
using GroovePuterPerformance::Macros::packState;

bool same(State a, State b) { return packState(a) == packState(b); }

void testPunchCombinationsAndPartialReleases() {
  const LiveControlMacros control{};
  const State base{-35, -25, 10, -90};
  const State before = base;

  // Exhaust all subsets, including simultaneous presses and partial release.
  for (uint8_t held = 0; held < 16; ++held) {
    const State expected{
        (held & 1u) ? LiveControlMacros::kBuildFloor : base.tension,
        (held & 2u) ? LiveControlMacros::kEnergyFloor : base.energy,
        (held & 4u) ? LiveControlMacros::kSpaceFloor : base.space,
        (held & 8u) ? LiveControlMacros::kMutationFloor : base.mutation};
    const State actual = control.effective(base, held);
    assert(actual.valid());
    assert(same(expected, actual));
    assert(same(actual, control.effective(base, held | 0xF0u)));
    assert(same(before, base));
  }

  // A release does not have to undo the keys in press order.
  const uint8_t build = LiveControlMacros::kBuildPunch;
  const uint8_t space = LiveControlMacros::kSpacePunch;
  assert(control.effective(base, build).tension == LiveControlMacros::kBuildFloor);
  assert(control.effective(base, build | space).space == LiveControlMacros::kSpaceFloor);
  const State afterBuildRelease = control.effective(base, space);
  assert(afterBuildRelease.tension == base.tension);
  assert(afterBuildRelease.space == LiveControlMacros::kSpaceFloor);
  assert(same(control.effective(base, 0), before));
}

void testPunchRespectsStrongerBaselineAndExtremes() {
  const LiveControlMacros control{};
  const State strong{90, 100, 100, 75};
  assert(same(control.effective(strong, 0x0Fu), strong));

  const State opposites{-100, -100, -100, -100};
  const State raised = control.effective(opposites, 0x0Fu);
  assert(raised.tension == LiveControlMacros::kBuildFloor);
  assert(raised.energy == LiveControlMacros::kEnergyFloor);
  assert(raised.space == LiveControlMacros::kSpaceFloor);
  assert(raised.mutation == LiveControlMacros::kMutationFloor);
  assert(raised.valid());
  assert(same(control.effective(opposites, 0), opposites));

  const State invalid{101, -30, 0, 90};
  assert(!invalid.valid());
  assert(same(control.effective(invalid, 0x0Fu), invalid));
}

void testPresetAssignmentRecallAndOverwrite() {
  LiveControlMacros control{};
  State result{100, -100, -85, 99};
  const State untouched = result;

  for (unsigned slot = 0; slot < LiveControlMacros::kPresetCount; ++slot) {
    assert(!control.hasPreset(slot));
    assert(!control.recallPreset(slot, result));
    assert(same(result, untouched));
  }

  const State presets[] = {{}, {10, -20, 30, -40},
                           {-100, 100, -100, 100}, {75, 65, 55, 45}};
  for (unsigned slot = 0; slot < LiveControlMacros::kPresetCount; ++slot) {
    assert(control.savePreset(slot, presets[slot]));
    assert(control.hasPreset(slot));
    assert(control.recallPreset(slot, result));
    assert(same(result, presets[slot]));
  }
  assert(!control.hasPreset(4));
  assert(!control.savePreset(4, {}));
  assert(!control.savePreset(UINT_MAX, {}));
  assert(!control.recallPreset(UINT_MAX, result));
  assert(same(result, presets[3]));

  // Invalid input is rejected without destroying the previous snapshot.
  const State invalid{0, 0, -101, 0};
  assert(!control.savePreset(1, invalid));
  assert(control.recallPreset(1, result));
  assert(same(result, presets[1]));

  const State newPreset{-55, 0, 100, 10};
  assert(control.savePreset(1, newPreset));
  for (unsigned slot = 0; slot < LiveControlMacros::kPresetCount; ++slot) {
    assert(control.recallPreset(slot, result));
    assert(same(result, slot == 1 ? newPreset : presets[slot]));
  }

  // New session starts empty, regardless of the previous instance.
  const LiveControlMacros newSession{};
  for (unsigned slot = 0; slot < LiveControlMacros::kPresetCount; ++slot)
    assert(!newSession.hasPreset(slot));
}

void testPresetBaselineWhileHeld() {
  LiveControlMacros control{};
  const State base{-30, 25, -10, 15};
  assert(control.savePreset(0, base));
  const State other{5, 90, 20, -10};
  assert(control.savePreset(1, other));

  State result{};
  assert(control.recallPreset(0, result));
  const auto hold = LiveControlMacros::kBuildPunch | LiveControlMacros::kMutationPunch;
  const State heard = control.effective(result, hold);
  assert(heard.tension > result.tension && heard.mutation > result.mutation);
  assert(control.recallPreset(0, result));
  assert(same(result, base));

  // The caller may recall a different baseline with a punch held.
  assert(control.recallPreset(1, result));
  assert(control.effective(result, hold).energy == other.energy);
  assert(same(control.effective(result, 0), other));
  assert(control.recallPreset(0, result));
  assert(same(result, base));
}
}  // namespace

int main() {
  testPunchCombinationsAndPartialReleases();
  testPunchRespectsStrongerBaselineAndExtremes();
  testPresetAssignmentRecallAndOverwrite();
  testPresetBaselineWhileHeld();
  return 0;
}
