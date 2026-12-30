#pragma once
#ifndef GROOVEPUTER_MELODY_H_GESTURE_H
#define GROOVEPUTER_MELODY_H_GESTURE_H

#include <cstdint>

namespace MelodyHGesture {
enum class Action : uint8_t { None, Harmony, ShowHints, HideHints };

// Feed physical edges as well as timer ticks. A cancelled press remains
// disarmed until physical release, so a modifier cannot turn into a tap.
class Recognizer {
 public:
  static constexpr uint32_t kHoldMs = 350;
  Action update(bool down, bool eligible, bool cancel, uint32_t nowMs) {
    if (down && !down_) {
      down_ = true;
      armed_ = eligible && !cancel;
      held_ = false;
      started_ = nowMs;
      return Action::None;
    }
    if (!down && down_) {
      down_ = false;
      const bool wasHeld = held_;
      const bool tap = armed_ && eligible && !cancel && !held_ &&
                       uint32_t(nowMs - started_) < kHoldMs;
      armed_ = held_ = false;
      return wasHeld ? Action::HideHints : tap ? Action::Harmony : Action::None;
    }
    if (!down) return Action::None;
    if (!eligible || cancel) {
      armed_ = false;
      if (held_) { held_ = false; return Action::HideHints; }
      return Action::None;
    }
    if (armed_ && !held_ && uint32_t(nowMs - started_) >= kHoldMs) {
      held_ = true;
      return Action::ShowHints;
    }
    return Action::None;
  }
 private:
  uint32_t started_{};
  bool down_{}, armed_{}, held_{};
};
}

#endif  // GROOVEPUTER_MELODY_H_GESTURE_H
