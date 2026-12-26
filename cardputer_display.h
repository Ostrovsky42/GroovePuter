#pragma once
#include "display.h"
#include "gfx_font.h"
#include "src/ui/dirty_tile_tracker.h"
#include "src/ui/display_framebuffer.h"

class CardputerDisplay : public IGfx {
public:
  CardputerDisplay();
  ~CardputerDisplay() override;

  void begin() override;
  const char* bufferFormat() const {
    return frame_.indexed() ? "INDEX5" : frame_.compact() ? "RGB332" : "RGB565";
  }
  std::size_t bufferBytes() const { return frame_.storageBytes(); }
  bool bufferReady() const {
    return w_ > 0 && h_ > 0 && frame_.size() ==
        static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_);
  }
  void clear(IGfxColor color) override;
  void drawPixel(int x, int y, IGfxColor color) override;
  void drawText(int x, int y, const char* text) override;
  void drawImage(int x, int y, const uint16_t* pixels, int w, int h) override;
  void drawRect(int x, int y, int w, int h, IGfxColor color) override;
  void drawCircle(int x, int y, int r, IGfxColor color) override;
  void drawKnobFace(int cx, int cy, int radius, IGfxColor ringColor,
                    IGfxColor bgColor) override;
  void fillRect(int x, int y, int w, int h, IGfxColor color) override;
  void fillCircle(int x, int y, int r, IGfxColor color) override;
  void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, IGfxColor color) override;
  void setRotation(int rot) override;
  void setTextColor(IGfxColor color) override;
  void setTextColor(uint16_t color) override;
  void setFont(GfxFont font) override;
  void startWrite() override;
  void endWrite() override;
  void flush() override;
  void forceFullRefresh();
  int textWidth(const char* text) const override;
  int fontHeight() const override;
  int width() const override;
  int height() const override;

private:
  struct FontMetrics {
    int line_height = 0;
    int ascent = 0;
    int descent = 0;
  };

  int w_;
  int h_;
  IGfxColor text_color_ = IGfxColor::White();
  uint16_t text_color565_ = text_color_.color16();
  CardputerFrame frame_;
  DirtyTileTracker dirty_tiles_;
  GfxFont font_ = GfxFont::kFont5x7;
  const GFXfont* gfx_font_ = nullptr;
  FontMetrics gfx_metrics_;

  void drawGlyph5x7(int x, int y, unsigned char glyph_idx);
  void drawGfxGlyph(int x, int y, unsigned char glyph_idx);
  void pushRegion_(const DirtyTileRun& region);
  FontMetrics computeMetrics(const GFXfont& font) const;
};
