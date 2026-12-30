#pragma once

#include "ui_theme.h"

namespace UI {

// Keep the animated logo within the selected theme's accent hue.
inline IGfxColor splashLogoColor(IGfxColor accent, float brightness) {
    if (brightness < 0.0f) brightness = 0.0f;
    if (brightness > 1.0f) brightness = 1.0f;
    const uint32_t rgb = accent.color24();
    const auto channel = [brightness](uint32_t value) {
        return static_cast<uint32_t>(value * brightness);
    };
    return IGfxColor((channel((rgb >> 16) & 0xff) << 16) |
                     (channel((rgb >> 8) & 0xff) << 8) |
                     channel(rgb & 0xff));
}

inline IGfxColor splashLogoColor(VisualStyle style, float brightness) {
    return splashLogoColor(themePalette(style).accent, brightness);
}

// Cyber retains the original cyan-to-violet wave; Clean uses its orange accent.
inline IGfxColor splashGradientColor(VisualStyle style, float phase) {
    if (phase < 0.0f) phase = 0.0f;
    if (phase > 1.0f) phase = 1.0f;
    if (style == VisualStyle::MINIMAL) {
        const auto g = static_cast<uint32_t>(0x79 + 0x4a * phase);
        const auto b = static_cast<uint32_t>(0x31 + 0x0f * phase);
        return IGfxColor(0xff0000u | (g << 8) | b);
    }
    if (style != VisualStyle::RETRO_CLASSIC)
        return splashLogoColor(themePalette(style).accent, 1.0f - 0.4f * phase);
    const auto r = static_cast<uint32_t>(0x9d * phase);
    const auto g = static_cast<uint32_t>(0xe5 * (1.0f - phase));
    return IGfxColor((r << 16) | (g << 8) | 0xffu);
}

// One short burst displaces selected horizontal rows.
inline int splashSliceOffset(unsigned long elapsedMs, unsigned row) {
    if (elapsedMs < 850 || elapsedMs >= 970) return 0;
    const unsigned frame = static_cast<unsigned>(elapsedMs / 40);
    if ((row + frame) % 3 != 0) return 0;
    return ((row + frame) & 1u) ? 6 : -6;
}

}  // namespace UI
