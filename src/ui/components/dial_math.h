#pragma once
#include <cstdint>

namespace UI {
// 128 positions per turn. Mirror a single quadrant (Q14) for the tick marks,
// both edges of the ring and the needle, without per-frame trig or a bitmap.
inline int dialSine(int phase) {
  static constexpr int16_t quarter[] = {
      0, 804, 1606, 2404, 3196, 3981, 4756, 5520, 6270, 7005, 7723,
      8423, 9102, 9760, 10394, 11003, 11585, 12140, 12665, 13160, 13623,
      14053, 14449, 14811, 15137, 15426, 15679, 15893, 16069, 16207,
      16305, 16364, 16384};
  int index = phase & 31;
  if (phase & 32) index = 32 - index;
  return (phase & 64) ? -quarter[index] : quarter[index];
}

}  // namespace UI
