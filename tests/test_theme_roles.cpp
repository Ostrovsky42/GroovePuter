// What each colour role promises on the main pages, checked on the panel's
// RGB565 values: two roles that must be told apart may not collapse into one.
#include <algorithm>
#include <cassert>
#include <cstdio>

#include "src/ui/arrangement_style.h"

namespace UI { VisualStyle currentStyle = VisualStyle::MINIMAL; }

namespace {
int rgb565(IGfxColor c) {
    const unsigned v = c.color24();
    return int((v >> 19 & 31) << 11 | (v >> 10 & 63) << 5 | (v >> 3 & 31));
}
// The panel falls back to 8-bit colour when the full frame does not fit in RAM.
int rgb332(IGfxColor c) {
    const unsigned v = c.color24();
    return int((v >> 21 & 7) << 5 | (v >> 13 & 7) << 2 | (v >> 6 & 3));
}
int spread(IGfxColor c) {
    const unsigned v = c.color24();
    const int r = v >> 16 & 255, g = v >> 8 & 255, b = v & 255;
    return std::max({r, g, b}) - std::min({r, g, b});
}
int luma(IGfxColor c) {
    const unsigned v = c.color24();
    return int((v >> 16 & 255) * 299 + (v >> 8 & 255) * 587 + (v & 255) * 114) / 1000;
}
template <int N>
void distinct(const IGfxColor (&colors)[N]) {
    for (int i = 0; i < N; ++i)
        for (int j = i + 1; j < N; ++j) assert(rgb565(colors[i]) != rgb565(colors[j]));
}
void common(const UI::ArrangementStyle& s) {
    distinct({s.background, s.cellFill, s.cellOff, s.cellBeat});
    assert(luma(s.cellBeat) > luma(s.cellOff) + 10);  // the beat is visible without hits
    assert(rgb332(s.cellOff) != rgb332(s.background));
    assert(rgb332(s.cellBeat) != rgb332(s.cellOff));
    assert(rgb332(s.rule) != rgb332(s.background));
    assert(rgb332(s.secondary) != rgb332(s.text));
    assert(luma(s.cursor) - luma(s.background) > 180);
    assert(luma(s.secondary) - luma(s.background) > 90);
    assert(std::abs(luma(s.chipText) - luma(s.chip)) > 100);
    assert(rgb565(s.live) != rgb565(s.cursor));
    assert(rgb565(s.track(0)) == rgb565(s.voiceA));
    assert(rgb565(s.track(1)) == rgb565(s.voiceB));
    assert(rgb565(s.track(2)) == rgb565(s.drums));
}
}  // namespace

int main() {
    UI::currentStyle = VisualStyle::RETRO_CLASSIC;
    const auto cyber = UI::arrangementStyle();
    common(cyber);
    distinct({cyber.cursor, cyber.voiceA, cyber.voiceB, cyber.drums, cyber.live, cyber.frame});

    UI::currentStyle = VisualStyle::MINIMAL;
    const auto clean = UI::arrangementStyle();
    common(clean);
    // CLEAN has one hue. Everything that is not live or a warning is a warm grey.
    assert(clean.live.color24() == 0xFF7931);
    for (const auto c : {clean.background, clean.text, clean.secondary, clean.rule, clean.divider,
                         clean.cursor, clean.ink, clean.voiceA, clean.voiceB, clean.drums,
                         clean.chip, clean.chipText, clean.frame, clean.cellOff, clean.cellBeat,
                         clean.cellFill, clean.tint})
        assert(spread(c) <= 20);
    std::puts("theme roles: PASS");
}
