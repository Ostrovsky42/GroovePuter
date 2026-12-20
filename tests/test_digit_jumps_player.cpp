// Alt/Fn+digit through MiniAcidDisplay::handleEvent. Final table: 1 SYNTH A,
// 2 SYNTH B, 3 DRUMS, 4 HUB OVERVIEW, 5 SONG, 6 PERFORM, 7 TEMPO (the Alt+Y MIDI
// sync overlay, not a page), 8 MIDI PLAYER, 9 GENRE, 0 PROJECT.
// On MIDI PLAYER, plain 1..9 mute tracks outside the file browser (inside it
// they do nothing); Fn/Alt+digit jumps like everywhere else. With the TEMPO
// overlay open, Alt/Fn+digit closes it and jumps (7 only closes). A rename
// typed in the browser owns the digits.
#include <cassert>
#include <cstdio>
#include <cstring>

#define private public
#define protected public
#include "src/dsp/miniacid_engine.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/midi_file_manager.h"
#include "src/ui/pages/smf_player_page.h"
#undef protected
#undef private

#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/input/performance_keyboard.h"
#include "src/input/musical_event_router.h"
#include "src/ui/ui_common.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

namespace {

class DigitGfx : public IGfx {
 public:
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int, int, const char*) override {}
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
  int textWidth(const char* value) const override { return value ? std::strlen(value) : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::fprintf(stderr, "CHECK FAILED %s:%d: %s\n", __FILE__, __LINE__,  \
                   #cond);                                                   \
      std::abort();                                                          \
    }                                                                        \
  } while (0)

UIEvent alt(char k) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = k;
  e.alt = true;
  return e;
}
UIEvent fn(char k) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = k;
  e.meta = true;
  return e;
}

}  // namespace

