#pragma once

#include <cstdint>

#include "src/performance/performance_macro_engine.h"

namespace GroovePuterPerformance {

// Session-only snapshots and hold overrides. The caller owns the baseline and
// publishes effective() to the engine while a punch is held. Always pass the
// unchanged baseline, including when more than one key is held or released.
class LiveControlMacros {
 public:
  using State = Macros::State;

  static constexpr unsigned kPresetCount = 4;
  static constexpr uint8_t kBuildPunch = 1u << 0;    // accent weak onsets
  static constexpr uint8_t kEnergyPunch = 1u << 1;   // lift velocity/ghost probability
  static constexpr uint8_t kSpacePunch = 1u << 2;    // shorten gates/create rests
  static constexpr uint8_t kMutationPunch = 1u << 3; // vary eligible scale notes
  static constexpr int8_t kBuildFloor = 60;
  static constexpr int8_t kEnergyFloor = 55;
  static constexpr int8_t kSpaceFloor = 50;
  static constexpr int8_t kMutationFloor = 40;

  // Each punch raises its own macro to at least the floor. A positive manual
  // setting already above that floor is respected. No press ordering or
  // release history is required, and unrelated controls keep their values.
  State effective(State baseline, uint8_t heldPunchMask) const {
    if (!baseline.valid()) return baseline;
    if ((heldPunchMask & kBuildPunch) && baseline.tension < kBuildFloor)
      baseline.tension = kBuildFloor;
    if ((heldPunchMask & kEnergyPunch) && baseline.energy < kEnergyFloor)
      baseline.energy = kEnergyFloor;
    if ((heldPunchMask & kSpacePunch) && baseline.space < kSpaceFloor)
      baseline.space = kSpaceFloor;
    if ((heldPunchMask & kMutationPunch) && baseline.mutation < kMutationFloor)
      baseline.mutation = kMutationFloor;
    return baseline;
  }

  // Save the underlying (non-punched) state. Neutral is a valid preset;
  // assignment is tracked separately so an empty slot cannot recall it.
  bool savePreset(unsigned slot, State state) {
    if (slot >= kPresetCount || !state.valid()) return false;
    presets_[slot] = state;
    assignedMask_ |= static_cast<uint8_t>(1u << slot);
    return true;
  }

  bool recallPreset(unsigned slot, State& out) const {
    if (!hasPreset(slot)) return false;
    out = presets_[slot];
    return true;
  }

  bool hasPreset(unsigned slot) const {
    return slot < kPresetCount && (assignedMask_ & (1u << slot)) != 0;
  }

 private:
  State presets_[kPresetCount]{};
  uint8_t assignedMask_{0};
};

static_assert(sizeof(LiveControlMacros) <= 20,
              "Live Control macro snapshots must stay small");

}  // namespace GroovePuterPerformance
