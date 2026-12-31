// Cardputer keys on the SDL renderer. No generated takes or external MIDI.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include "song_cell_source_common.h"
#include "tests/seqtrak_ui_screen.h"
#include "src/ui/pages/song_page.h"
#include "src/ui/pages/drum_sequencer_page.h"
#include "src/ui/ui_common.h"
#include "src/state/dx_melody_edit.h"
#include "src/input/musical_event_queue.h"

SerialMock Serial;
SDMock SD;

// Use the actual renderer and scheduled events, not a wall-clock sleep.
static void renderSong(MiniAcid& engine, int bars, bool fill) {
  MusicalEventQueue queue;
  queue.setPhaseReader([](void* context) {
    return static_cast<MiniAcid*>(context)->transportPhaseSteps();
  }, &engine);
  engine.setPatternEventQueue(&queue);
  engine.setSongMode(true);
  engine.setSongPosition(0);
  engine.setLoopMode(false);
  engine.setDxLocalEnabled(true);
  engine.setBpm(96);
  engine.start();
  const int framesPerBar = int(engine.sampleRate() * 2.5);
  const int frames = framesPerBar * bars;
  std::vector<int> drums;
  int notes[4]{}, peak = 0;
  uint32_t block = 0;
  for (int frame = 0; frame < frames; frame += 256) {
    int16_t samples[256]{};
    const int count = std::min(256, frames - frame);
    queue.beginMidiRenderBlock(++block, count, engine.transportPhaseSteps(),
                               engine.bpm(), engine.sampleRate(), true, false);
    engine.generateAudioBuffer(samples, count);
    queue.endMidiRenderBlock();
    for (int i = 0; i < count; ++i) peak = std::max(peak, std::abs(int(samples[i])));
    ScheduledMusicalEvent event;
    while (queue.tryPop(event)) {
      if (event.event.type != MusicalEventType::NoteOn) continue;
      ++notes[int(event.event.target)];
      if (event.event.target == MusicalEventTarget::Drums)
        drums.push_back(std::lround((frame + event.frameOffset) * 384.0 / framesPerBar));
    }
    if (engine.songMaterialServiceDue()) engine.serviceSongMaterial();
  }
  std::printf("PCM bars=%d frames=%d peak=%d A=%d B=%d DR=%d DX=%d dropped=%u\n",
              bars, frames, peak, notes[0], notes[1], notes[2], notes[3], queue.droppedCount());
  assert(peak && notes[0] && notes[2] && notes[3] && !queue.droppedCount());
  if (fill) {
    assert((drums == std::vector<int>{0, 240, 384, 622}));
    std::puts("KICK PPQN 0 240 384 622");
  } else {
    assert(notes[1] && engine.songPlayheadPosition() == bars - 1);
  }
  engine.stop();
  engine.setPatternEventQueue(nullptr);
}

