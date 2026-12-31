// Local DRUMS only. Link like test_rhythm_browser_engine; use SDL_VIDEODRIVER=offscreen.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "seqtrak_ui_screen.h"
#include "src/state/scene_revision.h"
#include "src/ui/pages/drum_sequencer_page.h"
#include "src/ui/undo_ux.h"

SerialMock Serial;
SDMock SD;

static bool sameVoices(const DrumPatternSet& a, const DrumPatternSet& b) {
  return std::memcmp(a.voices, b.voices, sizeof(a.voices)) == 0;
}

int main() {
  Screen gfx;
  gfx.begin();
  UI::currentStyle = VisualStyle::MINIMAL;
  MiniAcid engine(44100.0f, nullptr);
  engine.init();
  engine.setSongMode(false);
  auto& manager = engine.sceneManager();
  manager.setCurrentBankIndex(0, 1);
  manager.setCurrentDrumPatternIndex(2);
  auto& live = manager.currentScene().drumBanks[1].patterns[2];
  for (auto& voice : live.voices) {
    voice.steps[0].hit = true;
    voice.steps[0].velocity = 1;
    voice.steps[0].fxParam = 73;
  }
  live.voices[5].steps[0].setCymbal(true);
  live.voices[0].steps[0].unused=1;
  live.groove.swing = 0.25f;
  live.lanes[0].targetParam = DRUM_AUTOMATION_REVERB_MIX;
  live.lanes[0].nodeCount = 1;
  const DrumPatternSet before = live;
  auto& history = GroovePuterUndo::undoOwner();
  history.clear();

  DrumSequencerPage page(gfx, engine, AudioGuard{});
  page.setBoundaries(Rect{0, 0, 240, 135});
  page.onEnter(0);
  auto press = [&](char key, KeyScanCode scan = GROOVEPUTER_NO_SCANCODE) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    e.scancode = scan;
    e.alt = key == 'r';
    e.ctrl = key == 'z';
    if (e.ctrl) assert(GroovePuterUndoUx::promoteUndoShortcut(e));
    assert(page.handleEvent(e));
  };
  auto draw = [&](bool hints = false) {
    gfx.text.clear();
    gfx.boxes.clear();
    gfx.fills.clear();
    gfx.outlines.clear();
    UI::setHintOverlayActive(hints);
    UI::UiShellFrameModel frame{};
    UI::beginShellFrameModel(frame);
    page.draw(gfx);
    UI::endShellFrameModel();
    assert(frame.panel == UI::Panel::Rhythms);
    UI::drawShellFooter(gfx, frame.footer);
    for (const auto& a : gfx.boxes) {
      for (const auto& b : gfx.boxes) {
        if (&a == &b || a.y != b.y) continue;
        assert(a.x + a.w <= b.x || b.x + b.w <= a.x);
      }
    }
    for (const char* word : {"APPLY", "ESC"}) {
      const auto pos = gfx.text.find(word);
      assert(pos != std::string::npos && gfx.text.find(word, pos + 1) == std::string::npos);
    }
  };
  const auto has = [&](const char* s) { return gfx.text.find(s) != std::string::npos; };

  press('r');
  draw();
  if (auto* dir = std::getenv("G1_SHOTS")) gfx.capture(std::string(dir)+"/rhythms.bmp");
  assert(has("ALL\n") && has("Straight Drive") && has("BPM") && has("TAB HEAR"));
  assert(has("B3") && has("ALL 7") && has("REPLACE"));
  assert(!has("VAR ") && !has("ATLAS") && !has("PRESET") && !has("VOCAB"));
  draw(true);  // holding H replaces the footer; it must not double the actions
  int variants = 0;
  for (int i = 0; i < RhythmBrowser::count(); ++i) {
    RhythmBrowser::Descriptor item{};
    assert(RhythmBrowser::descriptorAt(i, item));
    for (int v = 1; v <= item.variantCount; ++v) {
      if (v > 1) press(0, GROOVEPUTER_RIGHT);
      draw();
      assert(!has("ATLAS") && !has("PRESET") && !has("VOCAB"));
      if (item.variantCount > 1) {
        const auto label = "L/R VAR " + std::to_string(v) + "/" + std::to_string(item.variantCount);
        assert(has(label.c_str()));
      } else {
        assert(!has("VAR ") && !has("L/R"));
      }
      ++variants;
    }
    press(0, GROOVEPUTER_DOWN);
  }
  assert(variants == 84);

  // A is audible, B is queued and C is selected. Enter applies C immediately,
  // including muted lanes. Neither an audio tick nor a later UI retry may put B back.
  RhythmBrowser::Workspace scratch{};
  auto pattern = [&](int index) {
    RhythmBrowser::Descriptor d{};
    RhythmBrowser::Candidate c{};
    assert(RhythmBrowser::descriptorAt(index, d));
    assert(RhythmBrowser::materialize({d.source, d.stableId, 0, 0x52485954u, 0},
                                     scratch, c) == RhythmBrowser::Status::Ok);
    return c.drums;
  };
  auto first = pattern(0), queued = pattern(1), selected = pattern(2);
  selected.voices[0].steps[0].unused=1;
  assert(!sameVoices(first, selected) && !sameVoices(queued, selected));
  engine.setTrackMuted(3, true);  // pre-existing snare mute
  press('\t');
  engine.processSequencerEvents(0);
  assert(engine.auditionDrums_() && sameVoices(*engine.auditionDrums_(), first));
  press(0, GROOVEPUTER_DOWN);
  press(0, GROOVEPUTER_DOWN);
  press('4');  // kick
  press('9');  // both percussion layers
  assert(engine.isKickMuted() && !engine.isTrackActive(6) && !engine.isTrackActive(8));
  engine.processSequencerEvents(24);
  draw(true);
  assert(has("NOW"));
  draw();
  assert(has("PENDING NEXT BAR") && has("ENT APPLY NOW") && has("B3") && has("ALL 7"));
  assert(has("Hypnotic Sparse") && has("REPLACE") && has("TAB STOP"));
  assert(engine.auditionDrums_() && sameVoices(*engine.auditionDrums_(), first));
  assert(std::memcmp(&live, &before, sizeof(live)) == 0 && !history.hasUndo());
  press('\n');
  assert(engine.isPlaying() && !engine.auditionDrums_());
  assert(!engine.isKickMuted() && engine.isSnareMuted());
  assert(engine.isTrackActive(6) && engine.isTrackActive(8));
  assert(sameVoices(live, selected));
  assert(std::memcmp(live.lanes, before.lanes, sizeof(live.lanes)) == 0);
  assert(std::memcmp(&live.groove, &before.groove, sizeof(live.groove)) == 0);
  engine.processSequencerEvents(384);
  page.tick();
  assert(!engine.auditionDrums_() && sameVoices(live, selected));
  assert(history.undoDepth() == 1);

  // A pending Esc keeps a running mix and the prior Undo; from STOP it stops HEAR.
  for (bool playing : {true, false}) {
    if (!playing) engine.stop();
    const auto revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
    press('r');
    press('\t');
    press(0, GROOVEPUTER_DOWN);
    press('4');
    draw();
    assert(has("PENDING NEXT BAR") && engine.isKickMuted());
    press(0, GROOVEPUTER_ESCAPE);
    assert(engine.isPlaying() == playing && !engine.auditionDrums_());
    assert(!engine.isKickMuted() && engine.isSnareMuted());
    assert(sameVoices(live, selected) && history.undoDepth() == 1);
    assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revision);
  }
  press('z');
  assert(std::memcmp(&live, &before, sizeof(live)) == 0);
  assert(history.redoDepth() == 1);
  page.onExit();
  std::puts("G1 local RHYTHMS: PASS");
}
