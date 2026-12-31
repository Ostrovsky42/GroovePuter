// Local editor: accepted audition plays the SD source without changing Working or Undo.
#include <cassert>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "platform_sdl/sdl_display.h"
#include "src/audio/pattern_paging.h"
#include "src/audio/audio_mutation_gate.h"
#include "src/input/performance_keyboard.h"
#include "src/input/musical_event_queue.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/workflow_mode.h"
#include "src/phrase/runtime_phrase_edit.h"

#include "melody_shell_info.h"

SerialMock Serial;
SDMock SD;

namespace {

class NullGfx : public IGfx {
 public:
  std::vector<std::string> texts;
  bool has(const char* v) const {
    for (const auto& t : texts) if (t.find(v) != std::string::npos) return true;
    return false;
  }
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int, int, const char* s) override { if (s && *s) texts.push_back(s); }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  void fillRect(int, int, int, int, IGfxColor) override {}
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

using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;

}  // namespace

int main() {
  const auto root = std::filesystem::temp_directory_path() / "gp_test_local_melody_compare";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("local_compare", 0);
  PatternPagingService::setProjectName("local_compare");

  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine{44100.0f, &storage};
  engine.init();
  engine.setSongMode(false);

  NullGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  // Mirror Cardputer's outer dispatch scope and the page's inner AudioGuard,
  // including the stopped compare's depth-one SD window. Render is synchronous
  // in this test, so an asynchronous AudioTask never needs to acknowledge.
  AudioMutationGate gate;
  engine.setAcceptAudioMutationGate(&gate);
  AudioGuard guard;
  guard.context = &gate;
  guard.lock = [](void* ctx) { static_cast<AudioMutationGate*>(ctx)->lockControl(); };
  guard.unlock = [](void* ctx) { static_cast<AudioMutationGate*>(ctx)->unlockControl(); };
  display.setAudioGuard(guard);
  const auto event = [&](char value, bool alt = false, bool ctrl = false,
                         bool meta = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = value;
    e.alt = alt;
    e.ctrl = ctrl;
    e.meta = meta;
    AudioMutationScope dispatchScope(gate);
    return display.handleEvent(e);
  };
  display.dismissSplash();
  display.goToPage(WorkflowPages::kSynthA);
  assert(event('n', true));
  Buffer source{};
  source.lengthTicks = PhraseRuntime::kTicksPerBar;
  source.count = 3;
  source.events[0] = {0, 24 * 16 + 7, 60, 91, 100, 0, 0, 0};
  source.events[1] = {0, 24 * 16 + 3, 64, 72, 100, 0, 0, 0};
  source.events[2] = {55, 19 * 16 + 8, 67, 77, 100, 0, 0, 0};
  assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, 0, source));
  assert(event('\n', true));
  Buffer persisted{};
  assert(engine.loadCurrentSlotMelody(0, persisted));
  assert(RuntimePhraseEdit::same(source, persisted));

  // Edit one chord voice using the actual local editor, while preserving fine duration.
  assert(event('a'));
  const Buffer working = engine.currentPhraseBuffer(0);
  assert(!RuntimePhraseEdit::same(source, working));
  assert(working.events[0].durationSubticks == source.events[0].durationSubticks);
  assert(working.events[2].startTick == 55);
  assert(engine.hasUnsavedWorkingMelody(0));

  display.update();
  checkMelodyInfo(gfx, "ALT+ENT SAVE  ALT+BS DISCARD");

  MusicalEventQueue queue;
  engine.setPatternEventQueue(&queue);
  queue.setPhaseReader([](void* ctx) {
    return static_cast<MiniAcid*>(ctx)->transportPhaseSteps();
  }, &engine);
  constexpr int kFrames = 512;
  uint32_t seq = 0;
  auto firstNotes = [&] {
    int16_t samples[kFrames]{};
    queue.beginMidiRenderBlock(++seq, kFrames, engine.transportPhaseSteps(),
                               engine.bpm(), 44100.0f, engine.isPlaying(), false, true);
    engine.generateAudioBuffer(samples, kFrames);
    queue.endMidiRenderBlock();
    std::vector<int> notes;
    ScheduledMusicalEvent e{};
    while (queue.tryPop(e)) {
      if (e.event.source == MusicalEventSource::PatternPlayer &&
          e.event.target == MusicalEventTarget::SynthA &&
          e.event.type == MusicalEventType::NoteOn) notes.push_back(e.event.note);
    }
    return notes;
  };
  engine.setSongMode(true);
  assert(event('i', true));
  gfx.texts.clear();
  UI::drawToast(gfx);
  assert(gfx.has("ALT+M"));
  assert(!engine.acceptedMelodyAuditionActive(0));
  engine.setSongMode(false);
  assert(event('i', true));  // COMPARE: next playback uses accepted
  assert(engine.acceptedMelodyAuditionActive(0));
  assert(RuntimePhraseEdit::same(working, engine.currentPhraseBuffer(0)));
  // Navigation dismisses Saved and cannot take Working onto another slot.
  assert(event('w'));
  assert(!engine.acceptedMelodyAuditionActive(0));
  assert(engine.display303LocalPatternIndex(0) == 0);
  assert(engine.hasUnsavedWorkingMelody(0));
  assert(RuntimePhraseEdit::same(working, engine.currentPhraseBuffer(0)));
  assert(event('i', true));
  assert(engine.acceptedMelodyAuditionActive(0));
  assert(engine.loadCurrentSlotMelody(0, persisted));
  assert(RuntimePhraseEdit::same(source, persisted));
  assert(event(' '));
  assert(engine.isPlaying());
  assert(firstNotes() == (std::vector<int>{60, 64}));
  display.update();
  checkMelodyInfo(gfx, "SAVED AUDIO / WORKING SHOWN", "");
  assert(event(' '));  // stop cancels audition
  assert(!engine.isPlaying());
  assert(!engine.acceptedMelodyAuditionActive(0));
  assert(event(' '));
  assert(firstNotes() == (std::vector<int>{working.events[0].note, working.events[1].note}));
  assert(event(' '));
  assert(RuntimePhraseEdit::same(working, engine.currentPhraseBuffer(0)));

  assert(event('z', false, true));
  assert(RuntimePhraseEdit::same(source, engine.currentPhraseBuffer(0)));
  assert(event('z', false, true));
  assert(RuntimePhraseEdit::same(working, engine.currentPhraseBuffer(0)));
  // Keep both: exact whole copy at tick zero into a same-length empty slot.
  assert(event('c', false, true, true));
  assert(event('\b', true));  // discard Working to restore the source
  assert(RuntimePhraseEdit::same(source, engine.currentPhraseBuffer(0)));
  assert(event('w'));  // bank A slot 2, still playing its steps
  assert(engine.display303LocalPatternIndex(0) == 1);
  assert(!engine.isMelodySlot(0, 0, 1));
  assert(!engine.hasUnsavedWorkingMelody(0));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  // A failed read must leave A2 sounding. Restoring the files makes Q work again.
  const auto projects = root / "grooveputer" / "projects";
  std::filesystem::rename(projects, root / "offline");
  assert(event('q'));
  assert(engine.display303LocalPatternIndex(0) == 1);
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Pattern);
  assert(!engine.retainedWorkingMelody(0));
  std::filesystem::rename(root / "offline", projects);
  assert(event('q'));
  assert(engine.currentSequencedSource(0) == MiniAcid::SequencedSource::Phrase);
  assert(RuntimePhraseEdit::same(source, engine.currentPhraseBuffer(0)));
  assert(event('w'));
  assert(event('n', true));  // explicitly start a blank Melody before pasting
  assert(engine.currentPhraseBuffer(0).count == 0);
  assert(event('v', false, true));
  assert(RuntimePhraseEdit::same(working, engine.currentPhraseBuffer(0)));
  assert(!engine.isMelodySlot(0, 0, 1));  // paste cannot accept silently
  assert(event('\n', true));
  assert(engine.isMelodySlot(0, 0, 1));
  assert(engine.loadCurrentSlotMelody(0, persisted));
  assert(RuntimePhraseEdit::same(working, persisted));
  assert(event('q'));
  assert(engine.loadCurrentSlotMelody(0, persisted));
  assert(RuntimePhraseEdit::same(source, persisted));
  assert(RuntimePhraseEdit::same(source, engine.currentPhraseBuffer(0)));

  // Returning to the original slot still permits explicit acceptance of its
  // working variant; arming comparison cannot make Save accept the preview.
  assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, 0, working));
  assert(event('i', true));
  assert(event('\n', true));
  assert(!engine.hasUnsavedWorkingMelody(0));
  assert(!engine.acceptedMelodyAuditionActive(0));
  assert(engine.loadCurrentSlotMelody(0, persisted));
  assert(RuntimePhraseEdit::same(working, persisted));

  display.update();
  checkMelodyInfo(gfx, "ALT+L/R LEN  BS DEL  D VARY");
  assert(event('a', false, true));
  display.update();
  checkMelodyInfo(gfx, "ALT+E SET  BS CLEAR  ESC OFF");
  UIEvent right{};
  right.event_type = GROOVEPUTER_KEY_DOWN;
  right.scancode = GROOVEPUTER_RIGHT;
  for (int i = 0; i < 4; ++i) assert(display.handleEvent(right));
  gfx.texts.clear();
  display.update();
  assert(gfx.has("STEP 5  ENTER ADD"));
  checkMelodyInfo(gfx, "D VARY  V LIST  ALT+H HELP");

  const auto basis = engine.captureCurrentPreparationBasis(0);
  assert(engine.prepareNextMelody(0, source, basis) == MiniAcid::NextPrepareResult::Prepared);
  display.update();
  checkMelodyInfo(gfx, "NEXT READY  ENTER GO  ESC CANCEL", "");
  assert(event(' '));
  assert(engine.requestGoNextMaterial(0) == MiniAcid::GoRequestResult::Queued);
  display.update();
  checkMelodyInfo(gfx, "GO QUEUED  ESC CANCEL", "");

  std::puts("Local Melody compare: PASS");
}
