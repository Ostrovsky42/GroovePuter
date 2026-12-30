// The HUB uses the editor's DX bank, including the same two-bar boundary.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "tests/seqtrak_ui_screen.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

int main() {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(120);
  auto& scene = engine.sceneManager().currentScene();
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay ui(screen, engine, keyboard);
  ui.dismissSplash();
  ui.goToPage(WorkflowPages::kPattern);
  auto press = [&](char key, KeyScanCode scan = GROOVEPUTER_NO_SCANCODE, bool ctrl = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    e.scancode = scan;
    e.ctrl = ctrl;
    assert(ui.handleEvent(e));
  };
  const auto a = engine.current303PatternIndex(0), b = engine.current303PatternIndex(1);
  const int drum = engine.currentDrumPatternIndex();
  const auto mask = engine.liveControlActiveMask();
  press(0, GROOVEPUTER_DOWN);
  press(0, GROOVEPUTER_DOWN); // DX
  for (int bank = 0; bank < 2; ++bank) {
    for (int i = 0; i < 8; ++i) {
      press("qwertyui"[i]);
      assert(scene.dx.selected == bank * 8 + i);
    }
    press('b');
  }
  press(0, GROOVEPUTER_W);
  assert(scene.dx.selected == 1);
  press('2', GROOVEPUTER_NO_SCANCODE, true);
  assert(scene.dx.selected == 9);
  press('1', GROOVEPUTER_NO_SCANCODE, true);
  assert(scene.dx.selected == 1);
  assert(engine.liveControlActiveMask() == mask);
  press('3');
  assert(scene.dx.muted);
  press('3');
  assert(!scene.dx.muted && engine.liveControlActiveMask() == mask);
  // A slot switch retains the pair when possible, and drops it at bank end.
  assert(engine.togglePairPlay(2) == MiniAcid::PairPlayResult::Started);
  press('e');
  assert(scene.dx.selected == 2 && engine.pairPlayActive(2));
  press('i');
  assert(scene.dx.selected == 7 && !engine.pairPlayActive(2));
  press('q');
  engine.start();
  auto render = [&] {
    int16_t pcm[256]{};
    engine.generateAudioBuffer(pcm, 256);
  };
  render();
  assert(engine.dxPlayingPattern() == 1);
  press('t');
  assert(scene.dx.selected == 4 && engine.dxPlayingPattern() == 1);
  for (int frame = 0; frame < 2 * SAMPLE_RATE; frame += 256) render();
  assert(engine.dxPlayingPattern() == 5);
  engine.stop();
  assert(engine.current303PatternIndex(0) == a && engine.current303PatternIndex(1) == b);
  assert(engine.currentDrumPatternIndex() == drum && engine.liveControlActiveMask() == mask);
  press('\r');
  assert(ui.dxEditorVisible() && scene.dx.selected == 4);
  std::puts("DX HUB slots, banks, mute, pair and bar change PASS");
}
