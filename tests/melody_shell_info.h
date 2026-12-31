#pragma once

#include <cassert>
#include <cstdio>
#include <cstring>
#include "src/ui/screen_geometry.h"
#include "src/ui/ui_common.h"

inline void checkMelodyInfo(const IGfx& gfx, const char* expectedLeft,
                            const char* expectedRight = "OPT STEPS") {
  const char* left = UI::publishedShellInfoLeft();
  const char* right = UI::publishedShellInfoRight();
  if (std::strcmp(left, expectedLeft) || std::strcmp(right, expectedRight))
    std::fprintf(stderr, "Expected [%s] [%s], got [%s] [%s]\n", expectedLeft, expectedRight, left, right);
  assert(std::strcmp(left, expectedLeft) == 0);
  assert(std::strcmp(right, expectedRight) == 0);
  // The shell reserves four pixels per side and eight between the hints.
  const int gap = *right ? 8 : 0;
  assert(gfx.textWidth(left) + gap + gfx.textWidth(right) <= Layout::FOOTER.w - 8);
}
