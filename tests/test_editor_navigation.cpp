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
#include "src/ui/components/editor_header.h"
#include "src/ui/pages/synth_sequencer_page.h"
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
  // Open the stock SDL profile before any explicit publisher exists.
  const auto capture = [&](const char* name) {
    if (const char* dir = std::getenv("GP_EDITOR_CAPTURES"))
      gfx.capture(std::string(dir) + "/" +
                  (UI::currentStyle == VisualStyle::MINIMAL ? "clean-" : "cyber-") + name + ".bmp");
  };
  auto altT = makeKey('t', true);
  auto press = [&](UIEvent e) { assert(display.handleEvent(e)); };
  auto show = [&]() {
    gfx.text.clear();
    gfx.boxes.clear();
    gfx.fills.clear();
    gfx.outlines.clear();
    display.update();
  };
  unsigned failures = 0;
  const auto verify = [&](bool ok, const char* reason) {
    if (!ok) { std::fprintf(stderr, "FAILED %s\n", reason); ++failures; }
  };
  auto scan = [&](unsigned steps, bool slotChanged = false) {
    for (unsigned pass = 0; pass < kDrumLanes + unsigned(slotChanged); ++pass) {
      const unsigned lane = pass == kDrumLanes ? 2 : pass;
      if (slotChanged && pass == 2) {
        DrumPeer stale;
        stale.lane = lane;
        stale.length = steps;
        stale.fault = DrumPeer::Fault::Slot;
        for (int retry = 0; retry < 3000 && stale.slots < 2; ++retry) {
          stale.now = now++;
          stale.pump(reader);
          drumPatterns().tick(false, now);
        }
        assert(stale.slots == 2);
        continue;  // a stale scan retries after the remaining lanes
      }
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
  const auto pair = [&](const char* name) {
    for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
      UI::currentStyle = style;
      show();
      capture(name);
    }
  };
  const auto browser = [&](bool local) {
    press(makeKey('r', true));
    pair(local ? "gp-rhythm" : "sq-rhythm");
    assert(gfx.text.find("Straight Drive") != std::string::npos);
    assert((gfx.text.find("VAR 1/") != std::string::npos) == !local);
    assert(gfx.text.find("TAB HEAR") != std::string::npos);
    assert(gfx.text.find(local ? "ENT APPLY" : "ENTER PREVIEW SQ") != std::string::npos);
    press(makeKey(27));
  };
  display.goToPage(WorkflowPages::kDrums);
  show();
  const auto revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  const auto undo = GroovePuterUndo::undoOwner().committedRevision();
  for (int i = 0; i < 2; ++i) press(makeScan(GROOVEPUTER_DOWN));  // CLAP
  for (int i = 0; i < 4; ++i) press(makeScan(GROOVEPUTER_RIGHT));
  press(altT);
  assert(drumPatterns().open());
#if GROOVEPUTER_ENABLE_WAVEFORM
  const bool wave = UI::waveformOverlay.enabled;
  press(makeKey('w', true));
  assert(UI::waveformOverlay.enabled != wave && drumPatterns().open());
  press(makeKey('w', true));
  assert(UI::waveformOverlay.enabled == wave && drumPatterns().open());
#endif
  scan(64);
  assert(gfx.text.find("CLAP STEP 5/64") != std::string::npos);
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    show();
    capture("sq-drums");
    assert(gfx.text.find("SQ DR P2") != std::string::npos);
    assert(gfx.text.find("ENT EDIT") != std::string::npos);
    // The scan supplied two different velocities on KICK, neither under the cursor.
    uint32_t first = 0, second = 0;
    for (const auto& fill : gfx.fills) {
      if (fill.y == Layout::CONTENT.y + 20 && fill.h == 4 && fill.w == 9) {
        if (fill.x == 37) first = fill.rgb;
        if (fill.x == 89) second = fill.rgb;
      }
    }
    assert(first && second && first != second);
  }

  press(makeKey('e', true));
  press(makeScan(GROOVEPUTER_RIGHT));
  pair("sq-timing");
  assert(gfx.text.find("TIMING +10 TICKS") != std::string::npos);
  assert(gfx.text.find("WAS +0 TICKS") != std::string::npos);
  press(makeKey(27));
  browser(false);
  auto held = altT;
  held.repeat = true;
  press(held);
  assert(drumPatterns().open());
  press(altT);
  assert(!studio().anyOpen());
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    show();
    capture("gp-drums");
    assert(gfx.text.find("GP DR A1") != std::string::npos);
  }
  browser(true);
  press(altT);
  scan(3);
  assert(gfx.text.find("CLAP STEP 3/3") != std::string::npos);
  press(altT);
  press(altT);
  press(makeScan(GROOVEPUTER_RIGHT));
  scan(16);
  assert(gfx.text.find("CLAP STEP 2/16") != std::string::npos);
  press(altT);
  press(altT);
  scan(16, true);
  verify(gfx.text.find("CLAP STEP 1/16") != std::string::npos, "stale slot after retry");
  press(altT);
  engine.setDrumEngine("SP12");
  for (int i = 0; i < 3; ++i) press(makeScan(GROOVEPUTER_DOWN));  // PERC 1
  auto& pattern = engine.sceneManager().editCurrentDrumPattern();
  const auto original = pattern;
  for (int voice : {6,4}) {
    pattern.voices[6].steps[4].hit = voice == 6;
    pattern.voices[4].steps[4].hit = voice == 4;
    press(altT);
    scan(16);
    assert(gfx.text.find("PERC1 STEP 5/16") != std::string::npos);
    assert(gfx.text.find("SHARED") != std::string::npos);
    press(altT);
  }
  pattern = original;
  engine.setDrumEngine("808");
  routes.channel[6] = -1;
  routes.channel[8] = -1;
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
  pair("sq-hub");
  assert(gfx.text.find("CH09 SYNTH 2") != std::string::npos);
  assert(gfx.text.find("NO CC DATA") != std::string::npos);
  assert(gfx.text.find("SQ MUTE") != std::string::npos);
  press(makeKey('\n'));
  pumpMelody();
  assert(reader.view() && reader.view()->localPart == 1);
  show();
  assert(gfx.text.find("NO ROUTE") == std::string::npos);
  engine.sceneManager().currentScene().materialSlots[1][0].id = {43};
  press(makeKey('k'));
  press(makeKey('\n'));
  press(makeKey('i'));
  show();
  if (gfx.text.find("NOTES TO B /") == std::string::npos) std::fprintf(stderr, "%s", gfx.text.c_str());
  verify(gfx.text.find("NOTES TO B /") != std::string::npos, "HUB B import owner");
  if (gfx.text.find("IMPORT 1 NOTES") != std::string::npos) press(makeKey(27));
  press(altT);
  assert(!studio().anyOpen() && display.currentPageIndex() == WorkflowPages::kPattern);
  pair("gp-hub");
  // DX uses its dedicated route, never channel[10] or a drum destination.
  press(makeScan(GROOVEPUTER_DOWN));
  for (int channel : {-1, 2, 9, 8}) {
    routes.dxChannel = channel;
    GroovePuterMidi::publishPatternRouteView(routes);
    press(altT);
    show();
    if (channel < 7) {
      assert(!studio().anyOpen() && gfx.text.find("NO ROUTE") != std::string::npos);
    } else {
      assert(studio().hubOpen());
      const char* selected = channel == 9 ? "CH10 DX\n--\n--" : "CH09 SYNTH 2\n--\n--";
      assert(gfx.text.find(selected) != std::string::npos);
      press(altT);
      assert(!studio().anyOpen());
    }
    assert(!dev.writes);
  }
  routes.dxChannel = -1;
  GroovePuterMidi::publishPatternRouteView(routes);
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
  routes.channel[0] = 7;
  GroovePuterMidi::publishPatternRouteView(routes);
  engine.sceneManager().currentScene().materialSlots[0][0].id = {42};
  PhraseRuntime::RuntimeSynthEventBuffer local{};
  local.lengthTicks = 384;
  local.count = 4;
  dev.notesByPart[0].clear();
  for (int i = 0; i < 4; ++i) {
    auto& note = local.events[i];
    note.startTick = i * 96;
    note.durationSubticks = 48 * 16;
    note.note = 60 + i * 2;
    note.velocity = 88 + i * 8;
    dev.notesByPart[0].push_back({uint8_t(i * 480 / 128), uint8_t(i * 480 % 128),
                                  0, note.note, note.velocity, 64, 1, 112});
  }
  assert(SynthSequencerPage::replaceMelodyFor(engine, guard, 0, local));
  const auto afterInstall = GroovePuterUndo::undoOwner().committedRevision();
  auto checkList = [&](const char* name) {
    for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
      UI::currentStyle = style;
      show();
      capture(name);
      assert(gfx.text.find("V88") != std::string::npos);
      bool overview = false;
      int rows = 0;
      for (const auto& f : gfx.fills) {
        if (f.w == 232 && f.h == 2) {
          overview = true;
          assert(f.y == Layout::CONTENT.y + 68);
          for (const auto& box : gfx.boxes)
            assert(box.y >= f.y + 3 || box.y + box.h <= f.y - 1);
        }
        if (f.h == 3 && f.y == Layout::CONTENT.y + 15 + rows * 11) {
          assert(f.x == 62 + (174 * rows) / 4 && f.w >= 21 && f.w <= 22);
          ++rows;
        }
      }
      assert(overview && rows == 4);
    }
  };
  for (int count : {0, 1, 5, 6, 127}) {
    const int last = std::max(0, count - 1);
    assert(PhraseNotesView::scroll(0, last, count) == std::max(0, count - 5));
    assert(PhraseNotesView::scroll(35, 0, count) == 0);
  }
  for (bool list : {false, true}) {
    for (char key : {'c', 'v'})
      assert(UIInput::melodyNav(makeKey(key, false, true), list) == UIInput::MelodyNav::None);
  }
  show();
  press(makeKey('v'));
  checkList("gp-list");
  press(altT);
  pumpMelody();
  checkList("sq-list");
  press(makeScan(GROOVEPUTER_DOWN));
  assert(editor().focusIndex() == 1);
  press(makeKey('v'));
  press(makeKey('v'));
  assert(editor().focusIndex() == 1);
  press(altT);
  press(makeScan(GROOVEPUTER_DOWN));
  show();
  assert(gfx.text.find("V96") != std::string::npos);
  press(altT);
  pumpMelody();
  assert(editor().focusIndex() == 1);
  press(altT);
  const auto checkRoll = [&](const char* name) {
    for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
      UI::currentStyle = style;
      show();
      capture(name);
      assert(gfx.text.find(std::string(name) != "gp-roll" ? "VEL 96" : "V96") != std::string::npos);
      const bool localRoll = std::string(name) == "gp-roll";
      const int top = localRoll ? 35 : 20;
      constexpr int height = 6;
      const int firstNoteRow = localRoll ? 8 : 11;
      int rows = 0;
      unsigned bodies = 0;
      for (const auto& f : gfx.fills) {
        const bool lane = localRoll ? f.x == 16 && f.w == 224 && f.h == height
                                    : f.x == 12 && f.w == 4 && f.h == height - 1;
        if (lane && f.y == top + rows * height) ++rows;
        for (int i = 0; i < 4; ++i)
          if (f.x == 16 + i * 56 && f.y == top + (firstNoteRow - 2 * i) * height &&
              f.w == 28 && f.h == height - 1) bodies |= 1u << i;
      }
      if (localRoll) {
        assert(gfx.text.find("OPT STEPS") != std::string::npos);
        assert(gfx.text.find("SYNTH A") != std::string::npos);
        assert(gfx.text.find("1\n2\n3\n4\n5\n6\n7\n8\n9\n0\n") != std::string::npos);
        assert(top + rows * height < Layout::PERFORMANCE_HUD.y);
      }
      if (std::string(name) == "sq-roll-compact") {
        unsigned compact = 0;
        for (const auto& f : gfx.fills)
          for (int i = 0; i < 4; ++i)
            if (f.x == 5 + 231 * i / 4 && f.y == 35 + (8 - 2*i) * 5 &&
                f.w == (231 * (2*i + 1) / 8 - 231 * i / 4) && f.h == 4) compact |= 1u << i;
        assert(compact == 15);
        assert(gfx.text.find("SEQTRAK MELODY") != std::string::npos);
      } else assert(rows == (localRoll ? 12 : 17) && bodies == 15);
    }
  };
  press(makeKey('v'));
  checkRoll("gp-roll");
  assert(gfx.text.find("MEL A1*") != std::string::npos);
  press(altT);
  pumpMelody();
  checkRoll("sq-roll");
  const auto writesBeforeSettings = dev.writes;
  press(makeKey('e', true));
  pair("sq-pitch");
  assert(gfx.text.find("NOTE SETTINGS") != std::string::npos);
  press(makeScan(GROOVEPUTER_DOWN));
  press(makeScan(GROOVEPUTER_DOWN));
  pair("sq-velocity");
  assert(gfx.text.find("VEL") != std::string::npos);
  int bars = 0;
  for (const auto& f : gfx.fills)
    if (f.w == 3 && f.y >= 80 && f.y + f.h == 89) ++bars;
  assert(bars == 4);
  press(makeScan(GROOVEPUTER_RIGHT));
  pair("sq-velocity-change");
  assert(gfx.text.find("VEL 96>101") != std::string::npos);
  press(makeKey(27));
  show();
  assert(gfx.text.find("NOTE SETTINGS") == std::string::npos);
  assert(dev.writes == writesBeforeSettings);
  for (const auto& f : gfx.fills) assert(!(f.w == 3 && f.y >= 80 && f.y + f.h == 89));
  press(makeKey('e', true));
  show();
  assert(gfx.text.find("NOTE SETTINGS") != std::string::npos);
  assert(gfx.text.find("SEQTRAK MELODY") != std::string::npos);
  press(makeKey(27));
  checkRoll("sq-roll");
  press(makeKey(27));
  checkRoll("gp-roll");
  // Direct entry into Studio keeps its transport and compact editing layout.
  studio().openView(StudioView::Melody, engine, guard, 0, 7);
  pumpMelody();
  show();
  if (gfx.text.find("16 STEPS") != std::string::npos) press(makeKey('v'));
  if (editor().focusIndex() != 1) press(makeScan(GROOVEPUTER_RIGHT));
  checkRoll("sq-roll-compact");
  press(makeKey(27));
  checkRoll("gp-roll");
  press(makeKey('e', true));
  press(altT);
  show();
  assert(!studio().anyOpen() && gfx.text.find("LENGTH") != std::string::npos);
  press(makeKey(27));
  press(altT);
  pumpMelody();
  press(makeKey('v'));
  pair("sq-list-return");
  press(altT);
  checkRoll("gp-roll");
  assert(!dev.writes && afterInstall == GroovePuterUndo::undoOwner().committedRevision());
  const bool kick = engine.isTrackActive(2);
  press(altT);
  pumpMelody();
  press(makeKey('4', false, false, true));
  show();
  assert(engine.isTrackActive(2) != kick && gfx.text.find("GP MUTE") != std::string::npos);
  int cc23 = 0;
  quickMidi().service(now++, true, false, false,
      [](uint8_t, uint8_t, uint8_t) { return true; },
      [](uint8_t, uint8_t, uint8_t) { return true; },
      [&](uint8_t, uint8_t cc, uint8_t) { cc23 += cc == 23; return true; });
  assert(!cc23 && !dev.writes);
  press(makeKey('4', false, false, true));
  assert(engine.isTrackActive(2) == kick);
  press(altT);
  // An unmatched D4 must not silently select the held C4 for a destructive action.
  dev.notesByPart[0] = {{0, 0, 0, 60, 88, 64, 7, 64}};
  press(altT);
  pumpMelody();
  assert(editor().focusStep() == 4 && editor().focusIndex() == -1);
  press(makeKey(8));
  assert(editor().focusIndex() == -1);
  press(makeKey('e', true));
  assert(editor().newNoteWindowOpen());
  press(makeKey(27));
  press(makeKey('c'));
  assert(editor().focusIndex() == 0);
  press(altT);

  // A position alone cannot distinguish two notes starting at the same tick.
  auto chord = local;
  chord.count = 2;
  chord.events[1].startTick = 0;
  chord.events[1].note = 64;
  assert(SynthSequencerPage::replaceMelodyFor(engine, guard, 0, chord));
  dev.notesByPart[0] = {{0, 0, 0, 60, 88, 64, 1, 112}, {0, 0, 0, 64, 96, 64, 1, 112}};
  press(makeKey('v'));
  press(makeScan(GROOVEPUTER_UP));
  press(makeScan(GROOVEPUTER_DOWN));
  press(makeKey('v'));
  show();
  assert(gfx.text.find("E4 L") != std::string::npos);
  press(altT);
  pumpMelody();
  assert(editor().focusIndex() == 1);
  press(altT);
  press(makeKey('e', true));
  show();
  assert(gfx.text.find("B1 E4") != std::string::npos);
  press(makeKey(27));
  press(makeKey('c'));
  show();
  assert(gfx.text.find("C4 L") != std::string::npos);
  press(makeKey('c'));
  show();
  assert(gfx.text.find("E4 L") != std::string::npos);
  press(makeKey(8));
  assert(engine.currentPhraseBuffer(0).count == 1);
  assert(engine.currentPhraseBuffer(0).events[0].note == 60);
  PhraseRuntime::RuntimeSynthEventBuffer longPhrase{};
  longPhrase.lengthTicks = 8 * 384;
  longPhrase.count = 2;
  longPhrase.events[0].startTick = 7 * 384 - 24;
  longPhrase.events[0].note = 60;
  longPhrase.events[0].durationSubticks = 48 * 16;
  longPhrase.events[1].startTick = 8 * 384 - 12;
  longPhrase.events[1].note = 66;
  longPhrase.events[1].durationSubticks = 12 * 16;
  assert(SynthSequencerPage::replaceMelodyFor(engine, guard, 0, longPhrase));
  const auto beforeZoom = GroovePuterUndo::undoOwner().committedRevision();
  press(makeKey('g', false, true));
  for (int i = 0; i < 256; ++i) press(makeScan(GROOVEPUTER_RIGHT));
  show();
  assert(gfx.text.find("SNAP 1/32") != std::string::npos);
  assert(gfx.text.find("BAR 8/8") != std::string::npos);
  bool carried = false, last = false;
  for (const auto& f : gfx.fills) {
    carried |= f.x == 16 && f.w == 14 && f.h == 5;
    last |= f.x == 233 && f.w == 7 && f.h == 5;
  }
  assert(carried && last);
  auto zoom = makeKey('j');
  zoom.shift = true;
  for (const char* label : {"Z2", "Z4", "Z1"}) {
    press(zoom);
    show();
    assert(gfx.text.find(label) != std::string::npos);
    if (std::string(label) == "Z4") {
      bool visible = false;
      for (const auto& f : gfx.fills) {
        if (f.x != 238 || f.w != 2 || f.h != 5) continue;
        SDL_Rect area{238, f.y, 1, 1};
        uint32_t pixel{};
        auto* renderer = SDL_GetRenderer(SDL_GetWindowFromID(1));
        assert(SDL_RenderReadPixels(renderer, &area, SDL_PIXELFORMAT_ARGB8888,
                                    &pixel, sizeof(pixel)) == 0);
        visible = (pixel & 0xffffffu) == UI::themePalette().text.color24();
      }
      verify(visible, "last 1/32 note visible at Z4");
    }
  }
  assert(beforeZoom == GroovePuterUndo::undoOwner().committedRevision());
  assert(!dev.writes);

  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    display.goToPage(WorkflowPages::kArrange);
    press(altT);
    show();
    assert(!studio().anyOpen() && gfx.text.find("Mark 4:") != std::string::npos);
    const auto mark = GroovePuterState::sceneRevisionSnapshot().currentRevision;
    press(held);
    verify(mark == GroovePuterState::sceneRevisionSnapshot().currentRevision, "repeated SONG marker");
    gfx.boxes.clear();
    UI::UiStatusSnapshot status;
    status.bar = status.totalBars = 1024;
    status.liveMixLocked = true;
    status.dirty = true;
    status.bpm = 240;
    status.clock = UI::UiStatusClock::File;
    EditorHeader::transport(gfx, Layout::HEADER, status, "SEQTRAK MELODY");
    assert(gfx.boxes.size() == 2);
    assert(gfx.boxes[0].x + gfx.boxes[0].w + 3 <= gfx.boxes[1].x);
  }
  // Both synth pages must keep the temporary STEPS choice across redraws,
  // including a control service triggered by the other voice. The next
  // Song row still owns its saved Melody, even when it repeats this slot.
  engine.stop();
  engine.setSongMode(false);
  engine.setSongLength(2);
  UIEvent opt{};
  opt.event_type = GROOVEPUTER_APPLICATION_EVENT;
  opt.app_event_type = GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE;
  for (int voice : {0, 1}) {
    assert(SynthSequencerPage::replaceMelodyFor(engine, guard, voice, local));
    assert(engine.acceptMaterialWorking(voice) == MiniAcid::AcceptResult::Accepted);
    const auto track = voice == 0 ? SongTrack::SynthA : SongTrack::SynthB;
    const int slot = songPatternFromPageBankIndex(engine.currentPageIndex(),
        engine.current303BankIndex(voice), engine.display303LocalPatternIndex(voice));
    engine.setSongPattern(0, track, slot);
    engine.setSongPattern(1, track, slot);
  }
  engine.setSongMode(true);
  engine.setSongPosition(0);
  const auto beforeOpt = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  for (int voice : {0, 1}) {
    display.goToPage(voice == 0 ? WorkflowPages::kSynthA : WorkflowPages::kSynthB);
    UI::showToast("", 0);
    pair(voice == 0 ? "roll-a" : "roll-b");
    assert(gfx.text.find("OPT STEPS") != std::string::npos);
    press(opt);
    engine.serviceSongMaterial();
    pair(voice == 0 ? "steps-a" : "steps-b");
    assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Pattern);
    assert(gfx.text.find("BANK") != std::string::npos);
    assert(gfx.text.find("OPT MELODY") != std::string::npos);
    assert(gfx.text.find("1\n2\n3\n4\n5\n6\n7\n8\n9\n0\n") != std::string::npos);
    press(makeKey('r', true));
    show();
    assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Phrase);
    press(opt);
    show();
  }
  for (int voice : {0, 1})
    assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Pattern);
  assert(beforeOpt == GroovePuterState::sceneRevisionSnapshot().currentRevision);
  engine.setSongPosition(1);
  for (int voice : {0, 1})
    assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Phrase);
  assert(!failures);
  std::filesystem::remove_all(root);
  std::puts("Linked editor navigation PASS");
}
