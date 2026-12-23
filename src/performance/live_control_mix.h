#pragma once
#include <cstdint>

namespace GroovePuterPerformance {

// All masks use physical engine track IDs: SYN A/B, then eight drums.
// Slots and the live mix are RAM-only. A solo is the union of held tracks.
class LiveControlMix {
 public:
  static constexpr uint16_t kAll = 0x03FFu;
  static constexpr unsigned kGroupCount = 4;

  static constexpr uint16_t trackBit(char digit, bool sp12 = false) {
    if (digit < '0' || digit > '9') return 0;
    unsigned index = digit == '0' ? 9u : static_cast<unsigned>(digit - '1');
    if (sp12 && index >= 8u) index = 17u - index;
    return static_cast<uint16_t>(1u << index);
  }

  void open(uint16_t active) { base_ = active & kAll; solo_ = 0; }
  void toggle(uint16_t mask) { base_ ^= (mask & kAll); }
  void setSolo(uint16_t mask) { solo_ = mask & kAll; }
  uint16_t base() const { return base_; }
  uint16_t solo() const { return solo_; }
  uint16_t effective() const { return solo_ ? solo_ : base_; }
  bool save(unsigned slot) {
    if (slot >= kGroupCount) return false;
    groups_[slot] = base_;
    assigned_ |= static_cast<uint8_t>(1u << slot);
    return true;
  }
  bool has(unsigned slot) const {
    return slot < kGroupCount && (assigned_ & (1u << slot)) != 0;
  }
  bool recall(unsigned slot) {
    if (!has(slot)) return false;
    base_ = groups_[slot];
    return true;
  }
 private:
  uint16_t base_{kAll}, solo_{0};
  uint16_t groups_[kGroupCount]{};
  uint8_t assigned_{0};
};

} // namespace GroovePuterPerformance
