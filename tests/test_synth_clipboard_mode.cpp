// Ctrl+V must follow the most recent synth copy, even after the page changes.
#define main existing_melody_settings_main
#include "test_melody_bar_selection_and_note_settings.cpp"
#undef main

int main() {
  SD.setRoot(std::filesystem::current_path());
  GroovePuterPlatform::clearMaterialPublication("source_mode", 0);
  PatternPagingService::setProjectName("source_mode");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(44100.f, &storage);
  engine.init();
  engine.setSongMode(false);
  CaptureGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.dismissSplash();
  auto press = [&](char c, bool ctrl = false, bool alt = false, bool fn = false) {
    auto ev = keyEvent(c, ctrl, alt);
    ev.meta = fn;
    if (c >= 'a' && c <= 'z') ev.scancode = static_cast<KeyScanCode>(GROOVEPUTER_A + c - 'a');
    assert(display.handleEvent(ev));
  };
  display.goToPage(WorkflowPages::kSynthA);
  press('n', false, true);
  Buffer original{};
  original.lengthTicks = 2 * PhraseRuntime::kTicksPerBar;
  addNote(original, 6, 61, 87, 83, PhraseRuntime::kEventAccent);
  addNote(original, PhraseRuntime::kTicksPerBar + 11, 72, 76, 91);
  assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, 0, original));
  auto& scene = engine.sceneManager();
  for (bool whole : {false, true}) {
    display.goToPage(WorkflowPages::kSynthA);
    auto left = scanEvent(GROOVEPUTER_LEFT, true);
    display.handleEvent(left);
    press('c', true, false, whole);
    auto right = scanEvent(GROOVEPUTER_RIGHT, true);
    assert(display.handleEvent(right));
    display.goToPage(WorkflowPages::kSynthB);
    scene.editSynthPattern(1, 0).steps[0].note = 50;
    press('a', true);
    press('c', true);
    scene.editSynthPattern(1, 0).steps[0].note = 57;
    display.goToPage(WorkflowPages::kSynthA);
    assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0), original));
    gfx.clearTexts();
    press('v', true);
    UI::drawToast(gfx);
    assert(gfx.has("STEPS > MEL") && gfx.has("ALT+R"));
    assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0), original));
    press('c', true, false, whole);
    display.goToPage(WorkflowPages::kSynthB);
    gfx.clearTexts();
    press('v', true);
    UI::drawToast(gfx);
    assert(gfx.has("MEL > STEPS") && gfx.has("ALT+R"));
    assert(scene.getSynthPattern(1, 0).steps[0].note == 57);
  }
  // Returning to a saved Melody from a steps-only slot changes the source
  // automatically. The old bar may not overwrite it on a reflex Ctrl+V.
  display.goToPage(WorkflowPages::kSynthA);
  press('\n', false, true);
  press('c', true);
  press('w');
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  press('a', true);
  press('c', true);
  press('q');
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  auto next = scanEvent(GROOVEPUTER_RIGHT, true);
  assert(display.handleEvent(next));
  const auto before = engine.currentPhraseBuffer(0);
  press('v', true);
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0), before));
  return 0;
}
