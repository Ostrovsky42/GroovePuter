// Exercise the SDL key translation, global shortcuts, and STEPS page together.
#define main grooveputerDesktopMain
#include "../platform_sdl/sdl_main.cpp"
#undef main

#include <cassert>
#include <cstring>
#include "src/ui/workflow_mode.h"

int main() {
  assert(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) == 0);
  static AppState app;
  auto& engine = app.audio.synth;
  engine.init();
  engine.setSongMode(false);
  auto& manager = engine.sceneManager();
  auto& dx = manager.currentScene().dx;
  dx = {};
  {
    SDLDisplay gfx(240, 135);
    gfx.begin();
    MiniAcidDisplay ui(gfx, engine, app.keyboard);
    ui.dismissSplash();
    app.ui = &ui;
    auto press = [&](SDL_Scancode scan, SDL_Keymod mod = KMOD_NONE) {
      SDL_Event event{};
      event.type = SDL_KEYDOWN;
      event.key.keysym.scancode = scan;
      event.key.keysym.sym = SDL_GetKeyFromScancode(scan);
      event.key.keysym.mod = mod;
      assert(SDL_PushEvent(&event) == 1);
      handleEvents(app);
      ui.update();
    };
    auto check = [&](int page, auto& src, auto& dst) {
      ui.goToPage(page);
      ui.update();
      for (int i = 0; i < 16; ++i) {
        src.steps[i].note = 51 + i;
        dst.steps[i].note = 40;
        src.steps[i].velocity = 61 + i;
      }
      const auto a = src, b = dst;
      press(SDL_SCANCODE_L);
      press(SDL_SCANCODE_A, KMOD_CTRL);
      press(SDL_SCANCODE_C, KMOD_CTRL);
      press(SDL_SCANCODE_DOWN);
      assert(!std::memcmp(&a, &src, sizeof(a)) && !std::memcmp(&b, &dst, sizeof(b)));
      press(SDL_SCANCODE_V, KMOD_CTRL);
      assert(!std::memcmp(&a, &src, sizeof(a)) && !std::memcmp(&a, &dst, sizeof(a)));
      press(SDL_SCANCODE_Z, KMOD_CTRL);
      assert(!std::memcmp(&a, &src, sizeof(a)) && !std::memcmp(&b, &dst, sizeof(b)));
      assert(ui.currentPageIndex() == page);
      press(SDL_SCANCODE_L);
    };
    for (int v : {0, 1}) {
      engine.set303PatternIndex(v, 0);
      check(v ? WorkflowPages::kSynthB : WorkflowPages::kSynthA,
            manager.editSynthPattern(v, 0), manager.editSynthPattern(v, 1));
    }
    check(WorkflowPages::kDx, dx.patterns[0], dx.patterns[1]);
    app.ui = nullptr;
  }
  SDL_Quit();
}
