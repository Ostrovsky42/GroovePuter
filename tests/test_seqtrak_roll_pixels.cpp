// Reuse the same synthetic device and SDL surface as the integration test.
#define main seqtrakDeviceIntegrationMain
#include "test_seqtrak_device_ui.cpp"
#undef main

#include <vector>
#include "src/ui/components/seqtrak_roll_layout.h"

// Note details sit above the shared transport strip.
static bool footerRowsDiffer(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
  for (int y = 94; y < 109; ++y)
    for (int x = 0; x < 240; ++x)
      if (a[y * 240 + x] != b[y * 240 + x]) return true;
  return false;
}

// Writes an ARGB frame as an 8-bit RGB PNG (stored deflate blocks, no compression).
static void writePng(const std::filesystem::path& path, const std::vector<uint32_t>& frame) {
  auto crc32 = [](const std::vector<uint8_t>& data) {
    uint32_t crc = 0xffffffffu;
    for (uint8_t byte : data) {
      crc ^= byte;
      for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xffffffffu;
  };
  auto be32 = [](std::vector<uint8_t>& out, uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(v >> shift));
  };
  auto chunk = [&](std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& body) {
    be32(out, uint32_t(body.size()));
    std::vector<uint8_t> typed(type, type + 4);
    typed.insert(typed.end(), body.begin(), body.end());
    out.insert(out.end(), typed.begin(), typed.end());
    be32(out, crc32(typed));
  };
  const uint32_t width = 240, height = 135;
  std::vector<uint8_t> raw;
  for (uint32_t y = 0; y < height; ++y) {
    raw.push_back(0);  // filter: none
    for (uint32_t x = 0; x < width; ++x) {
      const uint32_t px = frame[y * width + x];
      raw.push_back(uint8_t(px >> 16));
      raw.push_back(uint8_t(px >> 8));
      raw.push_back(uint8_t(px));
    }
  }
  std::vector<uint8_t> z{0x78, 0x01};
  for (size_t pos = 0; pos < raw.size() || pos == 0;) {
    const size_t len = std::min<size_t>(65535, raw.size() - pos);
    const bool last = pos + len == raw.size();
    z.push_back(last ? 1 : 0);
    z.push_back(uint8_t(len)); z.push_back(uint8_t(len >> 8));
    z.push_back(uint8_t(~len)); z.push_back(uint8_t(~len >> 8));
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + len);
    pos += len;
    if (last) break;
  }
  uint32_t a = 1, b = 0;
  for (uint8_t byte : raw) { a = (a + byte) % 65521; b = (b + a) % 65521; }
  be32(z, (b << 16) | a);
  std::vector<uint8_t> out{0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
  std::vector<uint8_t> ihdr;
  be32(ihdr, width); be32(ihdr, height);
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
  chunk(out, "IHDR", ihdr);
  chunk(out, "IDAT", z);
  chunk(out, "IEND", {});
  std::filesystem::create_directories(path.parent_path());
  std::FILE* file = std::fopen(path.string().c_str(), "wb");
  assert(file);
  assert(std::fwrite(out.data(), 1, out.size(), file) == out.size());
  std::fclose(file);
}

static std::vector<uint32_t> readFrame() {
  auto* renderer = SDL_GetRenderer(SDL_GetWindowFromID(1));
  assert(renderer && SDL_GetRenderTarget(renderer));
  std::vector<uint32_t> pixels(240 * 135);
  assert(SDL_RenderReadPixels(renderer, nullptr, SDL_PIXELFORMAT_ARGB8888,
                              pixels.data(), 240 * sizeof(uint32_t)) == 0);
  return pixels;
}

