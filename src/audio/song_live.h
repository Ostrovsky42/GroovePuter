#pragma once
#include <cstdint>

namespace SongLive {
enum class LaunchWhen : uint8_t { Now, Beat, Bar, Phrase, End };
enum class Result : uint8_t { Idle, Queued, Started, Positioned, Busy, NotReady, Cancelled };

// Only these three preferences belong to the project. Cursors, the temporary
// loop and outstanding publications are strictly transport state.
struct View {
  uint8_t first = 0, count = 8;
  LaunchWhen when = LaunchWhen::Bar;
  void normalize(int length) {
    if (length < 1) length = 1;
    if (count < 1 || count > 8) count = 8;
    if (count > length) count = length;
    if (first + count > length) first = length - count;
    if (when > LaunchWhen::Phrase) when = LaunchWhen::Bar;
  }
  unsigned encode() const {
    return first | ((count - 1u) << 7) | (unsigned(when) << 10);
  }
  static View decode(double raw) {
    if (!(raw >= 0 && raw < 4096) || unsigned(raw) != raw) return {};
    const unsigned v = unsigned(raw);
    return {uint8_t(v & 127), uint8_t(1 + ((v >> 7) & 7)), LaunchWhen(v >> 10)};
  }
};

struct Launch {
  View view{};
  uint8_t row = 0;
  uint32_t serial = 0, due = 0, epoch = 0;
  int8_t page = 0;
  uint8_t swing = 0, bars = 0;
  unsigned mask = 0;
  float gate = 0;
  bool pattern = false;
};
}
