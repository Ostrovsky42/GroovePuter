#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include "cardputer_indexed_frame.h"

// Setup/control-side storage. Allocation failure is explicit, never an
// uncaught vector exception. Reinitializing the same dimensions reuses RAM.
class DisplayFrameBuffer {
 public:
  using Allocator = uint16_t* (*)(std::size_t);
  bool assign(std::size_t count, uint16_t color,
              Allocator allocate = allocateDefault) {
    if (count != count_) {
      pixels_.reset();
      count_ = 0;
      if (count > std::numeric_limits<std::size_t>::max() / sizeof(uint16_t))
        return false;
      if (count != 0) {
        pixels_.reset(allocate(count));
        if (!pixels_) return false;
      }
      count_ = count;
    }
    if (count_) std::fill(begin(), end(), color);
    return true;
  }
  bool empty() const { return count_ == 0; }
  std::size_t size() const { return count_; }
  uint16_t* data() { return pixels_.get(); }
  const uint16_t* data() const { return pixels_.get(); }
  uint16_t* begin() { return data(); }
  uint16_t* end() { return count_ ? data() + count_ : data(); }
  uint16_t& operator[](std::size_t index) { return pixels_[index]; }

 private:
  static uint16_t* allocateDefault(std::size_t count) {
    return new (std::nothrow) uint16_t[count];
  }
  std::unique_ptr<uint16_t[]> pixels_;
  std::size_t count_ = 0;
};

// Use indexed color on ADV. For other sizes prefer RGB565 and fall back to
// RGB332. Expand only dirty scanlines on transfer.
class CardputerFrame {
 public:
  static bool usesPalette(int width, int height) {
    return (width == 240 && height == 135) || (width == 135 && height == 240);
  }
  bool assignScreen(int width, int height, uint16_t color) {
    if (usesPalette(width, height)) {
      if (!indexed_) {
        assign(0, 0);
        indexed_.reset(new (std::nothrow) CardputerIndexedFrame);
        if (!indexed_) return false;
      }
      indexed_->fill(color);
      return true;
    }
    if (width <= 0 || height <= 0) return assign(0, 0);
    return assign(std::size_t(width) * height, color);
  }
  bool indexed() const { return bool(indexed_); }
  std::size_t storageBytes() const {
    return indexed_ ? sizeof(*indexed_) : size() * (small_ ? 1 : 2);
  }
  uint16_t indexedPixel(std::size_t pos) const { return indexed_->pixel(pos); }
  bool assign(std::size_t count, uint16_t color,
              DisplayFrameBuffer::Allocator alloc = nullptr) {
    indexed_.reset();
    if (count != size()) {
      small_.reset();
      smallCount_ = 0;
      if (count > std::numeric_limits<std::size_t>::max()/2) return false;
      if (alloc ? full_.assign(count, color, alloc) : full_.assign(count, color)) return true;
      small_.reset(new (std::nothrow) uint8_t[count]);
      if (!small_) return false;
      smallCount_ = count;
    }
    fill(color);
    return true;
  }
  bool empty() const { return !size(); }
  std::size_t size() const { return indexed_ ? CardputerIndexedFrame::kPixels : small_ ? smallCount_ : full_.size(); }
  const uint16_t* data() const { return full_.data(); }
  const uint8_t* compact() const { return small_.get(); }
  void fill(uint16_t color) {
    if (indexed_) indexed_->fill(color);
    else if (small_) std::fill_n(small_.get(), smallCount_, pack(color));
    else if (!full_.empty()) std::fill(full_.begin(), full_.end(), color);
  }
  void set(std::size_t i, uint16_t color) {
    if (indexed_) indexed_->set(i, color);
    else if (small_) small_[i] = pack(color);
    else full_[i] = color;
  }
  // The caller clips the rectangle to the frame before supplying its rows.
  void fillRows(std::size_t offset, std::size_t stride, std::size_t width,
                std::size_t height, uint16_t color) {
    if (indexed_) {
      if (width == stride && offset == 0 && width * height == size()) return fill(color);
      for (std::size_t row = 0; row < height; ++row)
        indexed_->span(offset + row * stride, width, color);
    } else if (small_) {
      const uint8_t packed = pack(color);
      for (std::size_t row = 0; row < height; ++row) {
        std::fill_n(small_.get() + offset + row * stride, width, packed);
      }
    } else {
      for (std::size_t row = 0; row < height; ++row) {
        std::fill_n(full_.data() + offset + row * stride, width, color);
      }
    }
  }
  void expand(std::size_t offset, uint16_t* dest, int width) const {
    if (indexed_) {
      for (int i = 0; i < width; ++i) dest[i] = indexed_->pixel(offset + i);
      return;
    }
    for (int i=0; i<width; ++i) {
      const unsigned c = small_[offset+i];
      const unsigned r=c>>5, g=(c>>2)&7, b=c&3;
      const uint16_t rgb = ((r*4 + r/2)<<11) | ((g*9)<<5) | (b*10 + b/2);
      dest[i] = (rgb>>8) | (rgb<<8);
    }
  }
 private:
  static uint8_t pack(uint16_t pixel) {
    const uint16_t rgb = (pixel>>8) | (pixel<<8);
    return ((rgb>>8)&0xe0) | ((rgb>>6)&0x1c) | ((rgb>>3)&3);
  }
  std::unique_ptr<CardputerIndexedFrame> indexed_;
  DisplayFrameBuffer full_;
  std::unique_ptr<uint8_t[]> small_;
  std::size_t smallCount_{};
};
