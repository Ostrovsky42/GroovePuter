#ifndef GROOVEPUTER_UI_DRUM_GRID_VIEW_H
#define GROOVEPUTER_UI_DRUM_GRID_VIEW_H

#include "../amber_ui_theme.h"
#include "../amber_widgets.h"
#include "../retro_ui_theme.h"
#include "../retro_widgets.h"
#include "../ui_common.h"
#include "drum_grid_geometry.h"
#include "step_timing_mark.h"
#include <algorithm>
#include <cstdint>

namespace DrumGridView {

constexpr int kDefaultLaneLabelWidth = 24;
constexpr int kStepHeaderHeight = 8;
constexpr int kColumns = 16;

struct CellState {
  bool hit{false};
  bool accent{false};
  bool outOfBounds{false};
  bool customOrLocked{false};
  bool settingsDot{false};
  bool selected{false};
  uint8_t velocity{100};
  int8_t timing{0};
};

struct ViewConfig {
  GrooveboxStyle style{GrooveboxStyle::MINIMAL};
  int boundsX{0};
  int boundsY{0};
  int boundsW{0};
  int boundsH{0};
  int labelWidth{kDefaultLaneLabelWidth};
  int rowCount{8};
  int firstStepNumber{1};
  int cursorCol{0};
  int cursorRow{0};
  bool gridFocused{true};
  int playheadCol{-1};
  const char* const* labels{nullptr};
  const IGfxColor* minimalColors{nullptr};
  const IGfxColor* labelColors{nullptr};
};

struct LayoutMetrics {
  int labelW{0};
  int cellW{1};
  int gridX{0};
  int gridY{0};
  int stripeH{1};
  int gridW{0};
  int gridH{0};
  int gridRight{0};
  int gridBottom{0};
};

inline GrooveboxStyle styleFromUi() {
  switch (UI::currentStyle) {
    case VisualStyle::AMBER:
      return GrooveboxStyle::AMBER;
    case VisualStyle::MINIMAL:
      return GrooveboxStyle::MINIMAL;
    case VisualStyle::RETRO_CLASSIC:
    default:
      return GrooveboxStyle::RETRO_CLASSIC;
  }
}

inline bool computeMetrics(int boundsX, int boundsY, int boundsW, int boundsH,
                           int labelWidth, int rowCount, LayoutMetrics& out) {
  if (boundsW <= 0 || boundsH <= 0 || rowCount <= 0) return false;
  out.labelW = std::min(labelWidth, std::max(0, boundsW - kColumns));
  const int availableW = std::max(1, boundsW - out.labelW);
  out.cellW = std::max(1, availableW / kColumns);
  out.gridX = boundsX + out.labelW;
  out.stripeH = DrumGridGeometry::laneHeight(boundsY, boundsH, kStepHeaderHeight, rowCount);
  out.gridY = boundsY + kStepHeaderHeight;
  out.gridW = out.cellW * kColumns;
  out.gridH = out.stripeH * rowCount;
  out.gridRight = out.gridX + out.gridW;
  out.gridBottom = out.gridY + out.gridH;
  return true;
}

inline uint8_t velocityToBrightness(uint8_t velocity) {
  if (velocity < 1) velocity = 1;
  if (velocity > 127) velocity = 127;
  return static_cast<uint8_t>(80 + ((static_cast<int>(velocity) - 1) * 175) / 126);
}

inline IGfxColor scaleColor(IGfxColor base, uint8_t brightness) {
  const uint32_t rgb = base.color24();
  const uint8_t r = static_cast<uint8_t>((((rgb >> 16) & 0xFF) * brightness) / 255);
  const uint8_t g = static_cast<uint8_t>((((rgb >> 8) & 0xFF) * brightness) / 255);
  const uint8_t b = static_cast<uint8_t>(((rgb & 0xFF) * brightness) / 255);
  return IGfxColor((static_cast<uint32_t>(r) << 16) |
                   (static_cast<uint32_t>(g) << 8) |
                   static_cast<uint32_t>(b));
}

inline void drawAccentFrame(IGfx& gfx, int x, int y, int w, int h, IGfxColor color) {
  if (w >= 4 && h >= 4) {
    gfx.drawRect(x + 1, y + 1, w - 2, h - 2, color);
  } else if (w > 0 && h > 0) {
    gfx.fillRect(x, y, w, h, color);
  }
}

inline void drawStepNumbers(IGfx& gfx, int gridX, int cellWidth, int y,
                            int firstStepNumber, IGfxColor color) {
  gfx.setTextColor(color);
  for (int col = 0; col < kColumns; ++col) {
    char label[2]{};
    label[0] = static_cast<char>('0' + ((firstStepNumber + col) % 10));
    const int textW = gfx.textWidth(label);
    const int x = gridX + col * cellWidth + std::max(0, (cellWidth - textW) / 2);
    gfx.drawText(x, y, label);
  }
}

inline void drawLockCornerMark(IGfx& gfx, int x, int y, int w, int h, IGfxColor color) {
  if (w >= 4 && h >= 4) {
    gfx.fillRect(x + w - 2, y + h - 2, 2, 2, color);
  }
}

template <class CellFn>
void draw(IGfx& gfx, const ViewConfig& cfg, const LayoutMetrics& m, CellFn&& cellAt) {
  if (cfg.style == GrooveboxStyle::AMBER) {
    drawStepNumbers(gfx, m.gridX, m.cellW, cfg.boundsY, cfg.firstStepNumber,
                    IGfxColor(AmberTheme::TEXT_SECONDARY));
    for (int r = 0; r < cfg.rowCount; ++r) {
      const int ly = m.gridY + r * m.stripeH + (m.stripeH - gfx.fontHeight()) / 2;
      gfx.setTextColor(cfg.labelColors ? cfg.labelColors[r]
                                       : IGfxColor(AmberTheme::TEXT_SECONDARY));
      gfx.drawText(cfg.boundsX, ly, (cfg.labels && cfg.labels[r]) ? cfg.labels[r] : "----");
    }
    const int cellW = std::max(1, m.cellW - 1);
    const int cellH = std::max(1, m.stripeH - 1);
    for (int col = 0; col < kColumns; ++col) {
      const int cx = m.gridX + col * m.cellW;
      for (int r = 0; r < cfg.rowCount; ++r) {
        const int cy = m.gridY + r * m.stripeH;
        const CellState c = cellAt(col, r);
        IGfxColor fill = c.outOfBounds
            ? IGfxColor(AmberTheme::BG_DEEP_BLACK)
            : c.hit
                ? scaleColor(IGfxColor(AmberTheme::NEON_CYAN),
                             velocityToBrightness(c.velocity))
                : IGfxColor(AmberTheme::BG_PANEL);
        if (!c.outOfBounds && !c.hit && (col % 4 == 0)) {
          fill = IGfxColor(AmberTheme::BG_DARK_GRAY);
        }
        gfx.fillRect(cx, cy, cellW, cellH, fill);
        gfx.drawRect(cx, cy, cellW, cellH, IGfxColor(AmberTheme::GRID_DIM));
        if (!c.outOfBounds && c.hit && c.accent) {
          drawAccentFrame(gfx, cx, cy, cellW, cellH, IGfxColor(AmberTheme::BG_DEEP_BLACK));
        }
        if (c.hit) {
          StepTimingMark::draw(gfx, cx, cy, cellW, 2, c.timing,
                               IGfxColor(AmberTheme::TEXT_PRIMARY));
          if (c.settingsDot && cellW >= 8) {
            constexpr int kDot = StepTimingMark::kSize;
            gfx.fillRect(cx + (cellW - kDot) / 2, cy + 2, kDot, kDot,
                         IGfxColor(AmberTheme::TEXT_PRIMARY));
          }
          if (c.customOrLocked) {
            drawLockCornerMark(gfx, cx, cy, cellW, cellH,
                               IGfxColor(AmberTheme::NEON_ORANGE));
          }
        }
        if (cfg.playheadCol == col) {
          AmberWidgets::drawGlowBorder(gfx, cx, cy, cellW, cellH,
                                       IGfxColor(AmberTheme::STATUS_PLAYING), 1);
        }
        if (c.selected) {
          AmberWidgets::drawGlowBorder(gfx, cx, cy, cellW, cellH,
                                       IGfxColor(AmberTheme::NEON_ORANGE), 1);
        }
        if (cfg.gridFocused && col == cfg.cursorCol && r == cfg.cursorRow) {
          gfx.drawRect(cx, cy, cellW, cellH, IGfxColor(AmberTheme::SELECT_BRIGHT));
        }
      }
    }
    return;
  }

  const UI::ThemePalette p = UI::themePalette();
  const bool clean = (UI::currentStyle == VisualStyle::MINIMAL);
  if (clean && cfg.style == GrooveboxStyle::MINIMAL && !cfg.minimalColors) {
    // Minimal style still uses the clean ThemePalette branch below.
  }
  drawStepNumbers(gfx, m.gridX, m.cellW, cfg.boundsY, cfg.firstStepNumber, p.secondary);
  for (int r = 0; r < cfg.rowCount; ++r) {
    const int ly = m.gridY + r * m.stripeH + (m.stripeH - gfx.fontHeight()) / 2;
    gfx.setTextColor(cfg.labelColors ? cfg.labelColors[r] : p.secondary);
    gfx.drawText(cfg.boundsX, ly, (cfg.labels && cfg.labels[r]) ? cfg.labels[r] : "----");
  }

  const int cellW = std::max(1, m.cellW - 1);
  const int cellH = std::max(1, m.stripeH - 1);
  for (int col = 0; col < kColumns; ++col) {
    const int cx = m.gridX + col * m.cellW;
    for (int r = 0; r < cfg.rowCount; ++r) {
      const int cy = m.gridY + r * m.stripeH;
      const CellState c = cellAt(col, r);
      const bool isCursorCell = cfg.gridFocused && col == cfg.cursorCol && r == cfg.cursorRow;

      if (clean) {
        if (isCursorCell) {
          gfx.fillRect(cx, cy, cellW, cellH, p.focus);
        } else if (c.outOfBounds) {
          gfx.fillRect(cx, cy, cellW, cellH, p.panel);
        } else {
          gfx.drawRect(cx, cy, cellW, cellH, p.grid);
        }
        if (c.hit) {
          const int sq = std::max(2, std::min(6, cellH - 4));
          const int mx = cx + (cellW - sq) / 2;
          const int my = cy + (cellH - sq) / 2;
          const int brightness = velocityToBrightness(c.velocity);
          const IGfxColor baseCol =
              (cfg.minimalColors ? cfg.minimalColors[r] : (c.accent ? p.danger : p.text));
          const IGfxColor mark = isCursorCell ? p.invert : scaleColor(baseCol, brightness);
          gfx.fillRect(mx, my, sq, sq, mark);
          StepTimingMark::draw(gfx, cx, cy, cellW, 1, c.timing,
                               isCursorCell ? p.invert : p.accent);
          if (c.settingsDot && cellW >= 6) {
            constexpr int kDot = StepTimingMark::kSize;
            gfx.fillRect(cx + (cellW - kDot) / 2, cy + 1, kDot, kDot,
                         isCursorCell ? p.invert : p.accent);
          }
          if (c.customOrLocked) {
            drawLockCornerMark(gfx, cx, cy, cellW, cellH,
                               isCursorCell ? p.invert : p.danger);
          }
        }
        if (c.selected) gfx.drawRect(cx, cy, cellW, cellH, p.text);
        if (cfg.playheadCol == col && r == 0) {
          gfx.fillRect(cx, m.gridY - 2, cellW, 2, p.active);
        }
        continue;
      }

      IGfxColor fill = c.outOfBounds
          ? IGfxColor::Black()
          : c.hit
              ? scaleColor(p.accent, velocityToBrightness(c.velocity))
              : p.panel;
      if (!c.outOfBounds && !c.hit && (col % 4 == 0)) fill = p.fillAlt;

      gfx.fillRect(cx, cy, cellW, cellH, fill);
      gfx.drawRect(cx, cy, cellW, cellH, p.gridDim);
      if (!c.outOfBounds && c.hit && c.accent) {
        drawAccentFrame(gfx, cx, cy, cellW, cellH, p.danger);
      }
      if (c.hit) {
        StepTimingMark::draw(gfx, cx, cy, cellW, 2, c.timing, p.text);
        if (c.settingsDot && cellW >= 8) {
          constexpr int kDot = StepTimingMark::kSize;
          gfx.fillRect(cx + (cellW - kDot) / 2, cy + 2, kDot, kDot, p.text);
        }
        if (c.customOrLocked) {
          drawLockCornerMark(gfx, cx, cy, cellW, cellH, p.danger);
        }
      }
      if (cfg.playheadCol == col) {
        RetroWidgets::drawGlowBorder(gfx, cx, cy, cellW, cellH, p.active, 1);
      }
      if (c.selected) {
        RetroWidgets::drawGlowBorder(gfx, cx, cy, cellW, cellH, p.danger, 1);
      }
      if (isCursorCell) {
        gfx.drawRect(cx, cy, cellW, cellH, p.selectBright);
      }
    }
  }
}

}  // namespace DrumGridView

#endif  // GROOVEPUTER_UI_DRUM_GRID_VIEW_H