int main() {
  using namespace cellsrc;
  Screen screen;
  screen.begin();
  SD.setRoot(std::filesystem::current_path());
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{kSampleRate, &storage};
  engine.init();
  engine.setSongMode(false);
  auto& manager = engine.sceneManager();
  manager.wipeToZero();
  auto& scene = manager.currentScene();
  scene.activeSongSlot = 0;
  scene.songs[0] = scene.songs[1] = Song{};
  auto& song = scene.songs[0];
  engine.set303BankIndex(0, 0);
  engine.set303PatternIndex(0, 3);
  engine.set303BankIndex(1, 1);
  engine.set303PatternIndex(1, 4);
  engine.setDrumBankIndex(0);
  engine.setDrumPatternIndex(2);
  for (int i = 0; i <= 10; ++i) engine.setTrackMuted(i, false);
  writePattern(engine, 3, 40);
  scene.synthBBanks[1].patterns[4].steps[2].note = 67;
  assert(engine.rebuildPatternRuntimeEventBank());
  // Force a bank crossing when the fill takes the first available drum slot.
  for (auto& pattern : scene.drumBanks[0].patterns) pattern.voices[0].steps[0].hit = 1;
  scene.drumBanks[0].patterns[2].voices[0].steps[10].hit = 1;
  scene.dx.selected = 5;
  scene.dx.patterns[5].steps[3] = {63, 91, 23};
  scene.dxMelodies.slots[5] = std::make_shared<Buffer>(makeMelody(69));
  scene.dxMelodies.enabled = 1u << 5;
  SongPage page(screen, engine, AudioGuard{});
  page.setBoundaries(Rect(0, 0, 240, 135));
  page.onEnter(1);
  auto key = [&](char c, bool ctrl = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = c;
    e.ctrl = ctrl;
    return page.handleEvent(e);
  };
  auto arrow = [&](KeyScanCode scan, bool ctrl = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.scancode = scan;
    e.ctrl = ctrl;
    assert(page.handleEvent(e));
  };
  auto undo = [&] {
    UIEvent e{};
    e.event_type = GROOVEPUTER_APPLICATION_EVENT;
    e.app_event_type = GROOVEPUTER_APP_EVENT_UNDO;
    assert(page.handleEvent(e));
  };
  auto draw = [&](const char* name) {
    for (auto theme : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
      UI::currentStyle = theme;
      page.setVisualStyle(theme);
      screen.clear(IGfxColor::Black());
      screen.text.clear();
      screen.outlines.clear();
      page.draw(screen);
      if (std::getenv("GP_DX_SHOTS"))
        screen.capture(std::string(name) + (theme == VisualStyle::MINIMAL ? "-clean.bmp" : "-cyber.bmp"));
    }
  };
  const Song empty = song;
  // A silent slot stays a rest even if a note is added to that slot later.
  engine.set303PatternIndex(1, 6);
  engine.setTrackMuted(3, true);
  key('c');
  draw("capture-rest");
  assert(screen.text.find("EMPTY") != std::string::npos);
  key('\r');
  assert(song.positions[0].patterns[1] == -1 && !engine.isTrackActive(3));
  undo();
  engine.set303PatternIndex(1, 4);
  engine.setTrackMuted(3, false);
  engine.setMute303(1, true);
  key('c');
  draw("capture");
  assert(screen.text.find("LOOP") != std::string::npos &&
         screen.text.find("MUTE") != std::string::npos && screen.text.find("MELODY") != std::string::npos);
  assert(GroovePuterUndo::sameSong(song, empty));
  key(27);
  assert(GroovePuterUndo::sameSong(song, empty));
  key('c');
  scene.dx.selected = 4;
  key('\r');
  assert(GroovePuterUndo::sameSong(song, empty)); // stale preview
  scene.dx.selected = 5;
  key('c');
  key('\r');
  auto& first = song.positions[0];
  assert(first.patterns[0] == 3 && first.patterns[1] == -1 && first.patterns[2] == 2 && first.dx == 6);
  undo();
  assert(GroovePuterUndo::sameSong(song, empty));
  undo();
  assert(first.dx == 6);
  engine.setMute303(1, false);
  // A destination with material must not be overwritten.
  const Song once = song;
  key('c');
  arrow(GROOVEPUTER_UP);
  key('\r');
  assert(GroovePuterUndo::sameSong(song, once));
  key(27);
  // Do not reclaim a rest with edited settings, an inactive Melody or a
  // seemingly empty pattern referenced by a different arrangement.
  scene.dx.patterns[0].steps[0].gate = 7;
  scene.dxMelodies.slots[1] = std::make_shared<Buffer>(makeMelody(55));
  scene.songs[1].positions[0].dx = 3;
  for (int i = 3; i < 16; ++i) if (i != 5) scene.dx.patterns[i].steps[0].note = 48;
  key('d', true);
  assert(GroovePuterUndo::sameSong(song, once));
  assert(scene.dx.patterns[0].steps[0].gate == 7 && scene.dxMelodies.slots[1]->count == 4);
  assert(scene.songs[1].positions[0].dx == 3);
  scene.dx.patterns[15] = DxPattern{};
  key('d');
  auto& second = song.positions[1];
  assert(song.length == 2 && second.dx == 6 && second.patterns[0] == 3 && second.patterns[2] == 2);
  arrow(GROOVEPUTER_RIGHT);
  arrow(GROOVEPUTER_RIGHT);
  key('u', true);
  const int privateDx = second.dx - 1;
  assert(privateDx == 15 && scene.dxMelodies.active(privateDx));
  assert(scene.dxMelodies.active(privateDx)->events[0].note == 69);
  assert(scene.dx.patterns[privateDx].steps[3].gate == 23);
  undo();
  assert(!scene.dxMelodies.slots[privateDx] && second.dx == 6);
  undo();
  assert(second.dx == privateDx + 1 && scene.dxMelodies.active(privateDx));
  undo();
  arrow(GROOVEPUTER_RIGHT);
  key('u', true);
  assert(second.patterns[2] >= 8 && second.patterns[0] == 3 && second.dx == 6);
  key('\r');
  const int dr = second.patterns[2];
  assert(engine.currentDrumBankIndex() == dr / 8 && engine.currentDrumPatternIndex() == dr % 8);
  page.clearPageRequest();
  DrumSequencerPage drums(screen, engine, AudioGuard{});
  auto drumKey = [&](KeyScanCode scan, char c = 0, bool alt = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.scancode = scan;
    e.key = c;
    e.alt = alt;
    assert(drums.handleEvent(e));
  };
  for (int i = 0; i < 10; ++i) drumKey(GROOVEPUTER_RIGHT);
  drumKey(GROOVEPUTER_E, 'e', true);
  drumKey(GROOVEPUTER_DOWN);
  drumKey(GROOVEPUTER_LEFT);
  drumKey(GROOVEPUTER_LEFT);
  drumKey(GROOVEPUTER_ESCAPE, 27);
  auto checkFill = [&](const Scene& s) {
    const auto& rows = s.songs[0].positions;
    assert(rows[0].patterns[0] == 3 && rows[1].patterns[0] == 3);
    assert(rows[0].patterns[2] == 2 && rows[1].patterns[2] == dr);
    assert(rows[0].dx == 6 && rows[1].dx == 6);
    assert(s.drumBanks[0].patterns[2].voices[0].steps[10].timing == 0);
    const auto& kick = s.drumBanks[dr/8].patterns[dr%8].voices[0].steps[10];
    assert(kick.hit && kick.timing == -2);
  };
  checkFill(scene);
  engine.setLoopRange(0, 0);
  engine.setLoopMode(false);
  const int pos = engine.currentSongPosition();
  key('k');
  assert(page.previewingTransition() && engine.isPlaying() && engine.songModeEnabled());
  draw("join");
  assert(screen.text.find("DX") != std::string::npos);
  for (int i = 0; i < 385; ++i) { ++engine.currentTick_; engine.advanceTick(); }
  assert(engine.songPlayheadPosition() == 1 && engine.dxPlayingPattern() == 6);
  key(27);
  assert(!page.previewingTransition() && !engine.isPlaying() && !engine.songModeEnabled());
  assert(!engine.loopModeEnabled() && engine.currentSongPosition() == pos);
  assert(engine.currentDrumBankIndex() == dr / 8 && engine.currentDrumPatternIndex() == dr % 8);
  key('d', true);
  assert(song.length == 3);
  const auto& third = song.positions[2];
  assert(third.patterns[0] != 3 && third.patterns[2] != dr && third.dx != 6 && third.dx > 0);
  const int variation = third.dx - 1;
  assert(scene.dxMelodies.active(variation) && scene.dxMelodies.active(variation)->events[0].note == 69);
  undo();
  assert(song.length == 2 && !scene.dxMelodies.slots[variation]);
  undo();
  assert(song.length == 3 && scene.dxMelodies.active(variation));
  arrow(GROOVEPUTER_UP, true);
  arrow(GROOVEPUTER_LEFT, true);
  draw("selection");
  assert(!screen.outlines.empty());
  key(27);
  assert(engine.saveSceneAs("ManualSong"));
  SceneStorageSdl secondStorage;
  MiniAcid restarted{kSampleRate, &secondStorage};
  restarted.init();
  assert(restarted.loadSceneByName("ManualSong"));
  checkFill(restarted.sceneManager().currentScene());
  renderSong(restarted, 2, true);
  const auto saved = manager.dumpCurrentScene();
  SceneManager reloaded;
  assert(reloaded.loadScene(saved));
  assert(GroovePuterUndo::sameSong(reloaded.currentScene().songs[0], song));
  assert(reloaded.currentScene().dxMelodies.active(variation));
  // First edit resolves DX shared storage; an independent copy must not
  // change the earlier performance or an inactive STEPS layer.
  scene.dx.selected = variation;
  const auto before = *scene.dxMelodies.active(variation);
  auto after = before;
  after.events[0].note = 76;
  assert(GroovePuterUndo::commitDxMelody(scene, before, after, [](auto fn) { fn(); }));
  assert(scene.dxMelodies.active(5)->events[0].note == 69 &&
         scene.dxMelodies.active(variation)->events[0].note == 76);
  assert(scene.dx.patterns[variation].steps[3].note == 63);

  engine.setSongMode(true);
  engine.setLoopRange(0, 2);
  engine.setLoopMode(true);
  engine.setSongPosition(2);
  page.onEnter(2);
  key('k');
  assert(page.previewingTransition() && engine.loopEndRow() == 1);
  key(' ');
  assert(!page.previewingTransition() && engine.songModeEnabled());
  assert(engine.loopModeEnabled() && engine.loopEndRow() == 2 && engine.currentSongPosition() == 2);
  engine.setLoopMode(false);
  engine.setSongMode(false);

  // Saved MELODY and the same slot's explicit STEPS override are distinct.
  acceptMelody(engine, 3, makeMelody(55));
  engine.setSequencedSource(0, MiniAcid::SequencedSource::Phrase);
  key('c');
  draw("capture-melody");
  key('\r');
  assert(song.length == 4 && !song.stepsOverrideAt(0, 3) && song.positions[3].patterns[0] == 3);
  assert(song.positions[3].patterns[1] == 12);
  engine.setSequencedSource(0, MiniAcid::SequencedSource::Pattern);
  key('c');
  key('\r');
  assert(song.length == 5 && song.stepsOverrideAt(0, 4) && song.positions[4].patterns[0] == 3);
  key('k');
  assert(page.previewingTransition());
  key(27);
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  assert(!engine.songModeEnabled());
  assert(engine.saveSceneToStorage());
  assert(restarted.loadSceneByName("ManualSong"));
  const auto& back = restarted.sceneManager().currentScene().songs[0];
  assert(back.length == 5 && back.stepsOverrideAt(0, 4) && !back.stepsOverrideAt(0, 3));
  assert(restarted.isMelodySlot(0, 0, 3));

  // All 72 rows are built through C, D and named FORM commands. The source
  // has one bar per row at 96 BPM, exactly three minutes in 4/4.
  engine.setBpm(96);
  scene.feel.patternBars = 1;
  song = Song{};
  page.onEnter(1);
  for (char role : {'4', '5', '6', '8'}) {
    const bool intro = role == '4';
    engine.setTrackMuted(1, intro);
    engine.setTrackMuted(10, intro);
    if (intro) {
      engine.start();
      for (int i = 0; i < 12; ++i) { ++engine.currentTick_; engine.advanceTick(); }
    }
    key('c');
    key('\r');
    if (intro) {
      assert(engine.isPlaying() && !song.positions[0].dx);
      engine.stop();
    }
    key('d');
    key('d');
    key('f');
    key(role);
    if (role == '5') {
      draw("form");
      assert(screen.text.find("DX") != std::string::npos);
    }
    key('g');
  }
  assert(song.length == 72 && engine.cycleBarCount() == 1);
  assert(song.positions[3].patterns[0] < 0 && song.positions[3].patterns[2] == dr);
  assert(song.positions[24].patterns[0] == 3 && song.positions[24].dx == variation + 1);
  assert(song.positions[41].patterns[0] < 0 && song.positions[41].patterns[1] == 12);
  assert(song.positions[71].patterns[0] < 0 && song.positions[71].patterns[2] == dr);
  assert(engine.saveSceneToStorage() && restarted.loadSceneByName("ManualSong"));
  assert(GroovePuterUndo::sameSong(restarted.sceneManager().currentScene().songs[0], song));
  renderSong(restarted, 72, false);
  // Live launches share the existing transport and wait for the next bar.
  auto ticks = [&](int n) { while (n--) { ++engine.currentTick_; engine.advanceTick(); } };
  engine.setSongMode(true);
  engine.setSongPosition(0);
  engine.start();
  ticks(1);
  key('z');
  arrow(GROOVEPUTER_RIGHT);
  arrow(GROOVEPUTER_RIGHT);
  key('\r');
  assert(engine.liveQueuedRow() == 2);
  ticks(383);
  assert(engine.currentSongPosition() == 0);
  ticks(1);
  assert(engine.currentSongPosition() == 2 && engine.liveQueuedRow() < 0);
  key(27);
  engine.stop();
  engine.setSongMode(false);
  // Protect the last row, a rehearsal pause and the hidden Voice lane.
  engine.setSequencedSource(0, MiniAcid::SequencedSource::Pattern);
  song.length = Song::kMaxPositions;
  page.onEnter(Song::kMaxPositions);
  auto& tail = song.positions[127];
  for (const int guard : {-2, 15}) {
    tail.patterns[3] = guard;
    const Song protectedSong = song;
    key('c');
    arrow(GROOVEPUTER_DOWN);
    draw("occupied");
    assert(screen.text.find("IN USE") != std::string::npos);
    key('\r');
    assert(GroovePuterUndo::sameSong(song, protectedSong));
    key(27);
  }
  tail.patterns[3] = -1;
  const Song beforeLast = song;
  key('c');
  key('\r');
  assert(tail.dx == variation + 1 && tail.patterns[0] == 3 && song.stepsOverrideAt(0, 127));
  undo();
  assert(GroovePuterUndo::sameSong(song, beforeLast));
  std::puts("PASS manual loop -> linked bass + independent kick 11 at -2 -> K -> DX variation -> reload");
}
