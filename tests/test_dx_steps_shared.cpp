#include "legacy_generation_fixture.h"
#include <cassert>
#include <cstring>
#include "tests/seqtrak_ui_screen.h"
#include "src/ui/pages/pattern_edit_page.h"
#include "src/ui/ui_common.h"
#include "src/state/generation_request_state.h"
#include "src/state/generation_shape_state.h"

SerialMock Serial;
SDMock SD;

int main() {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  auto& scene = engine.sceneManager().currentScene();
  auto& dx = scene.dx;
  dx = {};
  engine.set303PatternIndex(1, 4);
  const int bSlot = engine.current303PatternIndex(1);
  const int bBank = engine.current303BankIndex(1);
  const auto before = scene;
  Screen screen;
  screen.begin();
  PatternEditPage page(screen, engine, {}, 2);
  page.setBoundaries({0, 16, 240, 100});
  auto key = [&](char ch, bool ctrl = false, bool alt = false,
                 KeyScanCode scan = GROOVEPUTER_NO_SCANCODE) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = ch;
    e.scancode = scan;
    e.ctrl = ctrl;
    e.alt = alt;
    return page.handleEvent(e);
  };
  auto arrow = [&](KeyScanCode scan, bool ctrl = false) {
    assert(key(0, ctrl, false, scan));
  };
  auto app = [&](ApplicationEventType type) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_APPLICATION_EVENT;
    e.app_event_type = type;
    assert(page.handleEvent(e));
  };
  auto draw = [&] {
    screen.text.clear();
    page.tick();
    page.draw(screen);
  };

  assert(key('l') && page.pairView() && engine.pairPlayActive(2));
  arrow(GROOVEPUTER_DOWN);
  arrow(GROOVEPUTER_DOWN);
  assert(page.cursorOnNextSlot());
  assert(key('n') && key('q') && key('n'));
  assert(dx.patterns[1].steps[0].note == 60 && !dx.patterns[0].steps[0].note);
  draw();
  assert(key('z', true) && !dx.patterns[1].steps[0].note);
  assert(key('l') && !page.pairView() && !engine.pairPlayActive(2));

  // Both halves of the DX bank must use DX's persisted selection.
  assert(key('2', true) && dx.selected == 8);
  assert(key('i') && dx.selected == 15);
  assert(page.activePatternCursor() == 7);
  assert(key('b') && dx.selected == 7);
  assert(key('2', true) && dx.selected == 15);
  assert(!key('\t'));
  assert(!key('-'));
  assert(engine.current303PatternIndex(1) == bSlot && engine.current303BankIndex(1) == bBank);

  // NOTE ENTRY and normal editing share the same 2 x 8 cursor.
  auto& steps = dx.patterns[15].steps;
  assert(key('n') && page.noteEntryActive());
  assert(key('q') && steps[0].note == 60 && dx.selected == 15);
  assert(key('\n') && page.activePatternStep() == 1);
  assert(key('g') && steps[1].note == 52);
  assert(key('=') && key('g') && steps[1].note == 64);
  arrow(GROOVEPUTER_DOWN);
  assert(page.activePatternStep() == 9);
  assert(key('c') && steps[9].note == 64);
  assert(key('n') && !page.noteEntryActive());
  arrow(GROOVEPUTER_UP);
  arrow(GROOVEPUTER_LEFT, true);
  assert(page.hasSelection() && page.isStepSelected(0) && page.isStepSelected(1));
  assert(key('a') && steps[0].note == 61 && steps[1].note == 65);
  assert(key('z', true) && steps[0].note == 60 && steps[1].note == 64);
  app(GROOVEPUTER_APP_EVENT_UNDO);
  assert(steps[0].note == 61 && steps[1].note == 65);

  // A DX step only stores velocity and gate in addition to pitch.
  assert(key('e', false, true) && page.stepSettingsOpen());
  draw();
  assert(screen.text.find("VEL") != std::string::npos);
  assert(screen.text.find("GATE") != std::string::npos);
  assert(screen.text.find("PROB") == std::string::npos);
  arrow(GROOVEPUTER_RIGHT);
  arrow(GROOVEPUTER_DOWN);
  arrow(GROOVEPUTER_LEFT);
  assert(steps[0].velocity == 105 && steps[1].velocity == 105);
  assert(steps[0].gate == 17 && steps[1].gate == 17);
  assert(key('\n') && !page.stepSettingsOpen());

  // Copy and move a locked selection, including the MIDI gate.
  app(GROOVEPUTER_APP_EVENT_COPY);
  arrow(GROOVEPUTER_DOWN);
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(!page.hasSelection() && steps[8].note == 61 && steps[9].note == 65);
  assert(steps[8].gate == 17 && steps[9].velocity == 105);
  assert(key('a', true) && page.isStepSelected(15));
  assert(key('c', true));
  assert(key('q') && dx.selected == 8);
  assert(key('v', true));
  assert(!std::memcmp(steps, dx.patterns[8].steps, sizeof(steps)));
  assert(key('\b', true));
  assert(dx.patterns[8].steps[0].note == 0);
  app(GROOVEPUTER_APP_EVENT_UNDO);
  assert(dx.patterns[8].steps[0].note == 61);
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC,
                     VisualStyle::AMBER}) {
    UI::currentStyle = style;
    draw();
    assert(screen.text.find("C#4") != std::string::npos);
    assert(screen.text.find("F4") != std::string::npos);
  }

  // A/B working-copy discard must never fall through to a DX step deletion.
  page.setContext(0);
  assert(key('\b', false, true));
  assert(dx.patterns[8].steps[0].note == 61);
  assert(key('k', true) && dx.patterns[8].steps[1].gate == 17);
  assert(dx.patterns[8].steps[0].note == 0);
  assert(key('z', true));
  assert(dx.patterns[8].steps[0].note == 61);
  assert(key('e', false, true));
  arrow(GROOVEPUTER_DOWN);
  for (int i = 0; i < 12; ++i) arrow(GROOVEPUTER_RIGHT);
  assert(dx.patterns[8].steps[0].gate == 24);
  assert(key('\b') && dx.patterns[8].steps[0].gate == 18);
  app(GROOVEPUTER_APP_EVENT_UNDO);
  assert(dx.patterns[8].steps[0].gate == 24);
  for (int i = 0; i < 7; ++i) arrow(GROOVEPUTER_LEFT);
  assert(key(27) && !page.stepSettingsOpen());

  // DX generation may fill only an empty slot, and cannot undo a synth edit.
  assert(key('g') && !std::memcmp(steps, dx.patterns[8].steps, sizeof(steps)));
  assert(key('w') && dx.selected == 9);
  assert(key('g'));
  int count = 0;
  for (const auto& step : dx.patterns[9].steps) if (step.note) ++count;
  assert(count > 1);
  assert(key('z', true));
  for (const auto& step : dx.patterns[9].steps) assert(!step.note);
  assert(key('z', true));
  // The project's LONG setting should produce full gates for this one-bar
  // part. P changes generation level outside entry and writes a pitch inside.
  assert(key('e') && dx.selected == 10);
  GroovePuterState::setGenerationNoteLength(GroovePuterState::GenerationNoteLength::Long);
  assert(key('g'));
  bool fullGate = false;
  for (const auto& step : dx.patterns[10].steps) {
    if (!step.note) continue;
    assert(step.velocity > 0 && step.velocity <= 127);
    assert(step.gate > 0 && step.gate <= 24);
    fullGate |= step.gate == 24;
  }
  assert(fullGate);
  const auto level = GroovePuterState::currentGenerationLevel();
  assert(key('p') && GroovePuterState::currentGenerationLevel() != level);
  const auto next = GroovePuterState::currentGenerationLevel();
  assert(key('n') && key('p') && dx.patterns[10].steps[0].note == 81);
  assert(GroovePuterState::currentGenerationLevel() == next);
  assert(key('n'));
  assert(!std::memcmp(before.synthABanks, scene.synthABanks, sizeof(scene.synthABanks)));
  assert(!std::memcmp(before.synthBBanks, scene.synthBBanks, sizeof(scene.synthBBanks)));
  assert(!std::memcmp(before.drumBanks, scene.drumBanks, sizeof(scene.drumBanks)));
  assert(!std::memcmp(before.songs, scene.songs, sizeof(scene.songs)));
  assert(engine.current303PatternIndex(1) == bSlot && engine.current303BankIndex(1) == bBank);
  PatternEditPage synth(screen, engine, {}, 1);
  UIEvent edit{};
  edit.event_type = GROOVEPUTER_KEY_DOWN;
  edit.key = 'a';
  assert(synth.handleEvent(edit));
  const auto edited = engine.synthPatternForDisplay(1);
  app(GROOVEPUTER_APP_EVENT_UNDO);
  assert(!std::memcmp(&engine.synthPatternForDisplay(1), &edited, sizeof(edited)));
  assert(GroovePuterUndo::undoOwner().kind() == GroovePuterUndo::UndoKind::Pattern);
}
