// SDL-only. Run as part of tests/run_instrument_polish.sh.
#include "src/ui/global_help_overlay.h"
#include "seqtrak_ui_screen.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>

SerialMock Serial;
SDMock SD;

int main() {
    Screen gfx;
    gfx.begin();
    unsigned frames = 0, sections = 0;
    const char* destination = std::getenv("GP_HELP_FRAMES");
    for (const auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC, VisualStyle::AMBER}) {
        UI::currentStyle = style;
        for (int page = -1; page <= WorkflowPages::kDx; ++page) {
            GlobalHelpOverlay help;
            help.setPageContext(page);
            help.setSeqtrakMode(page < 0);
            help.toggle();
            auto draw = [&]() {
                gfx.text.clear();
                gfx.boxes.clear();
                gfx.fills.clear();
                help.draw(gfx);
                assert(gfx.text.find("HELP: ") == 0);
                assert(gfx.text.find("Tab Next") != std::string::npos);
                for (const auto& a : gfx.boxes) {
                    if (a.y >= 15 && a.y < 122) assert(a.x + a.w <= 231);
                    for (const auto& b : gfx.boxes) {
                        if (&a == &b) continue;
                        assert(a.x + a.w <= b.x || b.x + b.w <= a.x ||
                               a.y + a.h <= b.y || b.y + b.h <= a.y);
                    }
                }
                ++frames;
            };
            auto press = [&](KeyScanCode code, bool repeat = false) {
                UIEvent event{};
                event.event_type = GROOVEPUTER_KEY_DOWN;
                event.scancode = code;
                event.repeat = repeat;
                assert(help.handleEvent(event));
                draw();
            };
            draw();
            const auto first = gfx.text;
            press(GROOVEPUTER_TAB, true);
            assert(first == gfx.text);
            bool wrapped = false;
            for (int n = 0; n < 32; ++n) {
                const auto before = gfx.text;
                press(GROOVEPUTER_TAB);
                assert(gfx.text != before);
                ++sections;
                if (gfx.text == first) { wrapped = true; break; }
                if (destination && (page == WorkflowPages::kSynthA || page == WorkflowPages::kDrums)) {
                    auto capture = [&](const char* key, const char* file) {
                        if (gfx.text.find(std::string("\n") + key + "\n") == std::string::npos) return;
                        gfx.capture(std::string(destination) + "/" + file + "-" + UI::themeName(style) + ".bmp");
                    };
                    if (page == WorkflowPages::kSynthA) capture("ANSWER (MELODY)", "answer");
                    if (page == WorkflowPages::kDrums) capture("RHYTHMS (LOCAL)", "rhythms");
                    if (page == WorkflowPages::kSynthA) capture("GLOBAL", "history");
                }
            }
            assert(wrapped);
            press(GROOVEPUTER_RIGHT);
            assert(first != gfx.text);
            const auto last = gfx.text;
            press(GROOVEPUTER_DOWN);
            assert(last == gfx.text);
            press(GROOVEPUTER_TAB);
            assert(first == gfx.text);
            press(GROOVEPUTER_DOWN);
            assert(first != gfx.text);
            press(GROOVEPUTER_LEFT);
            assert(first == gfx.text);
            UIEvent close{};
            close.event_type = GROOVEPUTER_KEY_DOWN;
            close.alt = true;
            close.key = 'h';
            assert(help.handleEvent(close) && !help.isVisible());
        }
    }
    std::printf("PASS Help 240x135 frames=%u section_jumps=%u\n", frames, sections);
}
