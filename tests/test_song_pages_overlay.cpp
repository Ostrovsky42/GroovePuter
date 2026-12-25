// PAGES (Alt+I): open, copy, clear and link pages through the real display and
// storage. Run through tests/run_song_pages_overlay.sh.
#undef NDEBUG
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_ui_screen.h"
#include "src/audio/song_page_manager.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"

SerialMock Serial;
SDMock SD;

namespace {
constexpr const char* kProject = "pages_test";

struct Bench {
  Screen& screen;
  SceneStorageSdl storage;
  MiniAcid engine;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard;
  MiniAcidDisplay ui;

  explicit Bench(Screen& s)
      : screen(s), engine(SAMPLE_RATE, prepare(storage)), keyboard(router), ui(s, engine, keyboard) {
    ui.setAudioGuard(AudioGuard{[](void*) {}, [](void*) {}, &engine});
    ui.dismissSplash();
    engine.init();
  }
  static SceneStorage* prepare(SceneStorageSdl& storage) {
    assert(PatternPagingService::setProjectName(kProject));
    storage.setCurrentSceneName(kProject);
    return &storage;
  }
  Scene& scene() { return engine.sceneManager().currentScene(); }
  void key(char ch, KeyScanCode scan = GROOVEPUTER_NO_SCANCODE, bool alt = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = ch;
    e.scancode = scan;
    e.alt = alt;
    ui.handleEvent(e);
  }
  void nav(KeyScanCode scan) { key(0, scan); }
  // The device sends Esc this way.
  void esc() { key('`', GROOVEPUTER_ESCAPE); }
  bool frame(const char* text, int frames = 1) {
    for (int i = 0; i < frames; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(45));
      screen.text.clear();
      ui.update();
    }
    return screen.text.find(text) != std::string::npos;
  }
  void expect(const char* text, int frames = 1) {
    if (frame(text, frames)) return;
    std::fprintf(stderr, "expected '%s' in:\n%s\n", text, screen.text.c_str());
    std::abort();
  }
};

void putMelody(MiniAcid& engine, int voice, int globalSlot, uint8_t note) {
  MelodyPromotion::Buffer melody{};
  melody.lengthTicks = PhraseRuntime::kTicksPerBar;
  melody.count = 1;
  melody.events[0].note = note;
  melody.events[0].velocity = 100;
  melody.events[0].durationSubticks = 24 * PhraseRuntime::kSubticksPerTick;
  uint32_t generation = 0;
  assert(MelodyPromotion::commitMelodyCandidate(
             MelodyPromotion::defaultFileSystem(), kProject,
             {static_cast<uint8_t>(voice), static_cast<uint8_t>(globalSlot)}, melody,
             generation) == MelodyPromotion::Error::None);
  auto& slot = engine.sceneManager().currentScene().materialSlots[voice][globalSlot % kPatternsPerPage];
  slot.kind = GroovePuterMaterial::MaterialKind::Melody;
  slot.id = PatternPagingService::allocateMaterialId();
}

bool melodyAt(int voice, int globalSlot, uint8_t note) {
  MelodyPromotion::Buffer melody{};
  return MelodyPromotion::loadMaterial(
             MelodyPromotion::defaultFileSystem(), kProject,
             {static_cast<uint8_t>(voice), static_cast<uint8_t>(globalSlot)}, melody) &&
         melody.count == 1 && melody.events[0].note == note;
}

Scene stored(int page) {
  uint32_t ticket = 0;
  assert(PatternPagingService::preparePage(page, ticket));
  Scene copy = *PatternPagingService::stagedPage(ticket);
  PatternPagingService::invalidateStagedPage();
  return copy;
}
}  // namespace

