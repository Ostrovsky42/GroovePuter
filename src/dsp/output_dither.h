#pragma once

#include <cstdint>

// Triangular dither, one 16-bit output LSB peak. Subtracting before the
// float conversion is exact: both draws and their difference fit in 16
// magnitude bits, and both scale factors are powers of two.
inline __attribute__((always_inline)) float outputDither(uint32_t& state) {
  state = state * 1664525u + 1013904223u;
  const int32_t a = state & 65535u;
  state = state * 1664525u + 1013904223u;
  const int32_t b = state & 65535u;
  return static_cast<float>(a - b) * (1.0f / 2147483648.0f);
}
