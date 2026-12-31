// First use from isolated, empty storage. No loaded scene or external device.
#define main existing_melody_settings_fixture
#include "test_melody_bar_selection_and_note_settings.cpp"
#undef main
#include "seqtrak_ui_screen.h"
#include "src/platform/cardputer_ui_session.h"

int main() {
  using namespace GroovePuterPlatform;
  static_assert(resolveGeneration(4, false) == GenerationMode::Off);
  static_assert(resolveGeneration(2, true) == GenerationMode::Off);
  static_assert(resolveGeneration(255, true) == GenerationMode::Off);
  static_assert(resolveGeneration(4, true) == GenerationMode::Atlas4);
  assert(!saveDeviceGeneration(GenerationMode::Atlas4));
  assert(generationMode() == GenerationMode::Off);
  SD.setRoot(std::filesystem::current_path());
  PatternPagingService::setProjectName("default");
  SceneStorageSdl storage;
  MiniAcid engine(22050, &storage);
  engine.init();
  Screen screen;
  screen.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(screen, engine, keyboard);
  display.dismissSplash();
  assert(display.currentPageIndex() == WorkflowPages::kPattern);
  assert(!engine.songModeEnabled() && !engine.isPlaying());
  const auto& scene = engine.sceneManager().currentScene();
  for (int bank = 0; bank < kBankCount; ++bank) {
    for (int slot = 0; slot < Bank<SynthPattern>::kPatterns; ++slot) {
      for (const auto& s : scene.synthABanks[bank].patterns[slot].steps) assert(s.note < 0);
      for (const auto& s : scene.synthBBanks[bank].patterns[slot].steps) assert(s.note < 0);
      for (const auto& v : scene.drumBanks[bank].patterns[slot].voices)
        for (const auto& s : v.steps) assert(!s.hit);
    }
  }
  for (const auto& pattern : scene.dx.patterns)
    for (const auto& step : pattern.steps) assert(!step.note);
  const auto before = engine.sceneManager().dumpCurrentScene();
  auto draw = [&](const char* name, const char* label) {
    screen.text.clear();
    display.update();
    if (const char* dir = std::getenv("GP_BOOT_FRAMES"))
      screen.capture(std::string(dir) + "/" + name + ".bmp");
    if (screen.text.find(label) == std::string::npos)
      std::fprintf(stderr, "%s expected %s in %s\n", name, label, screen.text.c_str());
    assert(screen.text.find(label) != std::string::npos);
  };
  draw("overview", "FN+7");
  auto fnM = keyEvent('m'); fnM.meta = true;
  assert(display.handleEvent(fnM));
  auto up = scanEvent(GROOVEPUTER_UP);
  assert(display.handleEvent(up));
  draw("launcher", "GENERATE [OFF]");
  assert(screen.text.find("ATLAS 4") != std::string::npos);
  auto enter = keyEvent('\n');
  assert(display.handleEvent(enter));
  assert(display.currentPageIndex() == WorkflowPages::kProject);
  draw("device", "Generation");
  assert(screen.text.find("OFF") != std::string::npos);
  assert(screen.text.find("ATLAS 4") != std::string::npos);
  assert(screen.text.find("Main Volume") != std::string::npos);
  assert(screen.text.find("Battery") != std::string::npos);
  auto right = scanEvent(GROOVEPUTER_RIGHT);
  assert(display.handleEvent(right));
  assert(display.handleEvent(enter));
  draw("unavailable", "OFF");
  assert(!engine.isPlaying());
  assert(before == engine.sceneManager().dumpCurrentScene());
}
