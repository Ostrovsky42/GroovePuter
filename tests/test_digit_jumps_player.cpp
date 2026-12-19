// Alt/Fn+digit through MiniAcidDisplay::handleEvent. Final table: 1 SYNTH A,
// 2 SYNTH B, 3 DRUMS, 4 HUB OVERVIEW, 5 SONG, 6 PERFORM, 7 TEMPO (the Alt+Y MIDI
// sync overlay, not a page), 8 MIDI PLAYER, 9 GENRE, 0 PROJECT.
// On MIDI PLAYER, Fn+1..9 mute tracks and Fn+0 does nothing; Alt+digit jumps.
#include <cassert>
#include <cstdio>
#include <cstring>

#define private public
#include "src/dsp/miniacid_engine.h"
#include "src/ui/miniacid_display.h"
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

  // 4. On MIDI PLAYER, Fn+1..9 mute tracks and Fn+0 is swallowed: none jumps.
  for (const char* d = "1234567890"; *d; ++d) {
    ui.goToPage(WorkflowPages::kPlayer);
    closeOverlay();
    // Fn+digit may be consumed (mute) or fall through (Fn+0); either way no page jump.
    (void)ui.handleEvent(fn(*d));
    CHECK(ui.currentPageIndex() == WorkflowPages::kPlayer);
    CHECK(!overlayOpen());  // Fn+7 is a track mute here, not TEMPO
    closeOverlay();
  }

  std::puts("digit jumps (table, TEMPO, MIDI PLAYER): PASS");
  return 0;
}
