#pragma once
#include <cstdint>

namespace GroovePuterPerformance {

// One multi-voice lane. A mute/unmute cycle restores a legacy partial mute.
// Each temporary overlay keeps its own memory, independent of the project.
struct GroupMute {
  uint16_t saved{};
  uint16_t toggle(uint16_t active, uint16_t mask) {
    if (!(mask & (mask - 1))) return active ^ mask;
    if (active & mask) {
      saved = active & mask;
      return active & ~mask;
    }
    const uint16_t restored = active | (saved ? saved : mask);
    saved = 0;
    return restored;
  }
};

// All masks use physical engine track IDs: SYN A/B, eight drums, DX.
// Slots and the live mix are RAM-only. A solo is the union of held tracks.
class LiveControlMix {
 public:
  static constexpr uint16_t kAll = 0x07FFu;
  static constexpr unsigned kGroupCount = 4;

  void open(uint16_t active) { base_ = active & kAll; solo_ = 0; mute_ = {}; }
  void toggle(uint16_t mask) { base_ = mute_.toggle(base_, mask & kAll); }
  void setSolo(uint16_t mask) { solo_ = mask & kAll; }
  uint16_t base() const { return base_; }
  uint16_t solo() const { return solo_; }
  uint16_t effective() const { return solo_ ? solo_ : base_; }
  bool save(unsigned slot) {
    if (slot >= kGroupCount) return false;
    groups_[slot] = base_;
    savedMutes_[slot] = mute_;
    assigned_ |= static_cast<uint8_t>(1u << slot);
    return true;
  }
  bool has(unsigned slot) const {
    return slot < kGroupCount && (assigned_ & (1u << slot)) != 0;
  }
  bool recall(unsigned slot) {
    if (!has(slot)) return false;
    base_ = groups_[slot];
    mute_ = savedMutes_[slot];
    return true;
  }
 private:
  GroupMute mute_, savedMutes_[kGroupCount];
  uint16_t base_{kAll}, solo_{0};
  uint16_t groups_[kGroupCount]{};
  uint8_t assigned_{0};
};

} // namespace GroovePuterPerformance
