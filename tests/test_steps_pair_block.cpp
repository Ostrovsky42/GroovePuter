// Local STEPS transfer through the real A/B/DX sequencer key handlers.
// Set STEPS_CAPTURE to an existing directory to save 240x135 SDL frames.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "tests/seqtrak_ui_screen.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/pages/pattern_edit_page.h"
#include "src/ui/ui_common.h"
#include "src/ui/arrangement_style.h"

SerialMock Serial;
SDMock SD;

namespace {
template<class T> bool same(const T& a, const T& b) {
  return std::memcmp(&a, &b, sizeof(T)) == 0;
}

void transfer(Screen& screen, int voice, bool play, VisualStyle style) {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  auto& manager = engine.sceneManager();
  auto& scene = manager.currentScene();
  scene.dx = {};
  for (int slot = 0; slot < 2; ++slot) {
    for (int i = 0; i < 16; ++i) {
      const int pitch = (slot ? 40 : 60) + i;
      if (voice == 2) {
        scene.dx.patterns[slot].steps[i] = {
            uint8_t(i == 6 ? 0 : pitch), uint8_t(70 + i), uint8_t(9 + i)};
      } else {
        auto& s = manager.editSynthPattern(voice, slot).steps[i];
        s = {};
        s.note = i == 6 ? -1 : i == 2 ? -2 : pitch;
        s.velocity = 70 + i;
        s.accent = i % 2;
        s.slide = i % 3 == 0;
        s.timing = i - 7;
        s.probability = 80 + i;
        s.ghost = i == 9;
        s.fx = i == 12 ? 1 : 0;
        s.fxParam = i == 12 ? 3 : 0;
      }
    }
  }
  if (play) {
    auto saved = manager.dumpCurrentScene();
    assert(manager.loadScene(saved));
  }
  SynthSequencerPage page(screen, engine, {}, voice);
  page.setBoundaries({0, 0, 240, 135});
  page.onEnter(0);
  page.setContext(0);
  auto& grid = *page.patternPage();
  auto key = [&](char ch, KeyScanCode scan, bool ctrl = false, bool alt = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = ch;
    e.scancode = scan;
    e.ctrl = ctrl;
    e.alt = alt;
    UI::showToast("", 0);
    assert(page.handleEvent(e));
  };
  auto frame = [&](const char* stage) {
    UI::currentStyle = style;
    screen.clear(UI::arrangementStyle().background);
    screen.text.clear();
    screen.fills.clear();
    screen.outlines.clear();
    screen.boxes.clear();
    UI::UiShellFrameModel shell{};
    UI::beginShellFrameModel(shell);
    page.tick();
    page.draw(screen);
    UI::endShellFrameModel();
    using C = UI::UiStatusContext;
    UI::drawStatusChrome(screen, UI::captureUiStatusSnapshot(
        engine, voice == 2 ? C::Dx : voice == 1 ? C::SynthB : C::SynthA));
    UI::drawShellFooter(screen, shell.footer);
    UI::drawPerformanceHud(screen, engine, false, shell.feelOverlay);
    UI::drawToast(screen);
    if (const char* dir = std::getenv("STEPS_CAPTURE")) {
      std::string path = std::string(dir) + "/" + (style == VisualStyle::MINIMAL ? "clean-" : "cyber-")
                          + (play ? "play-" : "stop-")
                          + (voice == 2 ? "dx-" : voice ? "b-" : "a-") + stage + ".bmp";
      screen.capture(path);
    }
  };
  key('l', GROOVEPUTER_L);
  assert(grid.pairView());
  if (play) {
    engine.start();
    assert(engine.advanceStartPhase(4) == 4);
    int16_t buffer[64]{};
    engine.generateAudioBuffer(buffer, 64);
    assert(engine.currentStep() == 4);
  }
  auto run = [&](auto& source, auto& target) {
    const auto before = source, occupied = target;
    auto unchanged = [&] { assert(same(before, source) && same(occupied, target)); };
    const auto rev = GroovePuterState::sceneRevisionSnapshot().currentRevision;
    frame("0-before");
    key('a', GROOVEPUTER_A, true);
    frame("1-select");
    assert(screen.text.find("SELECT 16 STEPS") != std::string::npos);
    bool fullFrame = false;
    for (const auto& box : screen.outlines)
      fullFrame |= box.x == 2 && box.y == 33 && box.w == 235 && box.h == 36;
    assert(fullFrame);
    key('c', GROOVEPUTER_C, true);
    frame("2-copy");
    assert(screen.text.find("COPY 16 STEPS") != std::string::npos);
    unchanged();
    key(0, GROOVEPUTER_DOWN);
    frame("3-preview");
    assert(screen.text.find("PASTE 16 STEPS") != std::string::npos);
    assert(screen.text.find(voice == 2 ? "DX A2" : "1A2") != std::string::npos);
    int destinationDashes = 0;
    for (const auto& mark : screen.fills)
      if (mark.y == 71 && mark.h == 1 && mark.w == 2) ++destinationDashes;
    assert(destinationDashes > 30);
    unchanged();
    assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == rev);
    assert(grid.cursorOnNextSlot());
    assert(grid.hasSelection() && grid.isStepSelected(0) && grid.isStepSelected(15));
    key('v', GROOVEPUTER_V, true);
    frame("4-paste");
    assert(screen.text.find(voice == 2 ? "STEPS DX A2" : "STEPS 1A2") != std::string::npos);
    assert(!grid.hasSelection() && same(before, source) && same(before, target));
    assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == rev + 1);
    UIEvent undo{};
    undo.event_type = GROOVEPUTER_APPLICATION_EVENT;
    undo.app_event_type = GROOVEPUTER_APP_EVENT_UNDO;
    assert(page.handleEvent(undo));
    unchanged();

