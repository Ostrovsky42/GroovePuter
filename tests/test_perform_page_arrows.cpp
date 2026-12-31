// PERFORM page: the Cardputer arrow keycaps (; , . /) deliver only the arrow scancode since #465,
// so the live scale selection must also answer to LEFT/RIGHT, not just to the printed characters.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/midi_pattern_startup_routes.h"
#include "src/output/output_ownership.h"
#include "src/ui/pages/perform_page.h"
#include "src/ui/ui_common.h"

SerialMock Serial;
SDMock SD;

namespace {
class NullGfx : public IGfx {
 public:
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  std::string text;
  void drawText(int, int, const char* value) override { text += value; text += '\n'; }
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
  int textWidth(const char* t) const override { return t ? static_cast<int>(std::strlen(t)) * 6 : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

UIEvent arrow(KeyScanCode code) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.scancode = code;  // key stays 0: the character is suppressed centrally
  return e;
}
}  // namespace

int main() {
  MiniAcid engine(44100.0f, nullptr);
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  NullGfx gfx;
  PerformPage page(gfx, engine, keyboard);
  page.onEnter(0);

  const PerformanceScale start = keyboard.scale();
  UIEvent right = arrow(GROOVEPUTER_RIGHT);
  assert(page.handleEvent(right));
  assert(keyboard.scale() != start);
  UIEvent left = arrow(GROOVEPUTER_LEFT);
  assert(page.handleEvent(left));
  assert(keyboard.scale() == start);

  // The printed-character path still works (desktop keyboard) and does not double-step.
  UIEvent comma{};
  comma.event_type = GROOVEPUTER_KEY_DOWN;
  comma.key = '.';
  assert(page.handleEvent(comma));
  assert(keyboard.scale() != start);

  // Modified arrows are not scale steps (Fn / Alt / Ctrl combinations belong to global shortcuts).
  UIEvent alt = arrow(GROOVEPUTER_LEFT);
  alt.alt = true;
  const PerformanceScale before = keyboard.scale();
  (void)page.handleEvent(alt);
  assert(keyboard.scale() == before);

  // PERFORM > KEY shows the real octave controls and both limits on the device.
  auto tab = arrow(GROOVEPUTER_TAB);
  auto down = arrow(GROOVEPUTER_DOWN);
  assert(page.handleEvent(tab));
  assert(page.handleEvent(down));
  assert(page.handleEvent(down));
  gfx.text.clear();
  page.draw(gfx);
  assert(gfx.text.find("LEFT/RIGHT  OCTAVE -2..+2") != std::string::npos);
  for (int i = 0; i < 3; ++i) assert(page.handleEvent(right));
  assert(keyboard.octaveShift() == 2);
  for (int i = 0; i < 5; ++i) assert(page.handleEvent(left));
  assert(keyboard.octaveShift() == -2);
  for (int i = 0; i < 2; ++i) assert(page.handleEvent(right));
  auto escape = arrow(GROOVEPUTER_ESCAPE);
  assert(page.handleEvent(escape));

  // The target toast and live header must agree with the startup output lanes.
  using namespace GroovePuterMidi;
  using namespace GroovePuterOutput;
  for (auto track : {Track::SynthA, Track::SynthB, Track::Drums}) setMode(track, Mode::Midi);
  auto check = [&](MidiDeviceProfile profile, const char* a, const char* b,
                   const char* dx, const char* drums) {
    auto settings = makeDefaultMidiOutputSettings(profile);
    settings.enabled = settings.liveEnabled = true;
    publishMidiPatternStartupRoutes(settings);
    keyboard.setTarget(MusicalEventTarget::Drums);
    for (const auto* expected : {a, b, dx, drums}) {
      UIEvent cycle{};
      cycle.event_type = GROOVEPUTER_KEY_DOWN;
      cycle.key = '\\';
      assert(page.handleEvent(cycle));
      gfx.text.clear();
      page.draw(gfx);
      assert(gfx.text.find(std::string(expected) + "\n") != std::string::npos);
      gfx.text.clear();
      UI::drawToast(gfx);
      assert(gfx.text == std::string("TARGET: ") + keyboard.targetName() + " [" + expected + "]\n");
    }
  };
  check(MidiDeviceProfile::Reaper, "MIDI CH2", "MIDI CH4", "MIDI CH3", "MIDI CH1");
  check(MidiDeviceProfile::SeqtrakNative, "MIDI CH8", "MIDI CH9", "MIDI CH10", "MIDI CH1-7");
  check(MidiDeviceProfile::RolandP6, "MIDI CH4", "MIDI CH3", "MIDI CH4", "MIDI CH11");
  check(MidiDeviceProfile::GenericMidi, "MIDI CH1", "MIDI CH2", "MIDI CH3", "MIDI OFF");
  std::puts("PERFORM live scale answers to the arrow keys: PASS");
  return 0;
}
