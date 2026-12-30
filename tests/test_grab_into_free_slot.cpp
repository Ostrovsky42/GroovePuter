// GRAB lands in a new saved Melody slot, by the steps a user takes by hand:
// STEPS, move to a free slot (Q..I), new Melody, the notes, Alt+Enter.
#include <cassert>
#include <cstdio>
#include <filesystem>

#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/sdl_display.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/player_hub_navigation.h"

SerialMock Serial;
SDMock SD;

namespace {
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
using Result = SynthSequencerPage::GrabSlotResult;

Buffer twoNotes(uint8_t first, uint8_t second) {
  Buffer melody{};
  melody.lengthTicks = PhraseRuntime::kTicksPerBar;
  for (uint8_t i = 0; i < 2; ++i) {
    auto& e = melody.events[melody.count++];
    e.startTick = static_cast<uint16_t>(i * 96u);
    e.durationSubticks = 96u * PhraseRuntime::kSubticksPerTick;
    e.note = i == 0 ? first : second;
    e.velocity = 90;
    e.probability = 100;
  }
  return melody;
}

void expectSlotHolds(MiniAcid& engine, int bank, int pattern, const Buffer& melody, int voice = 0) {
  assert(engine.current303BankIndex(voice) == bank);
  assert(engine.display303LocalPatternIndex(voice) == pattern);
  assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Phrase);
  assert(!engine.hasUnsavedWorkingMelody(voice));
  const Scene& scene = engine.sceneManager().currentScene();
  const int slot = bank * Bank<SynthPattern>::kPatterns + pattern;
  assert(scene.materialSlots[voice][slot].kind == GroovePuterMaterial::MaterialKind::Melody);
  Buffer saved{};
  assert(engine.loadCurrentSlotMelody(voice, saved));  // read back from SD
  assert(saved.count == melody.count);
  for (uint16_t i = 0; i < melody.count; ++i) {
    assert(saved.events[i].note == melody.events[i].note);
    assert(saved.events[i].startTick == melody.events[i].startTick);
  }
}

void expectRollOpens(MiniAcid& engine, SDLDisplay& gfx, int voice) {
  SynthSequencerPage page(gfx, engine, AudioGuard{}, voice);
  IPage& editor = page;
  UIEvent list{};
  list.event_type = GROOVEPUTER_KEY_DOWN;
  list.key = 'v';
  assert(page.handleEvent(list));
  assert(!page.melodyRollVisible());
  UI::UiViewContinuityState view{};
  view.synthTab[voice] = 3;  // MIDI tab from the previous visit
  view.phraseCursorCell[voice] = 11;
  editor.restoreViewContinuity(view);
  page.onEnter(0);
  assert(page.activePageIndex() == 2);
  page.onEnter(PlayerHubNavigation::kOpenGrabbedMelodyContext);
  assert(page.melodyRollVisible());
  assert(!page.fullScreenRollVisible());
  editor.captureViewContinuity(view);
  assert(view.synthTab[voice] == 0);
  const auto& melody = engine.currentPhraseBuffer(voice);
  const auto grid = static_cast<RuntimePhraseEdit::Grid>(view.phraseGrid[voice]);
  assert(view.phraseCursorCell[voice] == melody.events[0].startTick / RuntimePhraseEdit::gridTicks(grid));
}
}  // namespace

int main() {
  const auto root = std::filesystem::temp_directory_path() / "gp_grab_into_free_slot";
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("grab_slot", 0);
  PatternPagingService::setProjectName("grab_slot");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(44100.0f, &storage);
  engine.init();
  engine.setSongMode(false);
  SDLDisplay gfx(240, 135);

  const int startBank = engine.current303BankIndex(0);
  const int startPattern = engine.display303LocalPatternIndex(0);

  // First GRAB: a free slot becomes a saved Melody holding exactly the notes.
  int bank = -1, pattern = -1;
  const Buffer first = twoNotes(60, 67);
  const int previewSlot = SynthSequencerPage::freeGrabSlot(engine);
  assert(previewSlot >= 0);
  assert(SynthSequencerPage::grabIntoFreeSlot(engine, AudioGuard{}, 0, first, bank, pattern) ==
         Result::Saved);
  assert(bank * Bank<SynthPattern>::kPatterns + pattern == previewSlot);
  assert(SynthSequencerPage::freeGrabSlot(engine) != previewSlot);
  assert(!(bank == startBank && pattern == startPattern));  // never the slot it was on
  expectRollOpens(engine, gfx, 0);
  expectSlotHolds(engine, bank, pattern, first);

  // Second GRAB: the first slot is a Melody now, so it is not reused.
  int bank2 = -1, pattern2 = -1;
  const Buffer second = twoNotes(48, 55);
  assert(SynthSequencerPage::grabIntoFreeSlot(engine, AudioGuard{}, 0, second, bank2, pattern2) ==
         Result::Saved);
  assert(!(bank2 == bank && pattern2 == pattern));
  expectSlotHolds(engine, bank2, pattern2, second);

  // A leading rest should not open an empty first bar on SYNTH B.
  Buffer rest = twoNotes(36, 43);
  rest.lengthTicks = 2 * PhraseRuntime::kTicksPerBar;
  for (int i = 0; i < rest.count; ++i) rest.events[i].startTick += PhraseRuntime::kTicksPerBar + 7;
  int otherBank = -1, otherPattern = -1;
  assert(SynthSequencerPage::grabIntoFreeSlot(engine, AudioGuard{}, 1, rest,
                                              otherBank, otherPattern) == Result::Saved);
  expectRollOpens(engine, gfx, 1);
  expectSlotHolds(engine, otherBank, otherPattern, rest, 1);
  expectSlotHolds(engine, bank2, pattern2, second);

  // Unsaved edits on the voice: GRAB refuses and the voice stays where it is.
  assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, 0, twoNotes(70, 72)));
  assert(engine.hasUnsavedWorkingMelody(0));
  assert(SynthSequencerPage::voiceHasUnsavedEdits(engine, 0));
  int bank3 = -1, pattern3 = -1;
  assert(SynthSequencerPage::grabIntoFreeSlot(engine, AudioGuard{}, 0, first, bank3, pattern3) ==
         Result::Unsaved);
  assert(engine.current303BankIndex(0) == bank2 &&
         engine.display303LocalPatternIndex(0) == pattern2);
  assert(engine.currentPhraseBuffer(0).events[0].note == 70);  // the edit is untouched

  // All remaining slots hold Melodies. Preview and confirmation must agree.
  auto& scene = engine.sceneManager().currentScene();
  for (int i = 0; i < kPatternsPerPage; ++i)
    scene.materialSlots[0][i].kind = GroovePuterMaterial::MaterialKind::Melody;
  assert(SynthSequencerPage::freeGrabSlot(engine) == -1);
  assert(SynthSequencerPage::grabIntoFreeSlot(engine, AudioGuard{}, 1, rest, bank3, pattern3) ==
         Result::NoFreeSlot);
  expectSlotHolds(engine, otherBank, otherPattern, rest, 1);

  std::puts("GRAB into a free Melody slot: PASS");
  return 0;
}
