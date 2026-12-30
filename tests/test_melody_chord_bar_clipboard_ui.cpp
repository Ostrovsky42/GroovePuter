#include <cstring>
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
  // Whole melody (Ctrl+Fn+C): replaces the covered bars only, wraps modulo the 2-bar length from
  // the cursor, keeps the length, and is one undo step that redo restores exactly.
  {
    Buffer whole{};
    whole.lengthTicks = 2 * PhraseRuntime::kTicksPerBar;
    addNote(whole, 0, 60, 91, 85, 0);
    addNote(whole, 0, 64, 82, 72, 0);
    addNote(whole, 0, 67, 73, 69, 0);
    addNote(whole, 700, 70, 90, 100, 0);
    assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, 0, whole));
    auto copyWhole = keyEvent('c', true);
    copyWhole.meta = true;  // Ctrl+Fn+C
    assert(display.handleEvent(copyWhole));
    auto toBarOne = scanEvent(GROOVEPUTER_LEFT, true);
    assert(display.handleEvent(toBarOne));
    auto toBarTwo = scanEvent(GROOVEPUTER_RIGHT, true);
    assert(display.handleEvent(toBarTwo));  // cursor at tick 384
    auto pasteWhole = keyEvent('v', true);
    assert(display.handleEvent(pasteWhole));
    const Buffer pasted = engine.currentPhraseBuffer(0);
    assert(pasted.lengthTicks == whole.lengthTicks && pasted.count == 4);
    assert(pasted.events[0].startTick == 316 && pasted.events[0].note == 70);
    for (int i = 1; i < 4; ++i) {
      assert(pasted.events[i].startTick == PhraseRuntime::kTicksPerBar);
      assert(pasted.events[i].note == whole.events[i - 1].note);
    }
    assert(!RuntimePhraseEdit::same(pasted, whole));
    auto undoWhole = undoEvent();
    assert(display.handleEvent(undoWhole));
    assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0), whole));
    auto redoWhole = undoEvent();  // Ctrl+Z toggles: the second press is the redo
    assert(display.handleEvent(redoWhole));
    assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0), pasted));
  }
  // Ctrl+E no longer copies a melody. Ctrl+Fn+C does, then plain Ctrl+C takes the
  // clipboard back as a BAR, so Ctrl+V pastes the BAR into bar 2 and leaves bar 1 alone
  // (a melody paste would rewrite bar 1 too).
  {
    SharedMelodyBarClipboard::clear();
    (void)display.handleEvent(keyEvent('e', true));
    assert(!SharedMelodyBarClipboard::holdsMelody());
    auto fnCopy = keyEvent('c', true);
    fnCopy.meta = true;
    assert(display.handleEvent(fnCopy));
    assert(SharedMelodyBarClipboard::holdsMelody());
    assert(display.handleEvent(scanEvent(GROOVEPUTER_LEFT, true)));
    assert(display.handleEvent(keyEvent('c', true)));
    assert(!SharedMelodyBarClipboard::holdsMelody());
    assert(SharedMelodyBarClipboard::kind() == SharedMelodyBarClipboard::Kind::Bar);
    assert(display.handleEvent(scanEvent(GROOVEPUTER_RIGHT, true)));
    const Buffer before = engine.currentPhraseBuffer(0);
    assert(display.handleEvent(keyEvent('v', true)));
    const Buffer& after = engine.currentPhraseBuffer(0);
    for (unsigned i = 0; i < before.count; ++i) {
      if (before.events[i].startTick < PhraseRuntime::kTicksPerBar) {
        assert(after.events[i].startTick == before.events[i].startTick &&
               after.events[i].note == before.events[i].note);  // bar 1 untouched
      }
    }
  }

  // Fn with Ctrl only copies on Ctrl+Fn+C: Ctrl+Fn+V, Ctrl+Fn+A and Ctrl+Fn+D must not act
  // as Ctrl+V, Ctrl+A or Ctrl+D, even with a melody on the clipboard.
  {
    auto fnCopy = keyEvent('c', true);
    fnCopy.meta = true;
    assert(display.handleEvent(fnCopy));
    assert(SharedMelodyBarClipboard::holdsMelody());
    const Buffer before = engine.currentPhraseBuffer(0);
    for (char k : {'v', 'a', 'd'}) {
      auto fnKey = keyEvent(k, true);
      fnKey.meta = true;
      (void)display.handleEvent(fnKey);
      assert(RuntimePhraseEdit::same(engine.currentPhraseBuffer(0), before));
    }
  }

  // SEQTRAK Ctrl+Fn+C (a one-note 1-bar melody, as the device shows it) then local Ctrl+V
  // from bar 1: the melody replaces the covered bar (bar 1) only; notes that start in bar 2
  // stay as they were. The clipboard kind is Melody.
  {
    seqtrak::Snapshot seq{};
    seq.globalPart = 7;
    seq.localPart = 0;
    seq.slot = 0;
    seq.mode = 1;
    seq.steps = 16;
    seq.count = 1;
    seq.usbGeneration = 1;
    seq.raw[0] = {0, 0, 0, 67, 100, 64, 0, 48};
    assert(SharedMelodyBarClipboard::storeMelodyFromSeqtrak(seq, 0, true) == seqtrak::BarClipboardError::Ok);
    assert(SharedMelodyBarClipboard::holdsMelody());
    const Buffer before = engine.currentPhraseBuffer(0);
    unsigned keptBar2 = 0;
    for (unsigned i = 0; i < before.count; ++i) {
      if (before.events[i].startTick >= PhraseRuntime::kTicksPerBar) ++keptBar2;
    }
    assert(display.handleEvent(scanEvent(GROOVEPUTER_LEFT, true)));
    assert(display.handleEvent(keyEvent('v', true)));
    const Buffer& after = engine.currentPhraseBuffer(0);
    assert(after.count == keptBar2 + 1);
    assert(after.events[0].note == 67 && after.events[0].startTick == 0);
    // The kept bar-2 events are byte-identical to the ones before the paste, in order.
    unsigned k = 1;
    for (unsigned j = 0; j < before.count; ++j) {
      if (before.events[j].startTick < PhraseRuntime::kTicksPerBar) continue;
      assert(std::memcmp(&after.events[k], &before.events[j], sizeof(before.events[j])) == 0);
      ++k;
    }
    assert(k == after.count);
    assert(after.lengthTicks == 2 * PhraseRuntime::kTicksPerBar);  // destination length kept
  }

  std::puts("local Melody chord bar clipboard and Undo PASS");
}
