// Render the shipped pages and shell on SDL at the panel's native resolution.
#include <cstdlib>
#include <array>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <string>
#include <SDL.h>

#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_drum_fixture.h"
#include "seqtrak_ui_screen.h"
#include "src/input/performance_keyboard.h"
#include "src/state/generation_shape_state.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/seqtrak_studio.h"
#include "seqtrak_studio_fixture.h"

SerialMock Serial;
SDMock SD;

namespace {
void captureTheme(Screen& screen, const std::filesystem::path& out, VisualStyle style) {
  const auto work = std::filesystem::temp_directory_path() / "miniacid-theme-XXXXXX";
  auto folder = work.string();
  assert(mkdtemp(folder.data()));
  const auto previous = std::filesystem::current_path();
  std::filesystem::current_path(folder);
  SD.setRoot(folder);
  assert(PatternPagingService::setProjectName("theme-capture"));
  SceneStorageSdl storage;
  storage.setCurrentSceneName("theme-capture");
  MiniAcid engine(44100, &storage);
  engine.init();
  engine.setSongMode(false);
  engine.set303PatternIndex(0, 3);
  engine.set303PatternIndex(1, 3);
  auto& scene = engine.sceneManager().currentScene();
  engine.setTrackMuted(1, true);
  auto& drums = scene.drumBanks[0].patterns[0];
  for (int lane = 0; lane < 8; ++lane) {
    auto& hit = drums.voices[lane].steps[lane];
    hit.hit = 1;
    hit.velocity = 75 + lane * 5;
    hit.accent = lane % 2 == 0;
    hit.timing = lane - 3;
  }
  auto& song = scene.songs[0];
  song.length = 8;
  for (int row = 0; row < song.length; ++row) {
    song.positions[row].patterns[0] = (row + 3) % 8;
    song.positions[row].patterns[1] = (row + 4) % 8;
    song.positions[row].patterns[2] = row % 2;
  }
  scene.songs[1] = song;
  (void)engine.rebuildPatternRuntimeEventBank();

  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(screen, engine, keyboard);
  const AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
  display.setAudioGuard(guard);
  display.dismissSplash();
  UI::currentStyle = style;

  const auto frame = [&](const char* name, const char* expected) {
    screen.text.clear();
    screen.boxes.clear();
    screen.fills.clear();
    screen.outlines.clear();
    UI::showToast("", 0);
    display.update();
    if (screen.text.find(expected) == std::string::npos) {
      std::fprintf(stderr, "%s expected %s, saw\n%s", name, expected, screen.text.c_str());
      std::abort();
    }
    screen.capture(out / (std::string(name) + ".bmp"));
  };
  const auto key = [&](char k, bool alt = false, bool ctrl = false, bool fn = false) {
    if (!display.handleEvent(makeKey(k, alt, ctrl, fn))) {
      std::fprintf(stderr, "unhandled key %d on page %d\n", k, display.currentPageIndex());
      std::abort();
    }
  };
  const auto scan = [&](KeyScanCode code) { assert(display.handleEvent(makeScan(code))); };
  const auto advance = [&](unsigned blocks) {
    std::array<int16_t, 256> samples{};
    for (unsigned i = 0; i < blocks; ++i) engine.generateAudioBuffer(samples.data(), samples.size());
  };
  const auto playback = [&](const char* name, const char* title) {
    frame(name, title);
    engine.start();
    advance(24);
    frame((std::string(name) + "-playing").c_str(), "PLAY");
    engine.stop();
  };

  display.goToPage(WorkflowPages::kPattern);
  playback("overview", "OVERVIEW");
  display.goToPage(WorkflowPages::kDrums);
  playback("drums", "DRUMS");
  key('e', true);
  scan(GROOVEPUTER_DOWN);
  frame("step-popup", "EARLY");
  key(27);
  key('r', true);
  frame("rhythms", "RHYTHMS");
  scan(GROOVEPUTER_TAB);
  advance(700);
  frame("rhythms-playing", "RHYTHMS");
  key(27);
  engine.stop();

  display.goToPage(WorkflowPages::kSynthB);
  playback("synth-b", "SYNTH B");
  display.goToPage(WorkflowPages::kSynthA);
  playback("synth-a", "SYNTH A");
  scan(GROOVEPUTER_TAB);
  frame("knobs", "KNOBS A");
  SDL_Delay(260);
  key(8);
  display.goToPage(WorkflowPages::kArrange);
  engine.setSongMode(true);
  engine.setSongPosition(1);
  playback("song", "SONG");
  engine.setLoopMode(false);
  for (int i = 0; i < 3; ++i) scan(GROOVEPUTER_DOWN);
  key('l');
  engine.setTrackMuted(1, false);
  key('k');
  frame("join", "ROW ");
  engine.setTrackMuted(1, true);
  key('k');
  key('f');
  frame("form", "FORM");
  key('f');

  display.goToPage(WorkflowPages::kGenre);
  frame("generate", "GENERATE");
  while (GroovePuterState::generationTarget() != GroovePuterState::GenerationTarget::Take)
    GroovePuterState::cycleGenerationTarget();
  key('g');
  playback("take", "TAKE");
  key(27);
  key('x');
  display.goToPage(WorkflowPages::kArrange);
  engine.setSongMode(true);
  engine.setSongPosition(0);
  key('j');
  frame("jam", "JAM TAKE");
  key('j');
  key('x');

  display.goToPage(WorkflowPages::kPhrase);
  key('g');
  playback("material", "SA");
  display.goToPage(WorkflowPages::kSynthA);
  engine.setSongMode(false);
  PhraseRuntime::RuntimeSynthEventBuffer melody{};
  melody.lengthTicks = 384;
  melody.count = 5;
  for (uint16_t i = 0; i < melody.count; ++i) {
    auto& note = melody.events[i];
    note.startTick = i * 60;
    note.durationSubticks = (24 + i * 6) * 16;
    note.note = 55 + i * 3;
  }
  assert(SynthSequencerPage::replaceMelodyFor(engine, guard, 0, melody));
  playback("roll", "SYNTH A");
  UIEvent note{};
  note.event_type = GROOVEPUTER_APPLICATION_EVENT;
  note.app_event_type = GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE;
  note.x = 64;
  note.y = 100;
  assert(display.handleEvent(note));
  frame("roll-recording", "\nREC\n");
  assert(screen.text.find("\nREC\n") == screen.text.rfind("\nREC\n"));
  note.y = 0;
  assert(display.handleEvent(note));
  key('v');
  playback("note-list", "NOTES");

  display.goToPage(WorkflowPages::kPerform);
  frame("perform", "PERFORM");
  assert(keyboard.keyDown('a'));
  frame("perform-held", "PERFORM");
  assert(keyboard.keyUp('a'));

  display.goToPage(WorkflowPages::kProject);
  frame("project", "PROJECT");
  key('m', false, false, true);
  frame("launcher", "GROOVEPUTER");
  key(27);
  key('y', true);
  frame("tempo", "TEMPO");
  scan(GROOVEPUTER_ESCAPE);
  key('h', true);
  frame("help", "HELP");
  key(27);

  GroovePuterMidi::midiDeviceProfileRuntime().applyProfile(
      GroovePuterMidi::MidiDeviceProfile::SeqtrakNative);
  auto& reader = seqtrak::deviceReader();
  seqtrak::studio().openView(seqtrak::StudioView::Melody, engine, guard, 0, 7);
  StudioDevice device;
  device.notesByPart[0].push_back({0, 60, 0, 67, 110, 64, 0, 120});
  unsigned now = 1;
  for (; now < 1500 && !reader.view(); ++now) {
    reader.service(now, 1, true, true, true, [&](Packet p) { return device.send(p); });
    device.deliver(reader, now, 1);
    seqtrak::editor().tick(false, now);
  }
  assert(reader.view());
  frame("seqtrak-melody", "SEQTRAK MELODY");
  engine.start();
  frame("seqtrak-melody-playing", "SEQTRAK MELODY");
  engine.stop();

  seqtrak::studio().openView(seqtrak::StudioView::Drums, engine, guard, 0);
  auto& grid = seqtrak::drumPatterns();
  constexpr const char* lanes[] = {"KICK", "SNARE", "CLAP", "HAT1", "HAT2", "PERC1", "PERC2"};
  for (unsigned lane = 0; lane < seqtrak::kDrumLanes; ++lane) {
    DrumPeer peer;
    peer.lane = lane;
    peer.fourOnFloor = lane < 2;
    bool ready = false;
    for (unsigned i = 0; i < 3000 && !ready; ++i) {
      peer.now = now++;
      peer.pump(reader);
      grid.tick(false, now);
      screen.text.clear();
      grid.draw(screen);
      ready = screen.text.find(std::string(lanes[lane]) + "\n") != std::string::npos;
    }
    assert(ready && peer.types == 2);
  }
  frame("seqtrak-drums", "SEQTRAK DRUMS");
  engine.start();
  frame("seqtrak-drums-playing", "SEQTRAK DRUMS");
  engine.stop();
  seqtrak::studio().closeAll();
  std::filesystem::current_path(previous);
  std::filesystem::remove_all(folder);
}
}  // namespace

int main(int argc, char** argv) {
  assert(argc == 2);
  Screen screen;
  screen.begin();
  const auto out = std::filesystem::absolute(argv[1]);
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    const auto dir = out / (style == VisualStyle::MINIMAL ? "clean" : "cyber");
    std::filesystem::create_directories(dir);
    captureTheme(screen, dir, style);
  }
}