int main() {
  // Absolute: main() changes the working directory to a temporary folder below.
  const auto shots = std::filesystem::absolute("build/shots");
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

  // Playhead draws in the ruler row (y=26..33) during PLAY without overwriting notes.
  gfx.text.clear();
  display.update();
  const auto stoppedFrame = readFrame();
  engine.start();
  gfx.text.clear();
  display.update();
  const auto playFrame = readFrame();
  assert(playFrame != stoppedFrame);
  bool rulerChanged = false;
  for (int y = 26; y < 34 && !rulerChanged; ++y) {
    for (int x = 5; x < SeqtrakRollLayout::kScreenWidth; ++x) {
      if (playFrame[y * 240 + x] != stoppedFrame[y * 240 + x]) {
        rulerChanged = true;
        break;
      }
    }
  }
  assert(rulerChanged);
  bool gridPlayheadChanged = false;
  for (int y = 35; y < 90 && !gridPlayheadChanged; ++y) {
    if (playFrame[y * 240 + 5] !=
        stoppedFrame[y * 240 + 5]) {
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

  // Wait for the device read to settle: SYNC or READ ONLY would hide the new-note label and keys.
  unsigned settleNow = 1000;
  auto settled = [&]() {
    reader.service(settleNow++, 1, true, true, true, [&](Packet p) { return device.send(p); });
    device.deliver(reader, settleNow++);
    editor.tick(false);
    gfx.text.clear();
    display.update();
    return gfx.text.find("SYNC") == std::string::npos && gfx.text.find("READ ONLY") == std::string::npos;
  };
  for (unsigned i = 0; i < 4000 && !settled(); ++i) {}
  if (!settled()) {
    UIEvent readKey{};
    readKey.event_type = GROOVEPUTER_KEY_DOWN;
    readKey.key = 'r';
    display.handleEvent(readKey);
    for (unsigned i = 0; i < 4000 && !settled(); ++i) {}
  }
  assert(settled());

  // No toast or hint covers the footer for the checks below.
  UI::showToast("", 0);
  UI::setHintOverlayActive(false);
  UIEvent right{};
  right.event_type = GROOVEPUTER_KEY_DOWN;
  right.scancode = GROOVEPUTER_RIGHT;
  UIEvent left = right;
  left.scancode = GROOVEPUTER_LEFT;
  UIEvent cycle{};
  cycle.event_type = GROOVEPUTER_APPLICATION_EVENT;
  cycle.app_event_type = GROOVEPUTER_APP_EVENT_CYCLE_GRID;

  // Aa on an empty step changes the footer label (1/16 -> 1/8). Moving off clears the notice.
  for (int i = 0; i < 40 && editor.focusIndex() >= 0; ++i) display.handleEvent(right);
  assert(editor.focusIndex() < 0);
  gfx.text.clear();
  display.update();
  const auto sixteenthFrame = readFrame();
  assert(gfx.text.find("NEW 1/16") != std::string::npos);
  assert(display.handleEvent(cycle));
  display.handleEvent(right);
  display.handleEvent(left);
  assert(editor.focusIndex() < 0);
  gfx.text.clear();
  display.update();
  const auto eighthFrame = readFrame();
  assert(gfx.text.find("NEW 1/8") != std::string::npos);
  assert(gfx.text.find("NEW NOTE") == std::string::npos);
  assert(footerRowsDiffer(sixteenthFrame, eighthFrame));
  writePng(shots / "roll-empty-step-new-1-8.png", eighthFrame);

  // Alt+E keeps the note and velocity visible above the field strip.
  UIEvent altE{};
  altE.event_type = GROOVEPUTER_KEY_DOWN;
  altE.alt = true;
  altE.key = 'e';
  assert(display.handleEvent(altE));
  assert(editor.newNoteWindowOpen());
  gfx.text.clear();
  display.update();
  const auto windowFrame = readFrame();
  assert(gfx.text.find("NEW NOTE  ") != std::string::npos);
  assert(gfx.text.find("ENT INSERT  ESC CANCEL") != std::string::npos);
  writePng(shots / "roll-new-note-window.png", windowFrame);
  UIEvent down{};
  down.event_type = GROOVEPUTER_KEY_DOWN;
  down.scancode = GROOVEPUTER_DOWN;
  auto velocityBars = [&] {
    gfx.fills.clear();
    display.update();
    int count = 0;
    for (const auto& f : gfx.fills)
      if (f.w == 3 && f.y >= 80 && f.y + f.h == 89) ++count;
    return count;
  };
  assert(!velocityBars());
  assert(display.handleEvent(down));
  assert(!velocityBars());
  assert(display.handleEvent(down));
  assert(velocityBars() > 0);
  writePng(shots / "roll-insert-velocity.png", readFrame());
  UIEvent esc{};
  esc.event_type = GROOVEPUTER_KEY_DOWN;
  esc.key = 27;
  assert(display.handleEvent(esc));
  assert(!editor.newNoteWindowOpen());

  // END OF LOOP: the last step with a one-bar length has no room. Aa names the length to use.
  const int lastStep = int(editor.current()->steps) - 1;
  for (int i = 0; i < 80 && editor.focusStep() != lastStep; ++i) display.handleEvent(right);
  assert(editor.focusStep() == lastStep && editor.focusIndex() < 0);
  for (int i = 0; i < 6 && editor.newNoteGate() != 1920; ++i) display.handleEvent(cycle);
  assert(editor.newNoteGate() == 1920);
  UIEvent enter{};
  enter.event_type = GROOVEPUTER_KEY_DOWN;
  enter.key = '\n';
  assert(display.handleEvent(enter));
  gfx.text.clear();
  display.update();
  const auto endFrame = readFrame();
  assert(gfx.text.find("END OF LOOP: Aa LENGTH") != std::string::npos);
  writePng(shots / "roll-end-of-loop.png", endFrame);

  // Alt+Up/Down scroll is free: after the keys, redraws do not pull the view back.
  UIEvent altUp{};
  altUp.event_type = GROOVEPUTER_KEY_DOWN;
  altUp.alt = true;
  altUp.scancode = GROOVEPUTER_UP;
  const int lowBefore = editor.rollLowPitch();
  for (int i = 0; i < 5; ++i) assert(display.handleEvent(altUp));
  display.update();
  const int lowScrolled = editor.rollLowPitch();
  assert(lowScrolled != lowBefore);
  for (int i = 0; i < 5; ++i) display.update();
  assert(editor.rollLowPitch() == lowScrolled);

  // Key repeat for Alt+Up/Down: on the plain Roll only; a modal window refuses it.
  assert(display.repeatsAltVertical());
  assert(display.handleEvent(altE));
  assert(editor.newNoteWindowOpen());
  assert(!display.repeatsAltVertical());
  assert(display.handleEvent(esc));
  assert(display.repeatsAltVertical());

  editor.close();
  std::puts("SEQTRAK roll final-frame pixels PASS");
}
