#include <array>
#include <cassert>
#include <cstdio>
#include <vector>
#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_ui_screen.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/ui/seqtrak_studio.h"

SerialMock Serial;
SDMock SD;

int main() {
  using namespace seqtrak;
  Screen gfx;
  SceneStorageSdl storage;
  MiniAcid engine{44100, &storage};
  engine.init();
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  GroovePuterMidi::midiDeviceProfileRuntime().applyProfile(
      GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  Studio hub;
  hub.openView(StudioView::Hub, engine, guard, 0);
  assert(hub.hubOpen());
  auto& midi = quickMidi();
  std::vector<std::array<uint8_t, 3>> sent;
  auto drain = [&](bool ready) {
    midi.service(100, ready, false, false,
                 [](uint8_t, uint8_t, uint8_t) { return true; },
                 [](uint8_t, uint8_t, uint8_t) { return true; },
                 [&](uint8_t ch, uint8_t cc, uint8_t value) {
                   sent.push_back({ch, cc, value}); return true;
                 });
    hub.tick(engine, false, 100);
  };
  auto draw = [&]() { gfx.text.clear(); hub.drawHub(gfx); };
  auto key = [&](char k, KeyScanCode sc = KeyScanCode(0), bool repeat = false) {
    UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = k; e.scancode = sc; e.repeat = repeat;
    assert(hub.handleHub(e, engine, guard, 0));
  };
  drain(true);
  draw(); assert(gfx.text.find("--\n--\n") != std::string::npos);
  assert(gfx.text.find("--\n--\n") == gfx.text.rfind("--\n--\n"));
  assert(std::string(UI::publishedShellInfoLeft()) == "NO CC DATA");
  key(0, GROOVEPUTER_RIGHT);
  draw(); assert(gfx.text.find("SET V105? PRESS AGAIN") != std::string::npos);
  key(0, GROOVEPUTER_RIGHT, true);
  drain(true); assert(sent.empty());
  key(0, GROOVEPUTER_RIGHT);
  drain(true);
  assert(sent.size() == 1 && sent.back() == (std::array<uint8_t,3>{7,7,105}));
  draw(); assert(gfx.text.find("--\n105\n") != std::string::npos);
  assert(std::string(UI::publishedShellInfoLeft()) == "VOL REQUESTED");
  key(0, GROOVEPUTER_RIGHT); drain(true);
  assert(sent.back() == (std::array<uint8_t,3>{7,7,110}));
  key('m'); drain(true); assert(sent.size() == 2);
  key('m'); drain(true);
  assert(sent.size() == 3 && sent.back() == (std::array<uint8_t,3>{7,23,127}));
  draw(); assert(gfx.text.find("ON\n110\n") != std::string::npos);
  key(0, GROOVEPUTER_DOWN);
  key(0, GROOVEPUTER_LEFT);
  key(0, GROOVEPUTER_UP);
  key(0, GROOVEPUTER_DOWN);
  draw(); assert(gfx.text.find("--\n--\n") != std::string::npos);
  key(0, GROOVEPUTER_LEFT);
  draw(); assert(gfx.text.find("SET V95? PRESS AGAIN") != std::string::npos);
  drain(true); assert(sent.size() == 3);
  // Backpressure must not publish a rejected value, nor replace a pending CC.
  for (unsigned i = 0; i < QuickMidi::kCcSlots; ++i)
    midi.requestCc(0, uint8_t(40 + i), 80);
  key(0, GROOVEPUTER_LEFT);
  draw(); assert(gfx.text.find("BUSY") != std::string::npos);
  key('m'); key('m');
  draw(); assert(gfx.text.find("BUSY") != std::string::npos);
  drain(true); assert(sent.size() == 3 + QuickMidi::kCcSlots);
  for (unsigned i = 0; i < QuickMidi::kCcSlots; ++i)
    assert(sent[3+i] == (std::array<uint8_t,3>{0, uint8_t(40+i), 80}));
  key(0, GROOVEPUTER_LEFT);
  draw(); assert(gfx.text.find("SET V95? PRESS AGAIN") != std::string::npos);
  key('m');
  draw(); assert(gfx.text.find("SET MUTE ON? AGAIN") != std::string::npos);
  key('m'); drain(true);
  assert(sent.back() == (std::array<uint8_t,3>{8,23,127}));
  for (unsigned i = 0; i < QuickMidi::kCcSlots; ++i)
    assert(midi.requestCc(0, uint8_t(40 + i), 81));
  key('m');  // a rejected second toggle must leave the known value intact
  draw(); assert(gfx.text.find("BUSY") != std::string::npos);
  drain(true);
  key('m'); drain(true);
  assert(sent.back() == (std::array<uint8_t,3>{8,23,0}));
  drain(false);
  key(0, GROOVEPUTER_LEFT);
  draw(); assert(gfx.text.find("NO USB") != std::string::npos);
  hub.closeAll();
  std::puts("SEQTRAK HUB unknown state PASS");
  return 0;
}
