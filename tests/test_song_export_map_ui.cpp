// Drive the real Project page and stopped-project exporter at device resolution.
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include "tests/seqtrak_ui_screen.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/state/scene_revision.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

int main() {
  using namespace GroovePuterMidi;
  SD.setRoot(std::filesystem::current_path());
  SceneStorageSdl storage;
  assert(storage.setCurrentSceneName("ExportMap"));
  MiniAcid engine(kSampleRate, &storage);
  engine.init();
  engine.sceneManager().wipeToZero();
  auto& scene = engine.sceneManager().currentScene();
  scene.dx.patterns[15].steps[0] = {64, 95, 6};
  scene.songs[0].positions[0].dx = 16;
  assert(engine.saveSceneAs("ExportMap"));
  midiDeviceProfileRuntime().applyProfile(MidiDeviceProfile::Reaper);
  GroovePuterState::markSceneSaveSucceeded();
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay ui(screen, engine, keyboard);
  ui.dismissSplash();
  ui.goToPage(WorkflowPages::kProject);
  auto press = [&](char key, KeyScanCode scan = KeyScanCode{}, bool repeat = false) {
    UIEvent ev{};
    ev.event_type = GROOVEPUTER_KEY_DOWN;
    ev.key = key;
    ev.scancode = scan;
    ev.repeat = repeat;
    assert(ui.handleEvent(ev));
    UI::showToast("", 0);
    screen.text.clear();
    ui.update();
  };
  auto capture = [&](const char* name) {
    if (const char* path = std::getenv("GP_EXPORT_SCREEN")) {
      screen.capture(std::string(path) + "/" + name + ".bmp");
    }
  };
  auto files = [] {
    int count = 0;
    for (auto& file : std::filesystem::recursive_directory_iterator(".")) {
      if (file.path().extension() == ".mid") ++count;
    }
    return count;
  };
  for (int step = 0; step < 4; ++step) press(0, GROOVEPUTER_DOWN);
  auto displaced = makeDefaultMidiOutputSettings(MidiDeviceProfile::Reaper);
  displaced.synthAChannel = 2;  // old DX channel occupied, CH4 belongs to B
  midiDeviceProfileRuntime().initialize(displaced);
  press('\n');
  assert(screen.text.find("DX CH03 BUSY") != std::string::npos);
  assert(screen.text.find("CH05") != std::string::npos);
  capture("suggestion");
  press(0, GROOVEPUTER_ESCAPE);
  assert(!scene.songExportMap.assigned && files() == 0);
  midiDeviceProfileRuntime().initialize(makeDefaultMidiOutputSettings(MidiDeviceProfile::Reaper));
  press('\n');
  assert(screen.text.find("MIDI EXPORT MAP") != std::string::npos);
  capture("map");
  assert(files() == 0);
  press('\n', KeyScanCode{}, true);
  assert(files() == 0);
  press(0, GROOVEPUTER_RIGHT);  // CH4 is reserved for B on the REAPER map.
  assert(screen.text.find("CONFLICT") != std::string::npos);
  capture("conflict");
  press('\n');
  assert(files() == 0);
  press(0, GROOVEPUTER_ESCAPE);
  assert(!GroovePuterState::sceneDirty() && files() == 0);
  press('\n');
  press(0, GROOVEPUTER_RIGHT);
  press(0, GROOVEPUTER_RIGHT);  // CH5 is free.
  press('\n');
  assert(files() == 1 && GroovePuterState::sceneDirty());
  assert(scene.songExportMap.assigned && scene.songExportMap.dxChannel == 4);
  GroovePuterState::markSceneSaveSucceeded();
  press('\n', KeyScanCode{}, true);
  assert(files() == 1);
  press('\n');  // Quick export using the same map.
  assert(files() == 2 && !GroovePuterState::sceneDirty());
  press(0, GROOVEPUTER_LEFT);
  assert(screen.text.find("MIDI EXPORT MAP") != std::string::npos);
  press(0, GROOVEPUTER_DOWN);  // first drum
  press('\t');
  press(0, GROOVEPUTER_RIGHT);
  capture("drums");
  press('\n');
  assert(files() == 3 && scene.songExportMap.drums[0].note == 37);
  assert(scene.songExportMap.drums[0].channel == 0);
  press(0, GROOVEPUTER_LEFT);
  GroovePuterState::markSceneMutated();  // stale preview
  press('\n');
  assert(files() == 3);
  press(0, GROOVEPUTER_LEFT);
  assert(screen.text.find("MIDI EXPORT MAP") != std::string::npos);
  assert(engine.loadSceneByName("ExportMap"));  // direct reload without a UI revision
  press('\n');
  assert(files() == 3 && !scene.songExportMap.assigned);
}
