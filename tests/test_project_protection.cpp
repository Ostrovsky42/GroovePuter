// PROJECT must distinguish a saved scene from unaccepted local Working edits.
// Run "edit" and "boot" in separate processes on the same fresh SDL card.
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>

#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/audio_mutation_gate.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/performance_keyboard.h"
#include "src/platform/cardputer_usb_role_runtime.h"
#include "src/state/scene_revision.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"
#include "src/ui/workflow_mode.h"
#include "tests/seqtrak_ui_screen.h"

SerialMock Serial;
SDMock SD;

int main(int argc, char** argv) {
  assert(argc == 2);
  SD.setRoot(std::filesystem::current_path());
  SceneStorageSdl storage;
  MiniAcid engine(44100.0f, &storage);
  engine.init();
  engine.setSongMode(false);
  auto& step = engine.sceneManager().currentScene().synthABanks[0].patterns[0].steps[0];
  if (std::string(argv[1]) == "boot") {
    assert(engine.currentSceneName() == "Guard");
    assert(step.note == 62);
    const auto* melody = engine.readableWorkingMelody(1);
    assert(melody && melody->count == 1);
    assert(!engine.hasUnsavedWorkingMelody(1));
    return 0;
  }
  const bool blocked = std::string(argv[1]) == "blocked";
  assert(blocked || std::string(argv[1]) == "edit");
  AudioMutationGate gate;
  engine.setAcceptAudioMutationGate(&gate);
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(screen, engine, keyboard);
  display.setAudioGuard(AudioGuard{
      [](void* p) { static_cast<AudioMutationGate*>(p)->lockControl(); },
      [](void* p) { static_cast<AudioMutationGate*>(p)->unlockControl(); }, &gate});
  display.dismissSplash();
  auto draw = [&] {
    screen.text.clear();
    display.update();
  };
  auto press = [&](char key, KeyScanCode code = {}, bool alt = false, bool repeat = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    e.scancode = code;
    e.alt = alt;
    e.repeat = repeat;
    {
      AudioMutationScope dispatch(gate);
      display.handleEvent(e);
    }
    draw();
  };
  auto expect = [&](const char* line) {
    if (screen.text.find(line) == std::string::npos) {
      std::fprintf(stderr, "Missing %s in\n%s", line, screen.text.c_str());
      std::abort();
    }
  };
  auto project = [&](int row) {
    display.goToPage(WorkflowPages::kSynthA);
    display.goToPage(WorkflowPages::kProject);
    draw();
    for (int i = 0; i < row; ++i) press(0, GROOVEPUTER_DOWN);
  };
  auto save = [&] {
    project(1);
    press('\n');
    assert(!GroovePuterState::sceneDirty());
    UI::showToast("", 0);
    draw();
  };
  project(1);
  if (blocked) {
    assert(engine.projectRecoveryBlocked());
    expect("SD ERROR / RESTART");
    expect("BLOCKED");
    for (int row : {0, 1, 2, 5}) {
      project(row);
      press('\n');
      expect("CHECK SD AND RESTART");
      assert(screen.text.find("RECOVERED") == std::string::npos);
    }
    return 0;
  }
  assert(!engine.savedProjectAvailable());
  assert(screen.text.find("SAVED") == std::string::npos);
  assert(engine.saveSceneAs("Guard"));
  step.note = 60;
  auto& slot = engine.sceneManager().currentScene().materialSlots[0][0];
  if (!slot.id.valid()) slot.id = PatternPagingService::allocateMaterialId();
  assert(engine.rebuildPatternRuntimeEventBank());
  assert(engine.adjustWorking303StepNote(0, 0, 2));
  display.goToPage(WorkflowPages::kSynthB);
  press('n', {}, true);
  press('\n');
  assert(engine.hasUnsavedWorkingMelody(1));
  press('r', GROOVEPUTER_R, true);  // even a Melody hidden behind STEPS counts
  assert(engine.currentSequencedSource(1) == MiniAcid::SequencedSource::Pattern);
  save();
  assert(step.note == 60 && engine.hasModifiedWorking303Pattern(0));
  expect("SAVED");
  expect("WORKING A+B");
  screen.capture("working-both.bmp");

  // A USB role can be selected, but a reboot would lose both edits.
  for (int i = 0; i < 3; ++i) press('\t', GROOVEPUTER_TAB);
  press(0, GROOVEPUTER_RIGHT);
  press('\n');
  assert(CardputerUsbRoleRuntime::restartPending());
  press('\n');
  assert(CardputerUsbRoleRuntime::restartRequests() == 0);
  expect("WORKING A+B");

  display.goToPage(WorkflowPages::kSynthA);
  press('\n', {}, true);
  assert(step.note == 62 && !engine.hasModifiedWorking303Pattern(0));
  save();
  expect("WORKING B");
  screen.capture("working-b.bmp");
  const auto revision = GroovePuterState::sceneRevisionSnapshot();
  for (int row : {2, 0, 5}) {
    project(row);
    press('\n');
    if (row != 5) press('\n');
    expect("WORKING B");
    expect("CANCEL");
    if (row == 2) screen.capture("new-warning.bmp");
    press(0, GROOVEPUTER_LEFT);
    press('\n', {}, false, true);  // held Enter cannot authorize discard
    expect("CANCEL");
    press(0, GROOVEPUTER_ESCAPE);
    expect("WORKING B");
    assert(engine.hasUnsavedWorkingMelody(1));
    assert(engine.currentSceneName() == "Guard");
    assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revision.currentRevision);
  }
  display.goToPage(WorkflowPages::kSynthB);
  press('r', GROOVEPUTER_R, true);
  press('\n', {}, true);
  assert(!engine.hasUnsavedWorkingMelody(1));
  save();
  expect("SAVED");
  assert(screen.text.find("WORKING") == std::string::npos);
  screen.capture("accepted.bmp");
  storage.recordRecovery("PREV SAVE");
  draw();
  expect("RECOVERED PREV SAVE");
  save();
  assert(screen.text.find("RECOVERED") == std::string::npos);
  GroovePuterState::markSceneMutated();
  project(0);
  press('\n');
  press('\n');
  expect("UNSAVED  PROJECT");
  press('\n');  // default Cancel
  assert(GroovePuterState::sceneDirty());
  save();
  for (int i = 0; i < 3; ++i) press('\t', GROOVEPUTER_TAB);
  press('\n');
  assert(CardputerUsbRoleRuntime::restartRequests() == 1);
}
