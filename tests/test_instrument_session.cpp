#include "legacy_generation_fixture.h"
// Run separate processes sharing a fresh SDL storage directory.
// The second export must reproduce the first before the musician continues.
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>
#include "src/dsp/miniacid_engine.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/platform/cardputer_midi_song_export.h"
#include "src/state/generation_request_state.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/workflow_mode.h"
#include "platform_sdl/sdl_display.h"
#include "platform_sdl/scene_storage_sdl.h"

SerialMock Serial;
SDMock SD;

int main(int argc, char** argv) {
  using namespace GroovePuterMidi;
  assert(argc == 2);
  const bool create = std::string(argv[1]) == "create";
  const bool resume = std::string(argv[1]) == "resume";
  const bool copy = std::string(argv[1]) == "copy";
  const bool verify = std::string(argv[1]) == "verify";
  assert(create || resume || copy || verify || std::string(argv[1]) == "reopen");
  SD.setRoot(std::filesystem::current_path());
  SceneStorageSdl storage;
  MiniAcid engine(44100.0f, &storage);
  engine.init();
  midiDeviceProfileRuntime().applyProfile(MidiDeviceProfile::Reaper);
  SDLDisplay gfx(240, 135, "Instrument session");
  gfx.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.setAudioGuard(AudioGuard{[](void*) {}, [](void*) {}, &engine});
  display.dismissSplash();
  auto press = [&](char key, KeyScanCode scan = KeyScanCode{}, bool alt = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    e.scancode = scan;
    e.alt = alt;
    assert(display.handleEvent(e));
    display.update();
  };
  auto page = [&](int index) { display.goToPage(index); display.update(); };
  auto save = [&] {
    page(WorkflowPages::kProject);
    press(0, GROOVEPUTER_DOWN);
    press('\n');
    assert(!engine.isPlaying());
  };
  auto generate = [&] {
    engine.setSongMode(false);
    page(WorkflowPages::kPhrase);
    GroovePuterState::setRequestedPhraseBars(4);
    press('g');
  };
  if (create) {
    assert(engine.saveSceneAs("Polish"));
    assert(engine.createBlankProject("Session") == MiniAcid::NewProjectResult::Created);
    engine.genreManager().setGenerativeMode(GenerativeMode::House);
    engine.genreManager().setRecipe(0);
    engine.setBpm(124.0f);
    generate();
    assert(engine.songLength() == 4);
    engine.setSongMode(true);
    page(WorkflowPages::kArrange);
    press(' ');
    assert(engine.isPlaying());
    int16_t pcm[256]{};
    bool sounding = false;
    for (int block = 0; block < 400; ++block) {
      engine.generateAudioBuffer(pcm, 256);
      for (auto sample : pcm) sounding |= sample != 0;
    }
    assert(sounding);
    press('u', KeyScanCode{}, true);
    assert(display.liveControlVisible());
    const auto active = engine.liveControlActiveMask();
    press('1');
    press('q');
    page(WorkflowPages::kDrums);
    assert(!display.liveControlVisible() && engine.liveControlActiveMask() == active);
    press(' ');
    save();
  }
  if (copy || verify) {
    MidiSongExportFileResult file{};
    if (copy) {
      assert(engine.currentSceneName() == "Session");
      page(WorkflowPages::kProject);
      press(0, GROOVEPUTER_DOWN);
      press('a'); // Save As, then append X to the current name
      press('X');
      press('\n');
      assert(engine.currentSceneName() == "SessionX");
      assert(exportCurrentSongAsMidi(engine, file));
      engine.setBpm(137.0f);
      page(WorkflowPages::kArrange);
      save();
      assert(exportCurrentSongAsMidi(engine, file));
    } else {
      assert(engine.currentSceneName() == "SessionX" && engine.projectBpm() == 137);
      assert(engine.songLength() == 8);
      assert(exportCurrentSongAsMidi(engine, file));
      assert(engine.loadSceneByName("Session"));
      assert(engine.projectBpm() == 124 && engine.songLength() == 8);
      assert(exportCurrentSongAsMidi(engine, file));
    }
    return 0;
  }
  assert(engine.currentSceneName() == "Session");
  assert(engine.songLength() == (create || resume ? 4 : 8));
  MidiSongExportFileResult file{};
  assert(exportCurrentSongAsMidi(engine, file));
  std::printf("SESSION %s bars=%d file=%s\n", argv[1], engine.songLength(), file.path);
  if (resume) {
    generate();
    assert(engine.songLength() == 8);
    save();
    assert(exportCurrentSongAsMidi(engine, file));
    std::printf("SESSION continued bars=%d file=%s\n", engine.songLength(), file.path);
  }
}