int main() {
  Screen screen;
  Bench b(screen);
  auto& scene = b.scene();
  PatternPagingService::initializeEmptyPage(scene);
  for (auto& song : scene.songs) song = Song{};
  scene.synthABanks[0].patterns[2].steps[4].note = 41;
  scene.synthABanks[0].patterns[2].steps[0].unused |= SongPatternMaterializer::kSongGeneratedOwnershipBit;
  scene.drumBanks[1].patterns[7].voices[3].steps[9].hit = true;
  assert(PatternPagingService::saveInitialProjectPage(scene));
  putMelody(b.engine, 1, 5, 52);
  const auto sourceId = scene.materialSlots[1][5].id;
  assert(b.engine.saveSceneAs(kProject));
  const Scene before = scene;

  // Esc closes the window and stays on the page it was opened from.
  b.ui.goToPage(WorkflowPages::kDrums);
  b.key('i', GROOVEPUTER_I, true);
  b.expect("ENT OPEN  C COPY  X CLEAR", 20);
  b.expect("PAGE 1");
  b.expect("NOT IN SONG");
  b.esc();
  assert(!b.frame("X CLEAR") && b.ui.currentPageIndex() == WorkflowPages::kDrums);

  // The open page is not cleared, an empty page has nothing to copy.
  b.key('i', GROOVEPUTER_I, true);
  b.frame("", 20);
  b.key('x');
  b.expect("THIS PAGE IS OPEN");
  b.nav(GROOVEPUTER_RIGHT);
  b.expect("EMPTY");
  b.key('c');
  b.expect("PAGE IS EMPTY");
  b.nav(GROOVEPUTER_LEFT);

  // Copy page 1 to 3. The first offer is the next empty page; Esc cancels.
  b.key('c');
  b.expect("COPY PAGE 1 TO 2");
  b.expect("2 PATTERNS  1 MELODY");
  b.esc();
  b.expect("ENT OPEN  C COPY  X CLEAR");
  assert(!PatternPagingService::pageExists(1));
  b.key('c');
  b.nav(GROOVEPUTER_RIGHT);
  b.expect("COPY PAGE 1 TO 3");
  b.key('\r');
  b.expect("PAGE 1 COPIED TO 3");
  const Scene copied = stored(2);
  assert(copied.synthABanks[0].patterns[2].steps[4].note == 41);
  assert(!SongPatternMaterializer::slotIsSongGenerated(copied, SongTrack::SynthA, 2));
  assert(copied.drumBanks[1].patterns[7].voices[3].steps[9].hit);
  assert(copied.materialSlots[1][5].kind == GroovePuterMaterial::MaterialKind::Melody);
  assert(copied.materialSlots[1][5].id.valid() && !(copied.materialSlots[1][5].id == sourceId));
  assert(melodyAt(1, 5, 52) && melodyAt(1, 2 * kPatternsPerPage + 5, 52));
  // The open page did not move and is still known to be saved.
  assert(b.engine.currentPageIndex() == 0 && PatternPagingService::activePageIndex() == 0);
  assert(!std::memcmp(scene.synthABanks, before.synthABanks, sizeof(before.synthABanks)));
  assert(scene.materialSlots[1][5].id == sourceId);

  // A page in use is not overwritten.
  assert(std::string(SongPages::copyPage(b.engine, AudioGuard{}, 0, 2)) == "PAGE NOT EMPTY");
  assert(stored(2).materialSlots[1][5].id == copied.materialSlots[1][5].id);

  // SONG: the address goes into the cell, Undo takes it out again.
  b.esc();
  b.ui.goToPage(WorkflowPages::kArrange);
  b.frame("");
  assert(b.engine.songPatternAt(0, SongTrack::SynthA) == -1);
  b.key('i', GROOVEPUTER_I, true);
  b.expect("LINK", 20);
  b.nav(GROOVEPUTER_DOWN);
  b.nav(GROOVEPUTER_DOWN);
  b.nav(GROOVEPUTER_RIGHT);
  b.nav(GROOVEPUTER_RIGHT);
  b.expect("ENT 3A3 IN ROW 1  TAB PAGE");
  b.key('\r');
  assert(b.engine.songPatternAt(0, SongTrack::SynthA) == 2 * kPatternsPerPage + 2);
  assert(b.engine.currentPageIndex() == 0);
  // An address on a page nobody has used creates the page: a project whose
  // Song names a missing page does not load.
  b.key('i', GROOVEPUTER_I, true);
  b.expect("ENT 3A3", 20);
  b.nav(GROOVEPUTER_DOWN);
  b.nav(GROOVEPUTER_DOWN);
  b.key('\r');
  assert(b.engine.songPatternAt(0, SongTrack::SynthA) == 4 * kPatternsPerPage + 2);
  assert(PatternPagingService::pageExists(4));
  UIEvent undo{};
  undo.event_type = GROOVEPUTER_KEY_DOWN;
  undo.key = 'z';
  undo.scancode = GROOVEPUTER_Z;
  undo.ctrl = true;
  b.ui.handleEvent(undo);
  assert(b.engine.songPatternAt(0, SongTrack::SynthA) == 2 * kPatternsPerPage + 2);

  // Clear page 3, which the Song uses: it says so, asks, and leaves a page
  // the project can still be loaded with.
  b.key('i', GROOVEPUTER_I, true);
  b.key('\t');
  b.expect("SONG ROW 1", 20);
  b.key('x');
  b.expect("CLEAR PAGE 3?  NO UNDO");
  b.expect("SONG ROW 1");
  b.esc();
  assert(SongPages::contentOf(stored(2)).any());
  b.key('x');
  b.key('\r');
  b.expect("PAGE 3 IS EMPTY NOW");
  assert(PatternPagingService::pageExists(2) && !SongPages::contentOf(stored(2)).any());
  assert(!melodyAt(1, 2 * kPatternsPerPage + 5, 52) && melodyAt(1, 5, 52));
  assert(b.engine.currentPageIndex() == 0);
  b.esc();
  assert(b.engine.saveSceneAs(kProject));
  assert(b.engine.loadSceneByName(kProject));
  assert(b.engine.songPatternAt(0, SongTrack::SynthA) == 2 * kPatternsPerPage + 2);
  assert(b.scene().synthABanks[0].patterns[2].steps[4].note == 41);

  // Outside SONG a chosen Pattern opens in its editor.
  b.ui.goToPage(WorkflowPages::kPerform);
  b.key('i', GROOVEPUTER_I, true);
  b.frame("", 20);
  b.nav(GROOVEPUTER_RIGHT);
  b.nav(GROOVEPUTER_RIGHT);
  b.key('\t');
  b.nav(GROOVEPUTER_DOWN);
  b.nav(GROOVEPUTER_DOWN);
  for (int i = 0; i < 9; ++i) b.nav(GROOVEPUTER_RIGHT);
  b.expect("ENT EDIT 3B2  TAB PAGE");
  b.key('\r');
  b.frame("", 3);
  assert(b.engine.currentPageIndex() == 2 && b.ui.currentPageIndex() == WorkflowPages::kDrums);
  assert(b.engine.currentDrumBankIndex() == 1);

  // Alt+digit leaves the window for that page.
  b.key('i', GROOVEPUTER_I, true);
  b.frame("", 2);
  b.key('5', GROOVEPUTER_NO_SCANCODE, true);
  assert(b.ui.currentPageIndex() == WorkflowPages::kArrange && !b.frame("X CLEAR"));
  std::puts("PAGES: open, copy, clear, link, undo, reload PASS");
  return 0;
}
