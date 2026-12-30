#include "src/ui/splash_palette.h"
#include <cassert>
#include <cstdio>

int main() {
  const auto cyan = UI::splashLogoColor(VisualStyle::RETRO_CLASSIC, 1.0f).color24();
  const auto orange = UI::splashLogoColor(VisualStyle::MINIMAL, 1.0f).color24();
  assert(cyan == 0x4fe7ff);
  assert(orange == 0xff7931);
  for (float brightness : {0.6f, 0.8f, 1.0f}) {
    const auto c = UI::splashLogoColor(VisualStyle::RETRO_CLASSIC, brightness).color24();
    const auto o = UI::splashLogoColor(VisualStyle::MINIMAL, brightness).color24();
    assert((c & 0xff) > ((c >> 16) & 0xff));
    assert(((o >> 16) & 0xff) > ((o >> 8) & 0xff));
    assert(((o >> 8) & 0xff) > (o & 0xff));
  }
  assert(UI::splashLogoColor(VisualStyle::MINIMAL, -1.0f).color24() == 0);
  assert(UI::splashLogoColor(VisualStyle::MINIMAL, 2.0f).color24() == orange);
  assert(UI::splashGradientColor(VisualStyle::RETRO_CLASSIC, 0).color24() == 0x00e5ff);
  assert(UI::splashGradientColor(VisualStyle::RETRO_CLASSIC, 1).color24() == 0x9d00ff);
  assert(UI::splashGradientColor(VisualStyle::MINIMAL, 0).color24() == 0xff7931);
  assert(UI::splashGradientColor(VisualStyle::MINIMAL, 1).color24() == 0xffc340);
  const auto orangeMid = UI::splashGradientColor(VisualStyle::MINIMAL, 0.5f).color24();
  assert(orangeMid != 0xff7931 && orangeMid != 0xffc340);
  for (unsigned row = 0; row < 11; ++row) {
    assert(UI::splashSliceOffset(800, row) == 0);
    assert(UI::splashSliceOffset(1000, row) == 0);
    assert(UI::splashSliceOffset(1450, row) == 0);
    assert(UI::splashSliceOffset(1520, row) == 0);
    const int offset = UI::splashSliceOffset(880, row);
    assert(offset == -6 || offset == 0 || offset == 6);
  }
  assert(UI::splashSliceOffset(880, 2) != 0);
  std::puts("Splash theme colors PASS");
}