int main() {
  SceneStorageSdl storage;
  MiniAcid engine{44100.0f, &storage};
  CHECK(PatternPagingService::setProjectName("digit-jumps"));
  CHECK(PatternPagingService::clearProjectPages());
  engine.init();
  CHECK(engine.saveSceneAs("digit-jumps"));

  DigitGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay ui(gfx, engine, keyboard);
  AudioGuard guard;
  guard.lock = [](void*) {};
  guard.unlock = [](void*) {};
  guard.context = nullptr;
  ui.setAudioGuard(guard);
  ui.dismissSplash();

  auto overlayOpen = [&]() { return ui.global_midi_sync_overlay_.isVisible(); };
  auto closeOverlay = [&]() {
    if (overlayOpen()) ui.global_midi_sync_overlay_.close();
  };

  // 1. From SYNTH A: every Alt+digit goes where the table says.
  const char* digits = "1234567890";
  for (const char* d = digits; *d; ++d) {
    const char k = *d;
    ui.goToPage(WorkflowPages::kSynthA);
    closeOverlay();
    CHECK(ui.handleEvent(alt(k)));
    const int want = WorkflowPages::directJumpPage(k);
    if (want == WorkflowPages::kTempoOverlayJump) {
      CHECK(overlayOpen());
      CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);  // TEMPO is not a page
    } else {
      CHECK(!overlayOpen());
      CHECK(ui.currentPageIndex() == want);
    }
  }

  // 2. Fn+7 is TEMPO too, from a page with digit jumps.
  ui.goToPage(WorkflowPages::kSynthA);
  closeOverlay();
  CHECK(ui.handleEvent(fn('7')));
  CHECK(overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);
  closeOverlay();

  // 3. On MIDI PLAYER, Alt+digit leaves (except 8, which is the player itself,
  //    and 7, which opens TEMPO over the player).
  for (const char* d = digits; *d; ++d) {
    const char k = *d;
    ui.goToPage(WorkflowPages::kPlayer);
    closeOverlay();
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(ui.handleEvent(alt(k)));
    const int want = WorkflowPages::directJumpPage(k);
    if (want == WorkflowPages::kTempoOverlayJump) {
      CHECK(overlayOpen());
      CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    } else if (want == WorkflowPages::kPlayer) {
      CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    } else {
      CHECK(ui.currentPageIndex() == want);
    }
    closeOverlay();
  }

  // 4. On MIDI PLAYER, Fn+digit jumps like every other page (Fn+8 stays).
  //    Fn+7 opens TEMPO over the player, as on any page.
  for (const char* d = digits; *d; ++d) {
    const char k = *d;
    ui.goToPage(WorkflowPages::kPlayer);
    closeOverlay();
    CHECK(ui.handleEvent(fn(k)));
    const int want = WorkflowPages::directJumpPage(k);
    if (want == WorkflowPages::kTempoOverlayJump) {
      CHECK(overlayOpen());
      CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    } else {
      CHECK(!overlayOpen());
      CHECK(ui.currentPageIndex() == want);
    }
    closeOverlay();
  }
  // Fn+1 on the player is the table entry (SYNTH A), checked explicitly.
  ui.goToPage(WorkflowPages::kPlayer);
  closeOverlay();
  CHECK(ui.handleEvent(fn('1')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);

  // 5. Plain digits on MIDI PLAYER. Inside the file browser they are swallowed:
  //    no mute, no jump. Outside it they are track mutes and never jump.
  //    (Without a loaded file no MIDI track exists to toggle, so this checks
  //    only that the page keeps the digit: no page change and no overlay.)
  auto* player = dynamic_cast<SmfPlayerPageBase*>(ui.getPage_(WorkflowPages::kPlayer));
  CHECK(player != nullptr);
  for (const char* d = "1234567890"; *d; ++d) {
    ui.goToPage(WorkflowPages::kPlayer);
    closeOverlay();
    CHECK(player->browserVisible_);
    bool activeBefore[10];
    for (int t = 0; t < 10; ++t) activeBefore[t] = engine.isTrackActive(t);
    UIEvent plain{};
    plain.event_type = GROOVEPUTER_KEY_DOWN;
    plain.key = *d;
    CHECK(ui.handleEvent(plain));
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(!overlayOpen());
    // No internal track changes state: '1' must not fall through to the global
    // SYN-A mute (a mutant without the browser swallow fails here).
    for (int t = 0; t < 10; ++t) CHECK(engine.isTrackActive(t) == activeBefore[t]);
  }
  for (const char* d = "1234567890"; *d; ++d) {
    ui.goToPage(WorkflowPages::kPlayer);
    player->browserVisible_ = false;  // set after onEnter, which shows the browser when no file is loaded
    closeOverlay();
    UIEvent plain{};
    plain.event_type = GROOVEPUTER_KEY_DOWN;
    plain.key = *d;
    (void)ui.handleEvent(plain);
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(!overlayOpen());
  }
  ui.goToPage(WorkflowPages::kPlayer);
  player->browserVisible_ = true;

  // 5b. A rename typed in the browser is text entry: Fn+digit does not jump
  //     (on the page or from over TEMPO) and the name stays as it is.
  auto& files = GroovePuterUi::midiFileManager();
  files.mode_ = GroovePuterUi::MidiFileManager::Mode::Rename;
  std::strcpy(files.renameBuffer_, "abc");
  CHECK(ui.getPage_(WorkflowPages::kPlayer)->capturesTextEntry());
  CHECK(ui.handleEvent(fn('1')));
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  CHECK(std::strcmp(files.renameBuffer_, "abc") == 0);
  CHECK(files.mode() == GroovePuterUi::MidiFileManager::Mode::Rename);
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(fn('3')));
  CHECK(overlayOpen());                       // TEMPO over a name dialog stays open
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
  CHECK(std::strcmp(files.renameBuffer_, "abc") == 0);
  closeOverlay();
  files.mode_ = GroovePuterUi::MidiFileManager::Mode::Browse;
  CHECK(!ui.getPage_(WorkflowPages::kPlayer)->capturesTextEntry());

  // 6. TEMPO open: Fn/Alt+digit closes it and jumps; Fn/Alt+7 only closes.
  //    The digit must not reach the overlay, so the tempo does not move.
  const float bpmBefore = engine.projectBpm();
  ui.goToPage(WorkflowPages::kSynthA);
  closeOverlay();
  CHECK(ui.handleEvent(alt('Y')));  // Alt+Y opens the overlay from any page
  CHECK(overlayOpen());
  closeOverlay();
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(fn('3')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kDrums);
  CHECK(engine.projectBpm() == bpmBefore);

  ui.goToPage(WorkflowPages::kSynthA);
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(alt('7')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);
  CHECK(engine.projectBpm() == bpmBefore);

  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(fn('7')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kSynthA);

  ui.goToPage(WorkflowPages::kSynthA);
  ui.global_midi_sync_overlay_.open();
  CHECK(ui.handleEvent(alt('8')));
  CHECK(!overlayOpen());
  CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);

  // Plain arrows still change the overlay's tempo (unchanged overlay keys).
  ui.goToPage(WorkflowPages::kSynthA);
  ui.global_midi_sync_overlay_.open();
  UIEvent right{};
  right.event_type = GROOVEPUTER_KEY_DOWN;
  right.scancode = GROOVEPUTER_RIGHT;
  CHECK(ui.handleEvent(right));
  CHECK(overlayOpen());
  closeOverlay();

  std::puts("digit jumps (table, TEMPO, MIDI PLAYER): PASS");
  return 0;
}
