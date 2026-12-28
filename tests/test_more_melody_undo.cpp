// MORE → MAKE MELODY and Alt+R share a runtime edit. Opening NOTES must not
// invalidate the receipt, but a later persistent edit must still invalidate it.
#include <cassert>
#include <cstring>
#include <filesystem>

#include "platform_sdl/scene_storage_sdl.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/performance_keyboard.h"
#include "src/state/scene_revision.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/workflow_mode.h"
#include "tests/seqtrak_ui_screen.h"

SerialMock Serial;
SDMock SD;

int main() {
  SD.setRoot(std::filesystem::current_path());
  Screen screen;
  screen.begin();
  auto check = [&](int voice, bool laterEdit, bool shortcut = false) {
    SceneStorageSdl storage;
    MiniAcid engine(44100.f, &storage);
    engine.init();
    engine.setSongMode(false);
    MusicalEventRouter router;
    PerformanceKeyboard keyboard(router);
    MiniAcidDisplay display(screen, engine, keyboard);
    display.dismissSplash();

    auto press = [&](KeyScanCode code, char key = 0, bool ctrl = false, bool alt = false) {
      if (code == GROOVEPUTER_TAB) SDL_Delay(260);  // synth tab debounce
      UIEvent event{};
      event.event_type = GROOVEPUTER_KEY_DOWN;
      event.scancode = code;
      event.key = key;
      event.ctrl = ctrl;
      event.alt = alt;
      display.handleEvent(event);
      screen.text.clear();
      display.update();
    };

    using Source = MiniAcid::SequencedSource;
    display.goToPage(voice == 0 ? WorkflowPages::kSynthA : WorkflowPages::kSynthB);
    display.update();
    assert(engine.currentSequencedSource(voice) == Source::Pattern);
    const SynthPattern before = engine.synthPatternForDisplay(voice);
    const auto revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;

    press(GROOVEPUTER_TAB, '\t');
    press(GROOVEPUTER_TAB, '\t');
    if (shortcut) {
      press(GROOVEPUTER_R, 'r', false, true);
      assert(screen.text.find("MELODY <- STEPS") != std::string::npos);
    } else {
      press(GROOVEPUTER_UP);  // wrap to MAKE MELODY
      press(GROOVEPUTER_RIGHT);
      assert(screen.text.find("MELODY MADE") != std::string::npos);
    }
    assert(engine.currentSequencedSource(voice) == Source::Phrase);
    press(GROOVEPUTER_TAB, '\t');
    if (laterEdit) GroovePuterState::markSceneMutated();
    press(KeyScanCode{}, 'z', true);
    if (laterEdit) {
      assert(screen.text.find("UNDO: EXPIRED") != std::string::npos);
      assert(engine.currentSequencedSource(voice) == Source::Phrase);
      assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revision + 1);
      return;
    }
    assert(screen.text.find("UNDO: MATERIAL") != std::string::npos);
    assert(engine.currentSequencedSource(voice) == Source::Pattern);
    assert(std::memcmp(&before, &engine.synthPatternForDisplay(voice), sizeof(before)) == 0);
    assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revision);
  };
  check(0, false);
  check(1, false);
  check(0, true);
  check(1, false, true);
}
