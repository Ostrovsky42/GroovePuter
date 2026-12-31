// Alt+N on SYNTH A NOTES: a new, empty Melody in the current slot (0.9.17).
// Seed occupied slots, so Alt+R alone always
// starts from a copy of them; Alt+N starts from nothing. The slot's steps stay
// until the Melody is saved, and each step has its own Ctrl+Z.
#include <cassert>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "platform_sdl/scene_storage_sdl.h"
#include "platform_sdl/sdl_display.h"
#include "src/audio/pattern_paging.h"
#include "src/input/performance_keyboard.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/components/melody_roll_geometry.h"
#include "src/ui/ui_common.h"
#include "src/ui/arrangement_style.h"
#include "src/ui/workflow_mode.h"
#include "src/phrase/runtime_phrase_edit.h"
#include "src/state/material_version.h"
#include "src/state/synth_pattern_edit.h"
#include "src/ui/ui_clipboard.h"
#include "src/phrase/shared_melody_bar_clipboard.h"
#include "src/ui/phrase_chord_focus.h"
#include "src/ui/project_key.h"

#include "melody_shell_info.h"

SerialMock Serial;
SDMock SD;

namespace {

class NullGfx : public IGfx {
 public:
  std::vector<std::string> texts;
  static constexpr int stepWidth = MelodyRollGeometry::kGridWidth / MelodyRollGeometry::kStepsPerBar;
  int rows = 0, previewX = -1, previewY = -1;
  int whiteY = -1, blackY = -1, selectedY = -1;
  void resetFrame() {
    whiteY = blackY = selectedY = -1;
    texts.clear();
    rows = 0;
    previewX = previewY = -1;
  }
  bool has(const char* v) const {
    for (const auto& t : texts) if (t.find(v) != std::string::npos) return true;
    return false;
  }
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int x, int y, const char* s) override {
    if (!s || !*s) return;
    if (y == Layout::CONTENT.y + 10 && x >= 52 && x < 182)
      assert(x + textWidth(s) <= 182);
    if (std::strncmp(s, "SNAP ", 5) == 0)
      assert(x == 4 && y == Layout::PERFORMANCE_HUD.y && x + textWidth(s) <= 82);
    texts.push_back(s);
  }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int x, int y, int w, int h, IGfxColor) override {
    if (x == MelodyRollGeometry::kGridX && w == stepWidth && h == 5) selectedY = y;
    if (x >= MelodyRollGeometry::kGridX && w == stepWidth && h == 6) {
      previewX = x;
      previewY = y;
    }
  }
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int x, int y, int w, int h, IGfxColor color) override {
    if (x == 16 && w == 224 && h == 6 && y == 35 + rows * h) {
      ++rows;
      assert(y + h <= Layout::PERFORMANCE_HUD.y);
    }
    if (x == 0 && color.color24() == UI::melodyRollStyle(0).lit.color24()) {
      if (w == 16) whiteY = y;
      if (w == 8 && h == 5) blackY = y;
    }
  }
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* s) const override { return s ? std::strlen(s) * 6 : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

UIEvent altKey(char value) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = value;
  e.alt = true;
  return e;
}

int stepNotes(const SynthPattern& pattern) {
  int notes = 0;
  for (int i = 0; i < SynthPattern::kSteps; ++i) {
    if (pattern.steps[i].note >= 0) ++notes;
  }
  return notes;
}

}  // namespace

