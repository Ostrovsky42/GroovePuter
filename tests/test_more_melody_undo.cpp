// MORE → MAKE MELODY and Alt+R share a runtime edit. Opening NOTES must not
// invalidate the receipt, but a later persistent edit must still invalidate it.
#include <cassert>
#include <cstring>
#include <filesystem>

#include "platform_sdl/scene_storage_sdl.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/performance_keyboard.h"
#include "src/phrase/runtime_phrase_edit.h"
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
  enum class Scenario { Make, LaterEdit, Shortcut, HiddenDraft };
  auto check = [&](int voice, Scenario scenario) {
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

    PhraseRuntime::RuntimeSynthEventBuffer draft{};
    if (scenario == Scenario::HiddenDraft) {
      press(KeyScanCode{}, 'n', false, true);
      press(KeyScanCode{}, '\n');
      draft = engine.currentPhraseBuffer(voice);
      assert(draft.count == 1);
      press(GROOVEPUTER_R, 'r', false, true);
      assert(engine.hasUnsavedWorkingMelody(voice));
    }

    press(GROOVEPUTER_TAB, '\t');
    press(GROOVEPUTER_TAB, '\t');
    if (scenario == Scenario::Shortcut) {
      press(GROOVEPUTER_R, 'r', false, true);
      assert(screen.text.find("MELODY <- STEPS") != std::string::npos);
    } else {
      press(GROOVEPUTER_UP);  // wrap to MAKE MELODY
      press(GROOVEPUTER_RIGHT);
      if (scenario == Scenario::HiddenDraft) {
        assert(engine.currentSequencedSource(voice) == Source::Pattern);
        const auto* retained = engine.retainedWorkingMelody(voice);
        assert(retained && RuntimePhraseEdit::same(draft, *retained));
        assert(screen.text.find("ALT+R RETURN TO DRAFT") != std::string::npos);
        return;
      }
      assert(screen.text.find("MELODY MADE") != std::string::npos);
    }
    assert(engine.currentSequencedSource(voice) == Source::Phrase);
    press(GROOVEPUTER_TAB, '\t');
    if (scenario == Scenario::LaterEdit) GroovePuterState::markSceneMutated();
    press(KeyScanCode{}, 'z', true);
    if (scenario == Scenario::LaterEdit) {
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
  check(0, Scenario::Make);
  check(1, Scenario::Make);
  check(0, Scenario::LaterEdit);
  check(1, Scenario::Shortcut);
  check(0, Scenario::HiddenDraft);
}
