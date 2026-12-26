#pragma once

#include <cstring>
#include <string>
#include <vector>
#include "display.h"

class NullGfx : public IGfx {
 public:
  std::vector<std::string> texts;
  std::vector<std::string> toasts;
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  // The global toast is the only text drawn at y = height - 25 (ui_common drawToast).
  // Page status lines such as "NO SLOTS" or "NO ROOM" are drawn elsewhere and are not outcomes.
  void drawText(int, int y, const char* s) override {
    if (!s || !*s) return;
    texts.push_back(s);
    if (y == height() - 25) toasts.push_back(s);
  }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int, int, int, int, IGfxColor) override {}
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* s) const override { return s ? std::strlen(s) * 6 : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};
