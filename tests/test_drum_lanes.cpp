// Real keyboard and display: seven visible lanes, eight retained voices.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "tests/seqtrak_ui_screen.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/state/undo_owner.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

int main() {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setDrumEngine("808");
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay ui(screen, engine, keyboard);
  ui.dismissSplash();
  ui.goToPage(WorkflowPages::kPattern);
  UI::currentStyle = VisualStyle::MINIMAL;
  auto key = [&](char c, bool ctrl = false, bool alt = false, bool fn = false) {
    UIEvent event{};
    event.event_type = GROOVEPUTER_KEY_DOWN;
    event.key = c;
    event.ctrl = ctrl;
    event.alt = alt;
    event.meta = fn;
    assert(ui.handleEvent(event));
  };
  auto nav = [&](KeyScanCode code, bool ctrl = false) {
    UIEvent event{};
    event.event_type = GROOVEPUTER_KEY_DOWN;
    event.scancode = code;
    event.ctrl = ctrl;
    assert(ui.handleEvent(event));
  };
  auto app = [&](ApplicationEventType type) {
    UIEvent event{};
    event.event_type = GROOVEPUTER_APPLICATION_EVENT;
    event.app_event_type = type;
    assert(ui.handleEvent(event));
  };
  auto undo = [&] { app(GROOVEPUTER_APP_EVENT_UNDO); };
  auto capture = [&](const char* name, const char* label) {
    UI::showToast("", 0);
    screen.text.clear();
    ui.update();
    if (screen.text.find(label) == std::string::npos) {
      std::fprintf(stderr, "%s missing %s\n%s\n", name, label, screen.text.c_str());
      std::abort();
    }
    if (auto* path = std::getenv("GP_DX_SCREEN"))
      screen.capture(std::string(path) + "/" + name + ".bmp");
  };
  key('4', false, false, true);
  auto& scene = engine.sceneManager().currentScene();
  auto& pat = scene.drumBanks[engine.currentDrumBankIndex()].patterns[engine.currentDrumPatternIndex()];
  pat = DrumPatternSet{};
  // Navigation clamps to the seven visible rows, in project key order.
  nav(GROOVEPUTER_UP);
  for (int voice : {0, 1, 7, 2, 3, 4, 5}) {
    key('\n');
    assert(pat.voices[voice].steps[0].hit);
    nav(GROOVEPUTER_DOWN);
  }
  assert(!pat.voices[6].steps[0].hit);
  auto& mid = pat.voices[4].steps;
  auto& rim = pat.voices[6].steps;
  auto& high = pat.voices[5].steps;
  key('v');
  assert(high[0].isCymbal());
  capture("drums-cymbal", "V CYM 01");
  undo();
  assert(!high[0].isCymbal());
  undo();
  assert(high[0].isCymbal());

  // The fifth step field is reachable with Up from PROB, even on a rest.
  nav(GROOVEPUTER_RIGHT);
  key('e', false, true);
  nav(GROOVEPUTER_UP);
  nav(GROOVEPUTER_RIGHT);
  assert(high[1].isCymbal() && !high[1].hit);
  capture("drums-tone", "TONE");
  key('\b');
  assert(!high[1].isCymbal());
  key('v');
  key('\n');
  key('\n');
  assert(high[1].hit && high[1].isCymbal());

  // Select the empty rim before Enter. Whole-step exchange preserves both
  // the customized rest and the quiet, inactive backing step.
  nav(GROOVEPUTER_UP);
  mid[1].velocity = 88;
  mid[1].timing = -4;
  mid[1].probability = 35;
  mid[1].fx = DRUM_FX_ROLL;
  mid[1].fxParam = 3;
  rim[1].velocity = 97;
  key('v');
  assert(mid[1].prefersRim() && !mid[1].hit && !rim[1].hit);
  key('\n');
  key('a');
  assert(rim[1].hit && rim[1].accent && !mid[1].hit);
  assert(rim[1].timing == -4 && rim[1].velocity == 88 && mid[1].velocity == 97);
  capture("drums-rim", "V RIM 02");
  DrumStep saved = rim[1];
  key('v');
  assert(std::memcmp(&mid[1], &saved, sizeof(saved)) == 0 && !rim[1].hit);
  undo();
  assert(std::memcmp(&rim[1], &saved, sizeof(saved)) == 0);

  // A dx.11 Rim has no explicit rest preference. Backspace then Enter
  // should restore its voice and settings, just like toggling Enter twice.
  mid[1].setPrefersRim(false);
  key('\b');
  assert(!mid[1].hit && !rim[1].hit && mid[1].prefersRim());
  key('\n');
  assert(!mid[1].hit && rim[1].hit && rim[1].velocity == saved.velocity);
  rim[1].accent = saved.accent;

  // Old simultaneous hits remain independently editable. Switching focus
  // does not occupy Undo, nor does it rewrite any byte of the pattern.
  nav(GROOVEPUTER_RIGHT);
  mid[2].hit = rim[2].hit = true;
  mid[2].velocity = 78;
  rim[2].velocity = 92;
  const auto beforeFocus = pat;
  GroovePuterUndo::undoOwner().clear();
  key('v');
  assert(!std::memcmp(&pat, &beforeFocus, sizeof(pat)));
  assert(!GroovePuterUndo::undoOwner().hasUndo());
  capture("drums-layers", "V 2/2 RIM 03");
  key('e', false, true);
  capture("drums-layer-edit", "LAYER 2/2");
  nav(GROOVEPUTER_LEFT);
  assert(rim[2].probability == 95 && mid[2].probability == 100);
  key('\n');
  key('v');
  undo();
  assert(!std::memcmp(&pat, &beforeFocus, sizeof(pat)));
  const bool active = engine.isTrackActive(6);
  const bool rimActive = engine.isTrackActive(8);
  key('m');
  assert(engine.isTrackActive(6) != active && engine.isTrackActive(8) == rimActive);
  key('m');
  key('v');
  key('\b');
  assert(mid[2].hit && !rim[2].hit);
  undo();
  assert(mid[2].hit && rim[2].hit);

  // Select P1+P2, copy both rows one column right, then rotate only P2.
  nav(GROOVEPUTER_DOWN, true);
  high[2].hit = true;
  high[2].setCymbal(true);
  app(GROOVEPUTER_APP_EVENT_COPY);
  nav(GROOVEPUTER_RIGHT);
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(mid[3].hit && rim[3].hit && high[3].isCymbal() && high[3].hit);
  assert(mid[3].velocity == 78 && rim[3].velocity == 92);
  key('k', true);
  assert(high[4].isCymbal() && !mid[4].hit && !rim[4].hit);
  undo();
  nav(GROOVEPUTER_UP);
  key('k', true);
  assert(mid[4].hit && rim[4].hit && !high[4].hit);
  undo();

  // Pattern paste restores all hit metadata, leaving Song ownership in place.
  app(GROOVEPUTER_APP_EVENT_COPY);
  pat = DrumPatternSet{};
  pat.voices[0].steps[0].unused = 1;
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(pat.voices[0].steps[0].unused == 1);
  assert(mid[1].prefersRim() && high[1].isCymbal());
  assert(!std::memcmp(&rim[1], &saved, sizeof(saved)));
  assert(mid[3].hit && rim[3].hit);

  // A range on one visible row changes only editable tones. The other
  // layer, coincident hits and per-voice service flags survive both ways.
  mid[4].hit = true;
  mid[4].unused = 1;
  rim[4].unused = 2;
  mid[4].velocity = 72;
  nav(GROOVEPUTER_RIGHT);
  nav(GROOVEPUTER_LEFT, true);
  const auto beforeRange = pat;
  key('v');
  assert(mid[3].hit && rim[3].hit && !mid[4].hit && rim[4].hit);
  assert((mid[4].unused & 1) && rim[4].unused == 2 && rim[4].velocity == 72);
  undo();
  assert(!std::memcmp(&pat, &beforeRange, sizeof(pat)));
  // Copying two simultaneous sounds to a one-voice lane is rejected.
  app(GROOVEPUTER_APP_EVENT_COPY);
  nav(GROOVEPUTER_DOWN);
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(!std::memcmp(&pat, &beforeRange, sizeof(pat)));
  nav(GROOVEPUTER_UP);
  key('\b');
  assert(!mid[3].hit && !rim[3].hit && !mid[4].hit && high[3].hit);
  undo();
  assert(!std::memcmp(&pat, &beforeRange, sizeof(pat)));

  engine.setDrumEngine("606");
  capture("drums-606", "V 2/2 CYM 04");
  for (int i = 0; i < 3; ++i) nav(GROOVEPUTER_UP);
  capture("drums-clap", "CLP MIDI");
  engine.setDrumEngine("KPR77");
  for (int i = 0; i < 3; ++i) nav(GROOVEPUTER_DOWN);
  nav(GROOVEPUTER_RIGHT);
  mid[4] = DrumStep{};
  mid[4].setPrefersRim(true);  // a saved 808 rest with the rim preselected
  const auto kprBefore = pat;
  key('v');
  assert(!std::memcmp(&pat, &kprBefore, sizeof(pat)));
  key('e', false, true);
  capture("drums-kpr", "PROB");
  assert(screen.text.find("TONE") == std::string::npos);
  key('\n');
  key('\n');
  assert(mid[4].hit && !rim[4].hit);
  nav(GROOVEPUTER_LEFT);
  capture("drums-kpr-layers", "V 2/2 RIM MIDI");
  key('v');
  capture("drums-kpr-mid", "V 1/2 MID TOM");
  UI::currentStyle = VisualStyle::RETRO_CLASSIC;
  capture("drums-retro", "V 1/2 MID TOM");
  UI::currentStyle = VisualStyle::AMBER;
  capture("drums-amber", "V 1/2 MID TOM");
  std::puts("Seven drum lanes and per-step tones: PASS");
}
