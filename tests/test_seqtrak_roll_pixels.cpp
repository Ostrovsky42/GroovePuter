// Reuse the same synthetic device and SDL surface as the integration test.
#define main seqtrakDeviceIntegrationMain
#include "test_seqtrak_device_ui.cpp"
#undef main

#include <vector>
#include "src/ui/components/seqtrak_roll_layout.h"

static std::vector<uint32_t> readFrame() {
  auto* renderer = SDL_GetRenderer(SDL_GetWindowFromID(1));
  assert(renderer && SDL_GetRenderTarget(renderer));
  std::vector<uint32_t> pixels(240 * 135);
  assert(SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888,
                              pixels.data(), 240 * sizeof(uint32_t)) == 0);
  return pixels;
}

int main() {
  Screen gfx;
  gfx.begin();
  auto temporary = (std::filesystem::temp_directory_path() / "gp-roll-pixels-XXXXXX").string();
  const auto* root = mkdtemp(temporary.data());
  assert(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  assert(PatternPagingService::setProjectName("test"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100, &storage};
  engine.init();
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.setAudioGuard(guard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kSynthA);
  GroovePuterMidi::midiDeviceProfileRuntime().applyProfile(
      GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  UIEvent shortcut{};
  shortcut.event_type = GROOVEPUTER_KEY_DOWN;
  shortcut.alt = true;
  shortcut.key = 't';
  assert(display.handleEvent(shortcut));
  auto& editor = seqtrak::editor();
  auto& reader = seqtrak::deviceReader();
  Device device;
  for (unsigned now = 0; !reader.view() && now < 500; ++now) {
    reader.service(now, 1, true, true, true, [&](Packet p) { return device.send(p); });
    device.deliver(reader, now);
    editor.tick(false);
  }
  assert(reader.view());
  editor.tick(false);
  UIEvent zoom{};
  zoom.event_type = GROOVEPUTER_KEY_DOWN;
  zoom.key = 'j';
  std::vector<std::vector<uint32_t>> frames;
  for (int mode = 0; mode < 3; ++mode) {
    gfx.text.clear();
    display.update();
    frames.push_back(readFrame());
    assert(gfx.text.find(mode == 0 ? "Z1 B1/1" :
                         mode == 1 ? "Z2 B1/1" : "Z4 B1/1") != std::string::npos);
    assert(display.handleEvent(zoom));
  }
  // A longer viewport shortens the visible bar in pixels. It must affect the
  // final framebuffer, not merely text recorded before later drawing.
  assert(frames[0] != frames[1] && frames[1] != frames[2]);
  assert(editor.rollZoomBars() == 1);

  // Scale-Fold (M) on a non-chromatic scale changes the keyboard strip/rows in pixels.
  engine.sceneManager().currentScene().generatorParams.scale =
      static_cast<ScaleType>(GroovePuterRhythm::kScalePentatonicMinor);
  gfx.text.clear();
  display.update();
  const auto baseRoll = readFrame();
  UIEvent keyLock{};
  keyLock.event_type = GROOVEPUTER_KEY_DOWN;
  keyLock.key = 'm';
  assert(display.handleEvent(keyLock));
  gfx.text.clear();
  display.update();
  const auto foldedFrame = readFrame();
  assert(gfx.text.find("KEY") != std::string::npos);
  assert(foldedFrame != baseRoll);
  assert(display.handleEvent(keyLock));

  // Playhead draws in the ruler row (y=14..17) during PLAY without overwriting notes.
  gfx.text.clear();
  display.update();
  const auto stoppedFrame = readFrame();
  engine.start();
  gfx.text.clear();
  display.update();
  const auto playFrame = readFrame();
  assert(playFrame != stoppedFrame);
  bool rulerChanged = false;
  for (int y = 14; y < 18 && !rulerChanged; ++y) {
    for (int x = SeqtrakRollLayout::kGridX; x < SeqtrakRollLayout::kScreenWidth; ++x) {
      if (playFrame[y * 240 + x] != stoppedFrame[y * 240 + x]) {
        rulerChanged = true;
        break;
      }
    }
  }
  assert(rulerChanged);
  bool gridPlayheadChanged = false;
  for (int y = SeqtrakRollLayout::kGridY; y < 120 && !gridPlayheadChanged; ++y) {
    if (playFrame[y * 240 + SeqtrakRollLayout::kGridX] !=
        stoppedFrame[y * 240 + SeqtrakRollLayout::kGridX]) {
      gridPlayheadChanged = true;
    }
  }
  assert(gridPlayheadChanged);
  UIEvent holdH{};
  holdH.event_type = GROOVEPUTER_KEY_DOWN;
  holdH.key = 'h';
  assert(display.handleEvent(holdH));
  gfx.text.clear();
  display.update();
  assert(gfx.text.find("STOP FIRST") == std::string::npos);
  engine.stop();

  // Hold-H hint overlay renders on top of full-screen Roll when active.
  UI::setHintOverlayActive(true);
  gfx.text.clear();
  display.update();
  const auto hintFrame = readFrame();
  assert(gfx.text.find("C-C/V BAR") != std::string::npos);
  assert(hintFrame != stoppedFrame);
  UI::setHintOverlayActive(false);

  // System toast renders on top of full-screen Roll.
  UI::showToast("ROLL TOAST", 1500);
  gfx.text.clear();
  display.update();
  const auto toastFrame = readFrame();
  assert(gfx.text.find("ROLL TOAST") != std::string::npos);
  assert(toastFrame != stoppedFrame);

  editor.close();
  std::puts("SEQTRAK roll final-frame pixels PASS");
}
