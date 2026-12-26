#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>

// One ADV framebuffer, with LCD-native (byte-swapped RGB565) palette entries.
// Five bits cover both the regular UI and the more colorful startup animation.
// Keep the high bit in its own plane so runs can be written using byte fills.
class CardputerIndexedFrame {
 public:
  static constexpr std::size_t kPixels = 240 * 135;
  static constexpr unsigned kColors = 32;

  void fill(uint16_t color) {
    std::fill_n(low_, sizeof(low_), uint8_t{0});
    std::fill_n(high_, sizeof(high_), uint8_t{0});
    std::fill_n(refs_, kColors, uint16_t{0});
    refs_[0] = kPixels;
    colors_[0] = color;
    last_ = 0;
  }

  uint16_t pixel(std::size_t pos) const { return colors_[index(pos)]; }

  void set(std::size_t pos, uint16_t color) {
    const auto prev = index(pos);
    if (colors_[prev] == color) return;
    --refs_[prev];
    const auto next = lookup(color);
    ++refs_[next];
    store(pos, next);
  }

  void span(std::size_t pos, std::size_t length, uint16_t color) {
    if (!length) return;
    const auto end = pos + length;
    // Release the entire run first. Partial redraws can reuse its colors
    // without changing any other live pixels.
    for (auto i = pos; i < end; ++i) --refs_[index(i)];
    const auto slot = lookup(color);
    refs_[slot] += length;
    while (pos < end && (pos & 7u)) store(pos++, slot);
    const auto groups = (end - pos) / 8;
    std::fill_n(low_ + pos/2, groups * 4, uint8_t((slot & 15u) * 17u));
    std::fill_n(high_ + pos/8, groups, uint8_t(slot & 16u ? 255 : 0));
    pos += groups * 8;
    while (pos < end) store(pos++, slot);
  }

 private:
  static int distance(uint16_t a, uint16_t b) {
    const uint16_t x = (a >> 8) | (a << 8), y = (b >> 8) | (b << 8);
    const int r = int(x >> 11) - int(y >> 11);
    const int g = int((x >> 5) & 63) - int((y >> 5) & 63);
    const int blue = int(x & 31) - int(y & 31);
    return 4*r*r + g*g + 4*blue*blue;
  }

  uint8_t lookup(uint16_t color) {
    if (colors_[last_] == color) return last_;
    unsigned freeSlot = kColors;
    for (unsigned i = 0; i < kColors; ++i) {
      if (!refs_[i]) {
        if (freeSlot == kColors) freeSlot = i;
      } else if (colors_[i] == color) {
        last_ = i;
        return last_;
      }
    }
    if (freeSlot < kColors) {
      colors_[freeSlot] = color;
      last_ = freeSlot;
      return last_;
    }
    // For arbitrary images with >32 simultaneous colors choose the nearest
    // existing RGB565 value. No live palette slot is ever overwritten.
    unsigned best = 0;
    int error = distance(colors_[0], color);
    for (unsigned i = 1; i < kColors; ++i) {
      const int d = distance(colors_[i], color);
      if (d < error) { best = i; error = d; }
    }
    return best;
  }

  uint8_t index(std::size_t pos) const {
    const unsigned nibble = (low_[pos/2] >> ((pos & 1u) * 4)) & 15u;
    return nibble | (((high_[pos/8] >> (pos & 7u)) & 1u) << 4);
  }
  void store(std::size_t pos, uint8_t slot) {
    uint8_t& pair = low_[pos/2];
    pair = pos & 1u ? (pair & 15u) | (slot << 4) : (pair & 240u) | (slot & 15u);
    uint8_t& plane = high_[pos/8];
    const uint8_t mask = 1u << (pos & 7u);
    plane = slot & 16u ? plane | mask : plane & ~mask;
  }
  uint8_t low_[kPixels/2], high_[kPixels/8];
  uint16_t colors_[kColors], refs_[kColors];
  uint8_t last_;
};
static_assert(sizeof(CardputerIndexedFrame) <= 20480, "ADV framebuffer RAM budget");
