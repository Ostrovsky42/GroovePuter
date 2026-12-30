// Exercise real PERFORM > INPUT navigation and 240x135 text with and without TILT.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "tests/seqtrak_ui_screen.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/ui/pages/perform_page.h"
#ifdef GROOVEPUTER_TILT
#include "src/input/tilt_axis.h"
#include "src/midi/effect_layers.h"
#endif

SerialMock Serial;
SDMock SD;

int main() {
    MiniAcid engine(44100.0f, nullptr);
    MusicalEventRouter router;
    PerformanceKeyboard keyboard(router);
    Screen screen;
    screen.begin();
    PerformPage page(screen, engine, keyboard);
    page.onEnter(0);

    auto key = [&](int code) {
        UIEvent event{};
        event.event_type = GROOVEPUTER_KEY_DOWN;
        if (code == '\t') event.key = '\t';
        else event.scancode = static_cast<KeyScanCode>(code);
        assert(page.handleEvent(event));
    };
    auto expect = [&](const char* label, const char* value) {
        UI::showToast("", 0);
        screen.text.clear();
        page.drawContent(screen);
        const std::string pair = std::string(label) + "\n" + value + "\n";
        if (screen.text.find(pair) == std::string::npos) {
            std::fprintf(stderr, "Expected %s = %s in:\n%s", label, value, screen.text.c_str());
            std::abort();
        }
    };
    for (int i = 0; i < 5; ++i) key('\t');  // tools, then KEY -> INPUT
    for (int i = 0; i < PerformPage::kTiltRowFirst; ++i) key(GROOVEPUTER_DOWN);
#ifdef GROOVEPUTER_TILT
    using namespace GroovePuterTilt;
    expect("TILT TARGET", "ALL");
    assert(screen.text.find("TILT MIDI CC: A / B / DX / ALL") != std::string::npos);
    for (const auto target : {TiltTarget::A, TiltTarget::B, TiltTarget::Dx, TiltTarget::All}) {
        key(GROOVEPUTER_RIGHT);
        assert(gController.target() == target);
        expect("TILT TARGET", targetName(target));
    }
    for (const auto target : {TiltTarget::Dx, TiltTarget::B, TiltTarget::A, TiltTarget::All}) {
        key(GROOVEPUTER_LEFT);
        assert(gController.target() == target);
        expect("TILT TARGET", targetName(target));
    }
    assert(!gSaveRequested && !gZeroRequested && !gController.enabled());
    key(GROOVEPUTER_DOWN);
    key(GROOVEPUTER_DOWN);
    expect("TILT X", "CUTOFF +0 DEG");
    key(GROOVEPUTER_UP);
    key(GROOVEPUTER_UP);
    key(GROOVEPUTER_LEFT);
    key(GROOVEPUTER_DOWN);
    key(GROOVEPUTER_DOWN);
    expect("TILT TARGET", "DX");
    expect("TILT X", "CUTOFF +0 > --");
    GroovePuterMidi::publishLayerWireValue(0, 0, 45);
    GroovePuterMidi::publishLayerWireValue(1, 0, 0);
    GroovePuterMidi::publishLayerWireValue(2, 0, 127);
    expect("TILT X", "CUTOFF +0 > 127");
    auto advance = [&](const char* name, const char* value) {
        key(GROOVEPUTER_UP);
        key(GROOVEPUTER_UP);
        key(GROOVEPUTER_RIGHT);
        key(GROOVEPUTER_DOWN);
        key(GROOVEPUTER_DOWN);
        expect("TILT TARGET", name);
        expect("TILT X", value);
    };
    advance("ALL", "CUTOFF +0 DEG");
    advance("A", "CUTOFF +0 > 45");
    advance("B", "CUTOFF +0 > 0");
    advance("DX", "CUTOFF +0 > 127");
    key(GROOVEPUTER_DOWN);
    expect("TILT Y", "NONE +0 DEG");
    key(GROOVEPUTER_DOWN);
    key(GROOVEPUTER_DOWN);
    key(GROOVEPUTER_RIGHT);
    assert(gZeroRequested && gController.target() == TiltTarget::Dx && !gSaveRequested);
#else
    expect("TILT TARGET", "N/A");
    assert(screen.text.find("TILT: NOT IN THIS BUILD") != std::string::npos);
    key(GROOVEPUTER_LEFT);
    key(GROOVEPUTER_RIGHT);
    expect("TILT TARGET", "N/A");
    key(GROOVEPUTER_DOWN);
    key(GROOVEPUTER_DOWN);
    expect("TILT X", "N/A");
#endif
    std::puts("tilt_menu: all tests passed");
}
