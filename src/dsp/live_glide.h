#pragma once
#include <cstdint>

struct LiveGlide {
  enum class Mode : uint8_t { Off, Full, Fingered };
  Mode mode = Mode::Off;
  uint16_t ms = 100;
  const char* label() const {
    return mode == Mode::Full ? "FULL" : mode == Mode::Fingered ? "FINGERED" : "OFF";
  }
  unsigned encode() const { return (unsigned(mode)<<10) | ms; }
  static unsigned pack(const LiveGlide (&pair)[2]) {
    return pair[0].encode() | (pair[1].encode() << 12);
  }
  static void unpack(double raw, LiveGlide (&pair)[2]) {
    pair[0] = pair[1] = {};
    if (!(raw >= 0 && raw < 16777216) || unsigned(raw) != raw) return;
    for (int i=0; i<2; ++i) {
      const unsigned value = (unsigned(raw) >> (12*i)) & 4095;
      if ((value>>10) <= 2 && (value & 1023) <= 1000)
        pair[i] = {Mode(value>>10), uint16_t(value & 1023)};
    }
  }
};