int main() {
  const auto root = std::filesystem::temp_directory_path() / "gp_test_new_empty_melody";
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("new_empty", 0);
  PatternPagingService::setProjectName("new_empty");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");

  MiniAcid engine{44100.0f, &storage};
  engine.init();
  engine.setSongMode(false);
  // Explicit occupied slots. A fresh device now boots into a blank project.
  for (int slot : {1, 3}) engine.sceneManager().editSynthPattern(0, slot).steps[0].note = 55;
  engine.set303PatternIndex(0, 3);  // A4
  // A builds chord tones in the project key: C major here.
  engine.sceneManager().currentScene().generatorParams.scaleRoot = 0;
  engine.sceneManager().currentScene().generatorParams.scale = MAJOR;
  const int stepsBefore =
      stepNotes(engine.sceneManager().currentScene().synthABanks[0].patterns[3]);
  assert(stepsBefore > 0);  // the fixture contains authored steps

  NullGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kSynthA);
  assert(!display.repeatsAltVertical());  // STEPS: Alt+Up/Down edits values

  auto altN = altKey('n');
  assert(display.handleEvent(altN));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  assert(engine.currentPhraseBuffer(0).count == 0);
  // Nothing is replaced until Alt+Enter: the slot still holds its steps.
  assert(!engine.isMelodySlot(0, 0, 3));
  assert(stepNotes(engine.sceneManager().currentScene().synthABanks[0].patterns[3]) ==
         stepsBefore);

  // The editor says which Melody this is and that it is not saved yet; the
  // status line says MEL, not the internal PHR.
  gfx.texts.clear();
  display.update();
  assert(gfx.has("MEL A4*"));
  assert(gfx.has("S-A MEL "));
  assert(gfx.rows == 12 && gfx.previewX == MelodyRollGeometry::kGridX);
  assert(gfx.has("STEP 1 C4  ENTER ADD"));
  assert(gfx.whiteY == gfx.previewY - 3 && gfx.blackY == -1);
  assert(gfx.has("SNAP 1/16 Z1"));
  assert(!gfx.has("MATERIAL"));
  checkMelodyInfo(gfx, "ALT+ENT SAVE  ALT+BS DISCARD");

  // Neither Roll nor List uses the FEEL overlay, so a stale HUD label is visible.
  UIEvent toggleView{};
  toggleView.event_type = GROOVEPUTER_KEY_DOWN;
  toggleView.key = 'v';
  assert(display.handleEvent(toggleView));
  gfx.resetFrame();
  display.update();
  assert(gfx.has("NO NOTES YET") && !gfx.has("SNAP "));
  assert(display.handleEvent(toggleView));
  gfx.resetFrame();
  display.update();
  assert(gfx.has("STEP 1 C4  ENTER ADD") && gfx.has("SNAP 1/16 Z1"));

  // Held Alt+Up/Down scrolls the Melody roll, so it repeats here; elsewhere
  // modified keys never repeat.
  assert(display.repeatsAltVertical());

  // ] on the Melody switches the workflow page, as everywhere; [ comes back.
  {
    const int before = display.currentPageIndex();
    UIEvent next{};
    next.event_type = GROOVEPUTER_KEY_DOWN;
    next.key = ']';
    display.handleEvent(next);
    assert(display.currentPageIndex() != before);
    UIEvent prev = next;
    prev.key = '[';
    display.handleEvent(prev);
    assert(display.currentPageIndex() == before);
    assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  }

  // Alt+H from the Melody opens the synth help at its MELODY block.
  auto altH = altKey('h');
  display.handleEvent(altH);
  gfx.texts.clear();
  display.update();
  assert(gfx.has("MELODY (Alt+R / Opt)") && gfx.has("Tab Next"));
  auto altH2 = altKey('h');
  display.handleEvent(altH2);

  // Alt+N again on an empty unsaved Melody is harmless: still empty, no error.
  auto altN2 = altKey('n');
  display.handleEvent(altN2);
  assert(engine.currentPhraseBuffer(0).count == 0);

  // Chords: Enter adds a note, H builds the key's triad on it in one press,
  // C cycles its notes and Up edits the chosen one.
  auto key = [](char value) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = value;
    return e;
  };
  auto scan = [](KeyScanCode value) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.scancode = value;
    return e;
  };
  auto enter = key('\n');
  display.handleEvent(enter);
  const auto& melody = engine.currentPhraseBuffer(0);
  assert(melody.count == 1);
  // STEPS can hide an unsaved Melody. Neither navigation nor NEW may
  // discard that draft or turn it into a new empty Melody.
  {
    const auto draft = melody;
    auto altR = altKey('r');
    assert(display.handleEvent(altR));
    assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
    for (auto attempt : {key('w'), key('b'), altKey('n')}) {
      assert(display.handleEvent(attempt));
      assert(engine.current303BankIndex(0) == 0);
      assert(engine.display303LocalPatternIndex(0) == 3);
      const auto* retained = engine.retainedWorkingMelody(0);
      assert(retained && RuntimePhraseEdit::same(draft, *retained));
      assert(engine.hasUnsavedWorkingMelody(0));
      assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
      assert(!engine.isMelodySlot(0, 0, 3));
      if (attempt.alt) {
        gfx.texts.clear();
        UI::drawToast(gfx);
        assert(gfx.has("ALT+R RETURN TO DRAFT"));
      }
    }
    assert(display.handleEvent(altR));
    assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
    assert(RuntimePhraseEdit::same(draft, melody));
  }
  const uint8_t rootNote = melody.events[0].note;
  auto left = scan(GROOVEPUTER_LEFT);
  display.handleEvent(left);
  auto h1 = key('h');
  display.handleEvent(h1);
  assert(melody.count == 3);
  for (uint16_t i = 0; i < 3; ++i) {
    assert(melody.events[i].startTick == melody.events[0].startTick);
  }
  {
    using namespace GroovePuterRhythm;
    const int third = PhraseChordFocus::chordToneAbove(rootNote, true, 0, kScaleMajor);
    const int fifth = PhraseChordFocus::chordToneAbove(third, false, 0, kScaleMajor);
    assert(melody.events[1].note == third && melody.events[2].note == fifth);
  }
  const int third = melody.events[1].note, fifth = melody.events[2].note;
  assert(RuntimePhraseEdit::hasOverlappingNotes(melody));

  // C from the just-added top note wraps to the lowest; Up raises only it,
  // to the next note of the key (C major: no sharps).
  auto c = key('c');
  display.handleEvent(c);
  auto up = scan(GROOVEPUTER_UP);
  display.handleEvent(up);
  const int rootUp = ProjectKey::step(rootNote, +1, 0, GroovePuterRhythm::kScaleMajor);
  assert(melody.events[0].note == rootUp);
  assert(ProjectKey::inScale(rootUp, 0, GroovePuterRhythm::kScaleMajor));
  assert(melody.events[1].note == third && melody.events[2].note == fifth);
  // C again: the middle note, and Up raises that one.
  auto c2 = key('c');
  display.handleEvent(c2);
  auto up2 = scan(GROOVEPUTER_UP);
  display.handleEvent(up2);
  const int thirdUp = ProjectKey::step(third, +1, 0, GroovePuterRhythm::kScaleMajor);
  assert(melody.events[1].note == thirdUp);
  assert(melody.events[0].note == rootUp && melody.events[2].note == fifth);
  // Ctrl+Up: exactly one semitone, out of the key if asked.
  gfx.resetFrame();
  display.update();
  assert(gfx.has("F4 L") && gfx.whiteY >= 35 && gfx.blackY == -1);
  assert(gfx.selectedY == gfx.whiteY);  // F4 is at the top edge.
  UIEvent ctrlUp{};
  ctrlUp.event_type = GROOVEPUTER_KEY_DOWN;
  ctrlUp.scancode = GROOVEPUTER_UP;
  ctrlUp.ctrl = true;
  display.handleEvent(ctrlUp);
  assert(melody.events[1].note == thirdUp + 1);
  gfx.resetFrame();
  display.update();
  assert(gfx.has("F#4 L") && gfx.blackY >= 35 && gfx.blackY == gfx.selectedY && gfx.whiteY == -1);
  UIEvent ctrlDown = ctrlUp;
  ctrlDown.scancode = GROOVEPUTER_DOWN;
  display.handleEvent(ctrlDown);
  assert(melody.events[1].note == thirdUp);

  // The key is on screen; K moves its tonic, M its scale, notes stay.
  gfx.texts.clear();
  display.update();
  assert(gfx.has("KEY C MAJ"));
  auto k = key('k');
  display.handleEvent(k);
  auto& params = engine.sceneManager().currentScene().generatorParams;
  assert(params.scaleRoot == 1);
  auto m = key('m');
  display.handleEvent(m);
  assert(params.scale == DORIAN);
  assert(melody.events[1].note == thirdUp);
  gfx.texts.clear();
  display.update();
  assert(gfx.has("KEY C# DOR"));
  // One key for the project: KEYBOARD follows K/M, and its own scale change
  // comes back to the project (and so to the Melody and G).
  assert(keyboard.rootPitchClass() == 1 &&
         keyboard.scale() == PerformanceScale::Dorian);
  keyboard.cycleScale(+1);  // as the KEYBOARD page does: Dorian -> Phrygian
  display.update();
  assert(params.scale == PHRYGIAN && params.scaleRoot == 1);
  params.scaleRoot = 0;
  params.scale = MAJOR;

  // The STEPS letters work here too: A/Z a key note up/down, S/X an octave,
  // Alt+A accent, all on the chosen chord note.
  auto ka = key('a');
  display.handleEvent(ka);
  const int aUp = ProjectKey::step(thirdUp, +1, 0, GroovePuterRhythm::kScaleMajor);
  assert(melody.events[1].note == aUp);
  auto kz = key('z');
  display.handleEvent(kz);
  assert(melody.events[1].note == thirdUp);
  auto ks = key('s');
  display.handleEvent(ks);
  assert(melody.events[1].note == thirdUp + 12);
  auto kx = key('x');
  display.handleEvent(kx);
  assert(melody.events[1].note == thirdUp);
  UIEvent accent{};
  accent.event_type = GROOVEPUTER_KEY_DOWN;
  accent.key = 'a';
  accent.alt = true;
  display.handleEvent(accent);
  assert((melody.events[1].flags & PhraseRuntime::kEventAccent) != 0);
  assert((melody.events[0].flags & PhraseRuntime::kEventAccent) == 0);
  UIEvent accentOff = accent;
  display.handleEvent(accentOff);
  assert((melody.events[1].flags & PhraseRuntime::kEventAccent) == 0);

  // Keyboard recording: keys pressed together land as one chord on the cursor
  // cell; a key played later goes to the next cell.
  auto external = [](uint8_t note, uint8_t velocity) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_APPLICATION_EVENT;
    e.app_event_type = GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE;
    e.x = note;
    e.y = velocity;
    return e;
  };
  auto right = scan(GROOVEPUTER_RIGHT);
  display.handleEvent(right);  // an empty cell after the triad
  gfx.resetFrame();
  display.update();
  assert(gfx.has("STEP 2  ENTER ADD") && gfx.whiteY == -1 && gfx.blackY == -1);
  auto n60 = external(60, 100);
  assert(display.handleEvent(n60));
  auto n64 = external(64, 90);
  assert(display.handleEvent(n64));
  assert(melody.count == 5);
  const uint16_t chordStart = melody.events[3].startTick;
  assert(chordStart > melody.events[0].startTick);
  assert(melody.events[4].startTick == chordStart && melody.events[4].note == 64);
  assert(melody.events[4].velocity == 90);
  auto n64off = external(64, 0);
  display.handleEvent(n64off);
  delay(PhraseChordFocus::kChordWindowMs + 40);
  auto n67 = external(67, 100);
  assert(display.handleEvent(n67));
  assert(melody.count == 6);
  assert(melody.events[5].note == 67 && melody.events[5].startTick > chordStart);

  // Alt+C: a chord held for four steps becomes four arpeggio notes. H builds
  // the triad, Alt+Right lengthens its top note (the focused one).
  auto right2 = scan(GROOVEPUTER_RIGHT);
  display.handleEvent(right2);
  auto enter2 = key('\n');
  display.handleEvent(enter2);
  assert(melody.count == 7);
  auto h3 = key('h');
  display.handleEvent(h3);
  assert(melody.count == 9);
  for (int i = 0; i < 3; ++i) {
    UIEvent longer{};
    longer.event_type = GROOVEPUTER_KEY_DOWN;
    longer.scancode = GROOVEPUTER_RIGHT;
    longer.alt = true;
    display.handleEvent(longer);
  }
  UIEvent arpKey{};
  arpKey.event_type = GROOVEPUTER_KEY_DOWN;
  arpKey.key = 'c';
  arpKey.alt = true;
  assert(display.handleEvent(arpKey));
  assert(melody.count == 10);  // 9 - 3 chord notes + 4 arpeggio steps
  int arpNotes = 0;
  for (uint16_t i = 0; i < melody.count; ++i) {
    if (melody.events[i].startTick > melody.events[5].startTick) ++arpNotes;
  }
  assert(arpNotes >= 4);

  // A clean Melody can visit a steps-only slot without starting a draft.
  UIEvent save{};
  save.event_type = GROOVEPUTER_KEY_DOWN;
  save.key = '\n';
  save.alt = true;
  display.handleEvent(save);
  assert(engine.isMelodySlot(0, 0, 3));
  assert(!engine.isMelodySlot(0, 0, 1));
  const auto accepted = GroovePuterMaterial::versionForMelody(engine.currentPhraseBuffer(0));
  const auto& steps = engine.sceneManager().currentScene().synthABanks[0].patterns[1];
  const auto originalSteps = steps;
  assert(stepNotes(originalSteps) > 0);
  // Leave an unrelated step clipboard ready. A slot key cannot paste it.
  SharedMelodyBarClipboard::clear(SharedMelodyBarClipboard::Kind::Pattern);
  g_pattern_clipboard.has_pattern = true;
  g_pattern_clipboard.pattern = originalSteps;
  g_pattern_clipboard.pattern.steps[0].note = originalSteps.steps[0].note == 60 ? 61 : 60;
  auto w = key('w');  // A2
  assert(display.handleEvent(w));
  assert(engine.display303LocalPatternIndex(0) == 1);
  assert(!engine.hasUnsavedWorkingMelody(0));
  assert(!engine.retainedWorkingMelody(0));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  assert(engine.activeMaterial(0).slot == 1);
  gfx.texts.clear();
  UI::drawToast(gfx);
  assert(gfx.has("STEPS A2") && gfx.has("ALT+N"));
  assert(GroovePuterUndo::PatternEdit::samePattern(originalSteps, steps));
  // A stray ACCEPT after navigating cannot replace the pattern with silence.
  assert(display.handleEvent(save));
  assert(!engine.isMelodySlot(0, 0, 1));
  assert(GroovePuterUndo::PatternEdit::samePattern(originalSteps, steps));
  UIEvent paste{};
  paste.event_type = GROOVEPUTER_APPLICATION_EVENT;
  paste.app_event_type = GROOVEPUTER_APP_EVENT_PASTE;
  assert(display.handleEvent(paste));
  assert(GroovePuterUndo::PatternEdit::samePattern(g_pattern_clipboard.pattern, steps));
  UIEvent undo = paste;
  undo.app_event_type = GROOVEPUTER_APP_EVENT_UNDO;
  assert(display.handleEvent(undo));
  assert(GroovePuterUndo::PatternEdit::samePattern(originalSteps, steps));
  auto r = key('r');  // A4
  auto n = key('n');
  assert(display.handleEvent(n));
  assert(display.handleEvent(r));  // a pitch in NOTE ENTRY, not a slot change
  assert(engine.display303LocalPatternIndex(0) == 1);
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  assert(display.handleEvent(n));
  assert(display.handleEvent(undo));
  assert(GroovePuterUndo::PatternEdit::samePattern(originalSteps, steps));
  assert(display.handleEvent(r));
  assert(engine.display303LocalPatternIndex(0) == 3);
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  assert(accepted == GroovePuterMaterial::versionForMelody(engine.currentPhraseBuffer(0)));
  assert(!engine.hasUnsavedWorkingMelody(0));
  auto bank = key('b');
  assert(display.handleEvent(bank));
  assert(engine.current303BankIndex(0) == 1);
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  assert(!engine.hasUnsavedWorkingMelody(0));
  assert(display.handleEvent(bank));
  assert(engine.current303BankIndex(0) == 0);
  assert(accepted == GroovePuterMaterial::versionForMelody(engine.currentPhraseBuffer(0)));

  // Starting a blank Melody remains an explicit, reversible action on A2.
  auto scanW = scan(GROOVEPUTER_W);
  assert(display.handleEvent(scanW));
  assert(engine.display303LocalPatternIndex(0) == 1);
  assert(display.handleEvent(altN));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  assert(engine.currentPhraseBuffer(0).count == 0);
  assert(engine.hasUnsavedWorkingMelody(0));
  assert(!engine.isMelodySlot(0, 0, 1));
  assert(GroovePuterUndo::PatternEdit::samePattern(originalSteps, steps));
  assert(engine.isMelodySlot(0, 0, 3));  // the saved one is still there

  // Opt (Cardputer): one key for Alt+R, from any synth tab.
  UIEvent opt{};
  opt.event_type = GROOVEPUTER_APPLICATION_EVENT;
  opt.app_event_type = GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE;
  assert(display.handleEvent(opt));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  delay(300);
  auto tabKey = key('\t');  // NOTES -> KNOBS
  display.handleEvent(tabKey);
  assert(!display.repeatsAltVertical());
  UIEvent opt2 = opt;
  assert(display.handleEvent(opt2));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  assert(display.repeatsAltVertical());  // back on the NOTES tab, Melody shown

  // Aa (CYCLE_GRID): the Melody grid step on the NOTES tab, nothing on KNOBS,
  // and on the DRUMS grid it opens and closes the rhythm browser like Opt.
  {
    UIEvent aa{};
    aa.event_type = GROOVEPUTER_APPLICATION_EVENT;
    aa.app_event_type = GROOVEPUTER_APP_EVENT_CYCLE_GRID;
    assert(display.handleEvent(aa));  // NOTES tab, Melody shown: grid step
    auto sharp = scan(GROOVEPUTER_UP);
    sharp.ctrl = true;
    assert(display.handleEvent(sharp));
    for (int i = 0; i < 31; ++i) assert(display.handleEvent(right));
    gfx.resetFrame();
    display.update();
    assert(gfx.has("STEP 32 C#4 ENTER ADD"));  // one space to fit before the slots
    assert(gfx.has("SNAP 1/32 Z1"));
    delay(300);
    auto tabAway = key('\t');  // NOTES -> KNOBS
    display.handleEvent(tabAway);
    assert(!display.handleEvent(aa));  // unhandled there, as before
    display.handleEvent(tabAway);
    display.goToPage(WorkflowPages::kSynthB);
    assert(engine.currentSequencedSource(1) == MiniAcid::SequencedSource::Pattern);
    assert(!display.handleEvent(aa));  // SYNTH B shows steps: no Melody grid to step
    display.goToPage(WorkflowPages::kDrums);
    // The shell draws the panel name separately from the group. Check the
    // browser's actual destination and the grid's own hint on return.
    const auto checkDrumView = [&](bool browsing) {
      gfx.texts.clear();
      display.update();
      assert(gfx.has("  ALL 7 LANES") == browsing);
      if (browsing) {
        assert(gfx.has("REPLACE") && !gfx.has("VAR 1/1"));
        assert(std::strstr(UI::publishedShellInfoRight(), "ESC CLOSE"));
      } else {
        assert(std::strstr(UI::publishedShellInfoLeft(), "ALT+R RHYTHMS"));
      }
    };
    checkDrumView(false);
    assert(display.handleEvent(aa));  // Aa opens the browser on the DRUMS grid
    checkDrumView(true);
    assert(display.handleEvent(aa));  // and closes it again
    checkDrumView(false);
    display.goToPage(WorkflowPages::kSynthA);
  }

  // ] walks SONG -> MATERIAL -> MATERIAL BANK (MATERIAL used to swallow it,
  // leaving the bank without a key).
  display.goToPage(WorkflowPages::kPhrase);
  UIEvent nextPage{};
  nextPage.event_type = GROOVEPUTER_KEY_DOWN;
  nextPage.key = ']';
  display.handleEvent(nextPage);
  assert(display.currentPageIndex() == WorkflowPages::kPhraseCore);
  UIEvent prevPage = nextPage;
  prevPage.key = '[';
  display.handleEvent(prevPage);
  assert(display.currentPageIndex() == WorkflowPages::kPhrase);

  // B and DX expose the same roll as A. Choosing a step and pitch is
  // only a preview until Enter, and a single undo restores the empty grid.
  for (auto page : {WorkflowPages::kSynthB, WorkflowPages::kDx}) {
    display.goToPage(page);
    assert(display.handleEvent(altN));
    const auto& scene = engine.sceneManager().currentScene();
    const auto current = [&]() -> const auto& {
      if (page == WorkflowPages::kDx) return *scene.dxMelodies.active(scene.dx.selected);
      return engine.currentPhraseBuffer(1);
    };
    assert(current().count == 0);
    gfx.resetFrame();
    display.update();
    assert(gfx.rows == 12 && gfx.previewX == MelodyRollGeometry::kGridX);
    if (page == WorkflowPages::kDx) checkMelodyInfo(gfx, "U/D PITCH  ALT+H HELP");
    const int firstY = gfx.previewY;
    auto move = scan(GROOVEPUTER_RIGHT);
    auto raise = scan(GROOVEPUTER_UP);
    assert(display.handleEvent(move));
    assert(display.handleEvent(raise));
    assert(current().count == 0);
    gfx.resetFrame();
    display.update();
    assert(gfx.previewX == MelodyRollGeometry::kGridX + NullGfx::stepWidth && gfx.previewY < firstY);
    assert(gfx.has("STEP 2 D4  ENTER ADD"));
    assert(display.handleEvent(enter));
    assert(current().count == 1 && current().events[0].startTick == 24);
    assert(current().events[0].note == 62);
    auto undoFirst = key('z');
    undoFirst.ctrl = true;
    assert(display.handleEvent(undoFirst));
    assert(current().count == 0);
    gfx.resetFrame();
    display.update();
    assert(gfx.rows == 12 && gfx.has("ENTER ADD"));
  }
  return 0;
}
