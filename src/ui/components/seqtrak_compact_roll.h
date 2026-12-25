#pragma once

#include "../arrangement_style.h"
#include "../phrase_notes_view.h"
#include "../seqtrak_roll_pitch_map.h"

namespace SeqtrakCompactRoll {
constexpr int kRows = SeqtrakRollPitchMap::kVisibleRows;
constexpr int kLeft = 5, kWidth = 231, kTop = 35;
constexpr int kVelocityBottom = 89, kFields = 90;
static_assert(kTop + kRows * 5 <= kFields);
static_assert(kTop + kRows * 4 < kVelocityBottom - 9);

struct Canvas {
  IGfx& gfx;
  const UI::ArrangementStyle& skin;
  const MelodyRollGeometry::Window& time;
  const MelodyRollGeometry::PitchMap& map;
  const bool velocity;
  const IGfxColor voice;
  int rowHeight() const { return velocity ? 4 : 5; }
  int x(int tick) const {
    return MelodyRollGeometry::project(tick, time.from, time.span, kLeft, kWidth, false);
  }

  void grid(int zoom, bool ruler) const {
    const int height = kRows * rowHeight();
    const int beat = PhraseNotesView::bar / 4;
    for (int i = 0; i < 16 * zoom; ++i) {
      const int tick = time.from + i * PhraseNotesView::cell;
      if (tick >= time.cycle) break;
      const int left = x(tick);
      const bool strong = i % 4 == 0;
      gfx.fillRect(left, kTop, 1, strong ? height : 2, skin.rule);
      if (ruler && strong && (zoom < 4 || i % 16 == 0)) {
        char digit[8];
        const int number = zoom == 1 ? i / 4 + 1 : tick / PhraseNotesView::bar + 1;
        if (zoom > 1 && i % 16) continue;
        std::snprintf(digit, sizeof(digit), "%d", number);
        gfx.setTextColor(time.cursor >= tick && time.cursor < tick + (zoom == 1 ? beat : PhraseNotesView::bar)
                             ? skin.cursor : skin.secondary);
        gfx.drawText(left + 2, 26, digit);
      }
    }
    for (int row = 0; row < kRows; ++row) {
      if (map.pitch[row] % 12 != 0) continue;
      for (int pos = kLeft + 1; pos < kLeft + kWidth; pos += 4)
        gfx.drawPixel(pos, kTop + row * rowHeight() + 2, skin.rule);
    }
    const int cursor = x(time.cursor);
    if (cursor >= kLeft && cursor < kLeft + kWidth) {
      for (int y = kTop; y < kTop + height; y += 2) gfx.drawPixel(cursor, y, skin.cursor);
      if (!velocity && ruler) gfx.fillRect(cursor - 1, kTop + height, 3, 2, skin.cursor);
    }
    if (time.playhead >= time.from && time.playhead < time.from + time.span) {
      const int play = x(time.playhead);
      gfx.fillRect(play, kTop, 1, height, skin.live);
      if (ruler) gfx.fillRect(play - 1, kTop - 3, 3, 2, skin.live);
    }
  }

  enum class Layer { Note, Focus, Insert, Original };
  // Project the unrounded event and its wrapped tail independently. Velocity
  // belongs to the attack only, even when the tail crosses the loop boundary.
  void note(const PhraseNotesView::Note& n, Layer layer, bool& above, bool& below) const {
    const int row = map.rowFor(n.pitch);
    const int rowY = kTop + row * rowHeight();
    const bool focus = layer == Layer::Focus || layer == Layer::Insert;
    const auto color = focus ? skin.cursor : voice;
    for (int shift : {0, int(time.cycle), -int(time.cycle)}) {
      const int begin = n.start + shift;
      const int lo = std::max(begin, int(time.from));
      const int hi = std::min({begin + int(n.length), int(time.cycle), int(time.from + time.span)});
      if (hi <= lo) continue;
      const int left = x(lo);
      const int width = std::max(1, x(hi) - left);
      if (velocity && begin == lo && layer != Layer::Original) {
        const int h = std::max(1, (n.velocity * 9 + 63) / 127);
        gfx.fillRect(left, kVelocityBottom - h, 3, h, focus ? skin.cursor : skin.secondary);
      }
      if (row < 0) {
        if (layer != Layer::Original) {
          above |= n.pitch > map.pitch[0];
          below |= n.pitch < map.pitch[kRows - 1];
        }
        continue;
      }
      const int h = rowHeight() - 1;
      if (layer == Layer::Original || layer == Layer::Insert) {
        gfx.drawRect(left, rowY, width, h, layer == Layer::Original ? skin.secondary : color);
      } else {
        gfx.fillRect(left, rowY, width, h, color);
        if (width > 2 && begin == lo) gfx.drawLine(left, rowY, left, rowY + h - 1, skin.background);
        if (focus) gfx.drawRect(left - 1, rowY - 1, width + 2, h + 2, skin.cursor);
        if (time.playhead >= lo && time.playhead < hi)
          gfx.fillRect(left, rowY + h, width, 1, skin.live);
      }
    }
  }
};
}  // namespace SeqtrakCompactRoll
