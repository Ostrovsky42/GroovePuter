#define main melody_existing_bar_settings_main
#include "test_melody_bar_selection_and_note_settings.cpp"
#undef main

int main() {
  char temp[] = "/tmp/gp-melody-chord-clipboard-XXXXXX";
  assert(mkdtemp(temp));
  std::filesystem::current_path(temp);
  SD.setRoot(temp);
  GroovePuterPlatform::clearMaterialPublication("chord_clip", 0);
  PatternPagingService::setProjectName("chord_clip");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100.0f, &storage};
  engine.init(); engine.setSongMode(false);
  CaptureGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.dismissSplash(); display.goToPage(WorkflowPages::kSynthA);
  auto altN = keyEvent('n', false, true);
  assert(display.handleEvent(altN));
  Buffer phrase{}; phrase.lengthTicks = 2 * PhraseRuntime::kTicksPerBar;
  addNote(phrase, 0, 60, 91, 85, PhraseRuntime::kEventAccent);
  addNote(phrase, 0, 64, 82, 72, PhraseRuntime::kEventSlide);
  addNote(phrase, 0, 67, 73, 69, 0);
  assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, 0, phrase));
  auto copy = keyEvent('c', true);
  assert(display.handleEvent(copy));
  auto nextBar = scanEvent(GROOVEPUTER_RIGHT, true);
  assert(display.handleEvent(nextBar));
  auto paste = keyEvent('v', true);
  assert(display.handleEvent(paste));
  const auto& pasted = engine.currentPhraseBuffer(0);
  assert(pasted.count == 6);
  for (int i = 0; i < 3; ++i) {
    assert(pasted.events[i + 3].startTick == PhraseRuntime::kTicksPerBar);
    assert(pasted.events[i + 3].note == phrase.events[i].note);
    assert(pasted.events[i + 3].velocity == phrase.events[i].velocity);
    assert(pasted.events[i + 3].flags == phrase.events[i].flags);
  }
  auto undo = undoEvent();
  assert(display.handleEvent(undo));
  assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0), phrase));
  std::puts("local Melody chord bar clipboard and Undo PASS");
}
