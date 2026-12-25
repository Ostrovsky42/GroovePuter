#pragma once
#include <algorithm>
#include <stdint.h>

struct LayoutRect {
    int x, y, w, h;
};

namespace Layout {
    inline LayoutRect clipRect(LayoutRect rect, int width, int height) {
        if (rect.w <= 0 || rect.h <= 0) return {};
        const int left = std::max(0, rect.x);
        const int top = std::max(0, rect.y);
        const int right = std::min<int64_t>(width, static_cast<int64_t>(rect.x) + rect.w);
        const int bottom = std::min<int64_t>(height, static_cast<int64_t>(rect.y) + rect.h);
        if (left >= right || top >= bottom) return {};
        return {left, top, right - left, bottom - top};
    }

    // Screen: 240x135, coords: x=0..239, y=0..134
    constexpr int SCREEN_W = 240;
    constexpr int SCREEN_H = 135;

    // Standard shell/body zones are adjacent and non-overlapping.
    constexpr LayoutRect HEADER  = {0, 0, 240, 16};    // y: 0..15
    constexpr LayoutRect CONTENT = {0, 16, 240, 93};   // y: 16..108
    constexpr LayoutRect FOOTER  = {0, 119, 240, 16};  // y: 119..134

    // The performance strip is shell-owned and begins immediately after the
    // active surface body. It is no longer part of CONTENT.
    constexpr int PERFORMANCE_HUD_H = 10;
    constexpr LayoutRect PERFORMANCE_HUD = {
        0, FOOTER.y - PERFORMANCE_HUD_H, SCREEN_W, PERFORMANCE_HUD_H};
    // FEEL text owns the left side. The waveform starts after it, sits four
    // pixels lower, and continues beneath the mute/activity digits as their
    // animated background; the digits are composited last by drawPerformanceHud.
    constexpr LayoutRect PERFORMANCE_WAVEFORM = {
        84, PERFORMANCE_HUD.y + 4, SCREEN_W - 88, PERFORMANCE_HUD.h - 4};

    // Content padding and typography
    constexpr int CONTENT_PAD_X = 4;
    constexpr int CONTENT_PAD_Y = 2;

    // The 93px body preserves eight established baseline anchors at 12px
    // spacing. Only seven complete 12px rows fit; the eighth anchor is used by
    // compact status/hint content on preserved pages and is not a full row.
    constexpr int LINE_HEIGHT = 12;
    constexpr int MAX_LINES   = 8;

    // Column grid (safe for 240px)
    // - Left column starts at 4
    // - Mid column starts at 120 (gives two 116px columns: 120..235)
    // - Right column reserved mostly for header status; in content use COL_2 for right half.
    constexpr int COL_1      = 4;
    constexpr int COL_2      = 120;
    constexpr int COL_WIDTH  = 116;

    // Widget sizing
    constexpr int LIST_ITEM_H = 12;
    constexpr int BAR_HEIGHT  = 8;
    constexpr int STEP_ROW_H  = 22; // two-line step row
}