    // The reverse gesture and Esc must leave both slots intact.
    auto block = [&] { key('a', GROOVEPUTER_A, true); key('c', GROOVEPUTER_C, true); };
    auto esc = [&] { key(27, GROOVEPUTER_ESCAPE); };
    auto paste = [&] { key('v', GROOVEPUTER_V, true); };
    block();
    key(0, GROOVEPUTER_UP);
    assert(grid.hasSelection() && !grid.cursorOnNextSlot());
    frame("5-reverse");
    key('e', GROOVEPUTER_E, false, true);
    assert(grid.stepSettingsOpen());
    frame("5-settings");
    assert(screen.text.find("CTRL+V") == std::string::npos);
    esc();
    assert(!grid.stepSettingsOpen() && grid.hasSelection());
    esc();
    assert(!grid.hasSelection());
    unchanged();
    key(0, GROOVEPUTER_DOWN);
    assert(grid.cursorOnNextSlot());
    block();
    key(0, GROOVEPUTER_UP);
    paste();
    assert(same(occupied, source) && same(occupied, target));
    assert(page.handleEvent(undo));
    unchanged();

    // An identical paste must not replace the last Undo/Redo receipt.
    const auto prior = GroovePuterState::sceneRevisionSnapshot().currentRevision;
    block();
    paste();
    unchanged();
    assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == prior);
    assert(GroovePuterUndo::undoOwner().nextIsRedo());

    // Backwards 3x1 frame in the bottom row moves to the next slot's top.
    key(0, GROOVEPUTER_LEFT, true);
    key(0, GROOVEPUTER_LEFT, true);
    key('c', GROOVEPUTER_C, true);
    key(0, GROOVEPUTER_DOWN);
    key(0, GROOVEPUTER_LEFT);
    assert(grid.cursorOnNextSlot() && grid.activePatternStep() == 4);
    frame("6-partial");
    unchanged();
    paste();
    auto expected = occupied;
    for (int i = 0; i < 3; ++i) expected.steps[4+i] = before.steps[13+i];
    assert(same(before, source) && same(expected, target));
    assert(page.handleEvent(undo));
    unchanged();

    // Resizing the destination cannot silently replace unselected cells.
    key(0, GROOVEPUTER_RIGHT, true);
    paste();
    assert(grid.hasSelection());
    unchanged();
    esc();
    key(0, GROOVEPUTER_LEFT);

    // With the frame dismissed, reject a 3-column paste at column 8 in full.
    for (int i = 0; i < 3; ++i) key(0, GROOVEPUTER_RIGHT);
    paste();
    unchanged();
    screen.text.clear();
    UI::drawToast(screen);
    assert(screen.text.find("DOES NOT FIT") != std::string::npos);

    if (play) {
      // Render across the pair boundary. Playback must neither move the frame
      // nor redirect a copy to the sounding slot.
      block();
      key(0, GROOVEPUTER_UP);
      int16_t buffer[128]{};
      for (int i = 0; i < 2000 && grid.playheadPair() != 1; ++i)
        engine.generateAudioBuffer(buffer, 128);
      assert(grid.playheadPair() == 1 && engine.currentStep() == 0);
      assert(!grid.cursorOnNextSlot() && grid.hasSelection());
      frame("6-boundary");
      key('c', GROOVEPUTER_C, true);
      key(0, GROOVEPUTER_DOWN);
      paste();
      assert(same(source, before) && same(target, before));
      assert(page.handleEvent(undo));
      unchanged();
    }

    // Choosing W explicitly from the lower half must target W, never E.
    key('w', GROOVEPUTER_W);
    assert(grid.editPatternIndex() == 1);
    key('i', GROOVEPUTER_I);
    assert(grid.editPatternIndex() == 7 && !grid.nextSlotAvailable());
    block();
    key(0, GROOVEPUTER_DOWN);
    assert(grid.hasSelection() && !grid.cursorOnNextSlot() && grid.editPatternIndex() == 7);
    assert(grid.isStepSelected(0) && grid.isStepSelected(15));
    screen.text.clear();
    UI::drawToast(screen);
    assert(screen.text.find("NO NEXT SLOT") != std::string::npos);
    frame("7-last");
    page.onExit();
    assert(!grid.hasSelection());
    unchanged();
    std::printf("STEPS %s %s %s full=16/16 partial=3/3 reverse=16/16 undo=exact\n",
                voice == 2 ? "DX" : voice ? "B" : "A", play ? "PLAY+reload" : "STOP",
                style == VisualStyle::MINIMAL ? "CLEAN" : "CYBER");
  };
  if (voice == 2) run(scene.dx.patterns[0], scene.dx.patterns[1]);
  else run(manager.editSynthPattern(voice, 0), manager.editSynthPattern(voice, 1));
  if (play) engine.stop();
}
}  // namespace

int main() {
  Screen screen;
  screen.begin();
  for (int voice = 0; voice < 3; ++voice)
    for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC})
      for (bool play : {false, true}) transfer(screen, voice, play, style);
}
