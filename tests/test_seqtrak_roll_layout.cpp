#include "src/ui/components/seqtrak_roll_layout.h"
#include <cassert>
#include <cstdint>
#include <cstdio>

int main() {
  using namespace SeqtrakRollLayout;
  static_assert(kGridX + kGridWidth == kScreenWidth, "grid width");
  static_assert(kGridY + kGridHeight == 122, "grid height");
  static_assert(kRows == 17, "visible rows");
  for (int zoom : {1, 2, 4}) {
    const int count = 16 * zoom;
    for (int window = 0; window < 128; window += count) {
      for (int i = 0; i <= count; ++i) {
        const int cursor = window + i;
        const int expected = 16 + i * 224 / count;
        assert(stepX(cursor, window, zoom) == expected);
        assert(positionX(int32_t(cursor) * kTickUnitsPerStep, window, zoom) == expected);
        if (i < count) assert(firstStep(cursor, zoom) == window);
      }
    }
  }
  assert(stepX(1, 0, 4) == 19);
  assert(stepX(2, 0, 4) == 23);
  std::puts("SEQTRAK roll geometry PASS");
}
