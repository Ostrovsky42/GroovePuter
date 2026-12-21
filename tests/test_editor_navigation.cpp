#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_drum_fixture.h"
#include "seqtrak_ui_screen.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/midi_device_profile_runtime.h"
#include "src/midi/seqtrak/quick_midi.h"
#include "src/platform/cardputer_midi_settings_session.h"
#include "src/platform/cardputer_ui_session.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/project_page.h"
#include "src/ui/seqtrak_studio.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

using namespace seqtrak;

#include "seqtrak_studio_fixture.h"

int main() {
  Screen gfx;
  gfx.begin();
  auto dir = (std::filesystem::temp_directory_path() / "gp-seqtrak-studio-XXXXXX").string();
  const auto* created = mkdtemp(dir.data());
  assert(created);
  const std::filesystem::path root(created);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  assert(PatternPagingService::setProjectName("test"));

  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100, &storage};
  engine.init();
  AudioGuard guard{[](void*) {}, [](void*) {}, &engine};

  auto& profile = GroovePuterMidi::midiDeviceProfileRuntime();
  profile.applyProfile(GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  GroovePuterPlatform::selectCardputerMidiDeviceProfileForNextBoot(
      GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  GroovePuterPlatform::saveCardputerSeqtrakBootView(
      GroovePuterPlatform::SeqtrakBootView::Off);

  auto& reader = deviceReader();
  StudioDevice dev;
  unsigned now = 1;
  auto pumpMelody = [&]() {
    for (unsigned i = 0; i < 1500 && !reader.view(); ++i) {
      reader.service(now, 1, true, true, true, [&](Packet p) { return dev.send(p); });
      dev.deliver(reader, now++, 1);
      seqtrak::editor().tick(false, now);
    }
  };

  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.setAudioGuard(guard);
  display.dismissSplash();

  using GroovePuterMidi::PatternRouteView;
  PatternRouteView routes{{7,8,0,1,3,4,5,6,5,2}};
  GroovePuterMidi::publishPatternRouteView(routes);
  auto altT = makeKey('t', true);
  auto press = [&](UIEvent e) { assert(display.handleEvent(e)); };
  auto show = [&]() {
    gfx.text.clear();
    gfx.boxes.clear();
    gfx.fills.clear();
    gfx.outlines.clear();
    display.update();
  };
  auto scan = [&](unsigned steps) {
    for (unsigned lane = 0; lane < kDrumLanes; ++lane) {
      DrumPeer peer;
      peer.lane = lane;
      peer.length = steps;
      peer.fourOnFloor = true;
      bool ready = false;
      for (unsigned i = 0; i < 5000 && !ready; ++i) {
        peer.now = now++;
        peer.pump(reader);
        ready = reader.drumView() && reader.drumView()->globalPart == lane;
        drumPatterns().tick(false, now);
      }
      assert(ready && peer.types == 2);
    }
    show();
  };
  display.goToPage(WorkflowPages::kDrums);
  show();
  const auto revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  const auto undo = GroovePuterUndo::undoOwner().committedRevision();
  for (int i = 0; i < 7; ++i) press(makeScan(GROOVEPUTER_DOWN));
  for (int i = 0; i < 4; ++i) press(makeScan(GROOVEPUTER_RIGHT));
  press(altT);
  assert(drumPatterns().open());
  scan(64);
  assert(gfx.text.find("CLAP STEP 5/64") != std::string::npos);
  auto held = altT;
  held.repeat = true;
  press(held);
  assert(drumPatterns().open());
  press(altT);
  assert(!studio().anyOpen());
  press(altT);
  scan(3);
  assert(gfx.text.find("CLAP STEP 3/3") != std::string::npos);
  press(altT);
  press(altT);
  press(makeScan(GROOVEPUTER_RIGHT));
  scan(16);
  assert(gfx.text.find("CLAP STEP 2/16") != std::string::npos);
  press(altT);
  for (int voice : {6,4}) {
    press(makeScan(GROOVEPUTER_UP));
    if (voice == 4) press(makeScan(GROOVEPUTER_UP));
    press(altT);
    scan(16);
    assert(gfx.text.find("PERC1 STEP 5/16") != std::string::npos);
    press(altT);
  }
  routes.channel[6] = -1;
  GroovePuterMidi::publishPatternRouteView(routes);
  press(altT);
  assert(!studio().anyOpen());
  press(makeKey('r', true));
  press(altT);
  assert(!studio().anyOpen());
  press(makeKey(27));
  display.goToPage(WorkflowPages::kPattern);
  show();
  press(makeScan(GROOVEPUTER_DOWN));
  press(altT);
  assert(studio().hubOpen());
  press(makeKey('\n'));
  pumpMelody();
  assert(reader.view() && reader.view()->localPart == 1);
  press(altT);
  assert(!studio().anyOpen() && display.currentPageIndex() == WorkflowPages::kPattern);
  display.goToPage(WorkflowPages::kSynthA);
  show();
  for (int i = 0; i < 4; ++i) press(makeScan(GROOVEPUTER_RIGHT));
  press(altT);
  pumpMelody();
  assert(reader.view() && reader.view()->localPart == 0);
  assert(editor().focusStep() == 4 && editor().focusIndex() == -1);
  press(makeKey('3'));
  pumpMelody();
  assert(reader.view() && reader.view()->localPart == 2);
  press(makeKey(27));
  press(altT);
  pumpMelody();
  assert(reader.view() && reader.view()->localPart == 0);
  press(makeKey('4'));
  assert(drumPatterns().open());
  press(makeKey(27));
  pumpMelody();
  assert(editor().open());
  press(altT);
  assert(!studio().anyOpen());
  press(held);
  assert(!studio().anyOpen());
  routes.channel[0] = 8;
  GroovePuterMidi::publishPatternRouteView(routes);
  press(altT);
  pumpMelody();
  assert(reader.view() && reader.view()->localPart == 1);
  press(altT);
  assert(!studio().anyOpen());
  assert(!dev.writes);
  assert(revision == GroovePuterState::sceneRevisionSnapshot().currentRevision);
  assert(undo == GroovePuterUndo::undoOwner().committedRevision());
  std::filesystem::remove_all(root);
  std::puts("Linked editor navigation PASS");
}
