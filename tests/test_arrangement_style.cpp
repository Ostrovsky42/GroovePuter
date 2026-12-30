#include <algorithm>
#include <cassert>
#include <initializer_list>

#include "src/ui/arrangement_style.h"

namespace UI { VisualStyle currentStyle = VisualStyle::MINIMAL; }

int main() {
    const auto clean = UI::arrangementStyle();
    for (auto color : {clean.background, clean.text, clean.secondary, clean.rule,
                       clean.divider, clean.cursor, clean.ink, clean.warning,
                       clean.voiceA, clean.voiceB, clean.drums, clean.live,
                       clean.chip, clean.chipText, clean.cellOff, clean.cellBeat}) {
        const auto rgb = color.color24();
        if (rgb == 0xFF7931) continue;
        const int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
        assert(std::max({r, g, b}) - std::min({r, g, b}) <= 10);
    }
    assert(clean.live.color24() == 0xFF7931);

    UI::currentStyle = VisualStyle::RETRO_CLASSIC;
    const auto cyber = UI::arrangementStyle();
    const uint16_t distinct[] = {cyber.cursor.color16(), cyber.live.color16(),
                                cyber.track(0).color16(), cyber.track(1).color16(),
                                cyber.track(2).color16()};
    for (unsigned i = 0; i < 5; ++i)
        for (unsigned j = i + 1; j < 5; ++j)
            assert(distinct[i] != distinct[j]);
}
