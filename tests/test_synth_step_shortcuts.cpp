// Exercise the actual fallback after MiniAcidDisplay declines a key. Testing
// just the page would miss the host silently regenerating the other synth.
#define main grooveputerDesktopMain
#include "../platform_sdl/sdl_main.cpp"
#undef main

#include <cassert>
#include <cstring>
#include "src/output/output_ownership.h"
#include "src/state/generation_request_state.h"
#include "src/ui/workflow_mode.h"

static void press(AppState& app, SDL_Scancode sc, SDL_Keymod mod = KMOD_NONE,
                  bool repeat = false) {
  SDL_Event event{};
  event.type = SDL_KEYDOWN;
  event.key.keysym.scancode = sc;
  event.key.keysym.sym = SDL_GetKeyFromScancode(sc);
  event.key.keysym.mod = mod;
  event.key.repeat = repeat;
  const int pushed = SDL_PushEvent(&event);
  assert(pushed == 1);
  handleEvents(app);
}

static void checkSteps(AppState& app, int voice) {
  using namespace GroovePuterOutput;
  auto& engine = app.audio.synth;
  const auto track = voice ? Track::SynthB : Track::SynthA;
  const int page = voice ? WorkflowPages::kSynthB : WorkflowPages::kSynthA;
  app.ui->goToPage(page);
  engine.setSequencedSource(voice, MiniAcid::SequencedSource::Pattern);
  app.ui->update();
  const auto a = engine.synthPatternForDisplay(0);
  const auto b = engine.synthPatternForDisplay(1);
  const auto output = state(track);
  auto unchanged = [&]() {
    assert(app.ui->currentPageIndex() == page);
    assert(engine.currentSequencedSource(voice) == MiniAcid::SequencedSource::Pattern);
    assert(std::memcmp(&a, &engine.synthPatternForDisplay(0), sizeof(a)) == 0);
    assert(std::memcmp(&b, &engine.synthPatternForDisplay(1), sizeof(b)) == 0);
  };

  // Cardputer redraws immediately when the UI reports a handled key.
  UIEvent key{};
  key.event_type = GROOVEPUTER_KEY_DOWN;
  key.key = 'o';
  key.scancode = GROOVEPUTER_O;
  const bool handled = app.ui->handleEvent(key);
  assert(!handled);
  press(app, SDL_SCANCODE_O);
  unchanged();
  press(app, SDL_SCANCODE_O, KMOD_NONE, true);
  unchanged();
  assert(hasExplicitMode(track) == output.explicitMode && mode(track) == output.mode);

  press(app, SDL_SCANCODE_O, KMOD_ALT);
  unchanged();
  assert(hasExplicitMode(track));
  assert(mode(track) == (output.explicitMode ? cycleMode(output.mode) : Mode::Layer));

  const auto level = GroovePuterState::currentGenerationLevel();
  press(app, SDL_SCANCODE_P);
  unchanged();
  const auto next = GroovePuterState::currentGenerationLevel();
  assert(next != level);

  press(app, SDL_SCANCODE_N);
  press(app, SDL_SCANCODE_O);
  press(app, SDL_SCANCODE_RETURN);
  press(app, SDL_SCANCODE_I);
  press(app, SDL_SCANCODE_RETURN);
  press(app, SDL_SCANCODE_P);
  // Default upper row starts at C4. O is the ninth key (G#4).
  const auto& notes = engine.synthPatternForDisplay(voice).steps;
  assert(notes[0].note == 68 && notes[1].note == 67 && notes[2].note == 69);
  assert(GroovePuterState::currentGenerationLevel() == next);
  const auto& other = voice ? a : b;
  assert(std::memcmp(&other, &engine.synthPatternForDisplay(1 - voice), sizeof(other)) == 0);
  press(app, SDL_SCANCODE_N);
}

int main() {
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) return 1;
  static AppState app;
  app.audio.synth.init();
  {
    SDLDisplay gfx(240, 135);
    gfx.begin();
    MiniAcidDisplay display(gfx, app.audio.synth, app.keyboard);
    app.ui = &display;
    display.dismissSplash();
    checkSteps(app, 0);
    checkSteps(app, 1);
    app.ui = nullptr;
  }
  SDL_Quit();
}
