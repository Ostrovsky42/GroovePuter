#include "legacy_generation_fixture.h"
// GENRE usability (2026-11-10 audit): what the page says about tempo, about
// the 4-bar path and about a choice that was never applied.
//
//  U1  the genre's tempo corridor is on the GENRE row; a project tempo outside
//      it is named on the status line together with the key that fixes it
//  U1  NEW STEPS + TEMPO names the tempo it will set, and sets exactly that
//  U2  returning from GEN reflects the actual G target and its protection
//  U3  leaving GENRE with an unapplied choice says which genre stays active,
//      and changes nothing
//  U3  MATERIAL names the active genre and the project tempo
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/dsp/miniacid_engine.h"
#include "src/generation/composition/generation_profile.h"
#include "src/input/performance_keyboard.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/state/generation_shape_state.h"
#include "src/ui/genre_tempo_text.h"
#include "src/ui/pages/genre_page.h"
#include "src/ui/screen_geometry.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/workflow_mode.h"

SerialMock Serial;
SDMock SD;

namespace {

class TextGfx : public IGfx {
 public:
  std::vector<std::string> texts;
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
  int textWidth(const char* s) const override { return s ? static_cast<int>(std::strlen(s)) * 6 : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

int failures = 0;

void expect(bool ok, const char* what) {
  if (!ok) {
    std::printf("FAIL %s\n", what);
    ++failures;
  }
}

// Inspect the page before the shell can paint over a misplaced label.
class ProfileGfx : public TextGfx {
 public:
  std::vector<LayoutRect> labels;
  void drawText(int x, int y, const char* s) override {
    check({x, y, textWidth(s), fontHeight()});
    TextGfx::drawText(x, y, s);
  }
  void fillRect(int x, int y, int w, int h, IGfxColor) override {
    expect(x >= 0 && x + w <= width() && y >= Layout::CONTENT.y &&
               y + h <= Layout::PERFORMANCE_HUD.y,
           "profile backgrounds and cursor stay inside the body");
  }
 private:
  void check(LayoutRect r) {
    expect(r.x >= 0 && r.x + r.w <= width() && r.y >= Layout::CONTENT.y &&
               r.y + r.h <= Layout::PERFORMANCE_HUD.y,
           "profile label fits between header and transport");
    for (const auto& p : labels) {
      expect(r.x + r.w <= p.x || p.x + p.w <= r.x || r.y + r.h <= p.y ||
                 p.y + p.h <= r.y, "profile labels do not overlap");
    }
    labels.push_back(r);
  }
};

bool shows(const TextGfx& gfx, const std::string& needle) {
  for (const std::string& text : gfx.texts) {
    if (text.find(needle) != std::string::npos) return true;
  }
  return false;
}

void expectShown(const TextGfx& gfx, const std::string& needle, const char* what) {
  if (shows(gfx, needle)) return;
  std::printf("FAIL %s: \"%s\" not on screen. Screen:\n", what, needle.c_str());
  for (const std::string& text : gfx.texts) std::printf("    | %s\n", text.c_str());
  ++failures;
}

// The value of the RECIPE row itself: the status line can name the active recipe too.
void expectRecipe(const TextGfx& gfx, const std::string& name, const char* what) {
  for (std::size_t i = 0; i + 1 < gfx.texts.size(); ++i) {
    if (gfx.texts[i] != "RECIPE") continue;
    if (gfx.texts[i + 1] == name) return;
    std::printf("FAIL %s: RECIPE is \"%s\", expected \"%s\"\n", what, gfx.texts[i + 1].c_str(),
                name.c_str());
    ++failures;
    return;
  }
  expect(false, what);
}

UIEvent key(char c) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = c;
  return e;
}

UIEvent nav(KeyScanCode scancode) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.scancode = scancode;
  return e;
}

void frame(MiniAcidDisplay& display, TextGfx& gfx) {
  gfx.texts.clear();
  display.update();
}

void press(MiniAcidDisplay& display, TextGfx& gfx, UIEvent event) {
  display.handleEvent(event);
  frame(display, gfx);
}

bool samePattern(const SynthPattern& a, const SynthPattern& b) {
  for (int i = 0; i < SynthPattern::kSteps; ++i) {
    if (a.steps[i].note != b.steps[i].note || a.steps[i].slide != b.steps[i].slide ||
        a.steps[i].accent != b.steps[i].accent) return false;
  }
  return true;
}

}  // namespace

int main() {
  const auto root = std::filesystem::temp_directory_path() / "gp_genre_page_usability";
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("genreux", 0);
  PatternPagingService::setProjectName("genreux");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  MiniAcid engine(44100, &storage);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(100.0f);
  Scene& scene = engine.sceneManager().currentScene();
  scene.genre = GenreSettings{};  // Acid / BASE, APPLY = PROFILE ONLY

  TextGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kGenre);
  frame(display, gfx);

  // --- U1: the corridor is on the row, the mismatch on the status line.
  expectShown(gfx, "GENRE 1/3", "GENRE retains the generation tabs");
  expectShown(gfx, "Acid  118-150", "GENRE row carries the corridor");
  expectShown(gfx, "!", "mismatched tempo has a visible indicator");
  expectShown(gfx, "ACID 100 BPM (118-150) M:+TEMPO", "tempo outside the corridor is named");

  // Ten genres to the right of Acid is Techno (saved order, never reordered).
  for (int i = 0; i < 10; ++i) press(display, gfx, nav(GROOVEPUTER_RIGHT));
  expectShown(gfx, "Techno  124-146", "corridor follows the selected genre");
  expect(scene.genre.generativeMode == static_cast<uint8_t>(GenerativeMode::Acid),
         "browsing does not change the active genre");

  // G: new steps, tempo untouched, and the page says the tempo is off.
  press(display, gfx, key('g'));
  frame(display, gfx);
  expectShown(gfx, "NEW STEPS", "one-bar regeneration does not claim it opened TAKE");
  expect(scene.genre.generativeMode == static_cast<uint8_t>(GenerativeMode::Techno),
         "G applies the selected genre");
  expect(std::lround(engine.bpm()) == 100, "plain NEW STEPS leaves the tempo alone");
  expectShown(gfx, "TECHNO 100 BPM (124-146) M:+TEMPO", "after G the mismatch is still named");

  // M, M: PROFILE ONLY -> NEW STEPS -> NEW STEPS + TEMPO; the row names the tempo.
  press(display, gfx, key('m'));
  press(display, gfx, key('m'));
  expectShown(gfx, "STEPS 134 BPM", "APPLY row names the tempo it will set");
  expectShown(gfx, "TECHNO 100 BPM (124-146) G SETS 134", "status names what G will do");

  press(display, gfx, key('g'));
  frame(display, gfx);
  expect(std::lround(engine.bpm()) == 134, "NEW STEPS + TEMPO sets the suggested tempo");
  // --- U2: G follows the GEN target even after Esc returns to GENRE.
  expectShown(gfx, "STEPS 1B", "one-bar steps are explicit");
  expectShown(gfx, "DRUMS+A+B", "regeneration includes drums");
  expectShown(gfx, "TAB GEN", "the target has a discoverable editor");
  auto selectTarget = [&](const char* action) {
    press(display, gfx, key('\t'));
    press(display, gfx, nav(GROOVEPUTER_RIGHT));
    expectShown(gfx, "GEN 2/3", "Tab opens the target editor");
    expectShown(gfx, action, "GEN reports the effective action before returning");
    if (std::strstr(action, "MELODY")) {
      expectShown(gfx, "REQUEST", "requested length may differ from an existing source");
    }
    press(display, gfx, nav(GROOVEPUTER_ESCAPE));
  };
  selectTarget("MELODY A");
  expectShown(gfx, "MELODY A", "A is the only requested synth");
  expectShown(gfx, "KEEP DRUMS", "Melody protects drums");
  selectTarget("MELODY B");
  expectShown(gfx, "MELODY B", "B survives returning from GEN");
  selectTarget("TAKE 4B DRAFT");
  expectShown(gfx, "TAKE", "draft target survives Esc");
  expectShown(gfx, "4B", "draft spans four bars");
  expectShown(gfx, "DRAFT", "G opens a draft");
  engine.start();
  frame(display, gfx);
  expectShown(gfx, "STOP FIRST", "a new draft requires stopped transport");
  engine.stop();
  frame(display, gfx);
  expect(!shows(gfx, "STOP FIRST"), "draft available after stopping");
  expect(!shows(gfx, "G 1 BAR") && !shows(gfx, "STEPS 1B"), "no stale one-bar hint");
  selectTarget("STEPS 1B");
  auto toggleDrums = [&]() {
    press(display, gfx, key('\t'));
    press(display, gfx, nav(GROOVEPUTER_DOWN));
    press(display, gfx, nav(GROOVEPUTER_RIGHT));
    press(display, gfx, nav(GROOVEPUTER_UP));
    press(display, gfx, nav(GROOVEPUTER_ESCAPE));
  };
  toggleDrums();
  expectShown(gfx, "STEPS 1B", "back to the one-bar target");
  expectShown(gfx, "KEEP DRUMS", "STEPS explicitly shows drum protection");
  toggleDrums();
  expectShown(gfx, "DRUMS+A+B", "drums re-enabled");
  expect(!shows(gfx, "KEEP DRUMS"), "drum protection cleared");
  expect(!shows(gfx, "BPM (124-146)"), "no tempo warning inside the corridor");

  // An applied choice leaves quietly (checked first: toasts outlive a frame).
  display.goToPage(WorkflowPages::kPhrase);
  frame(display, gfx);
  expect(!shows(gfx, "NOT APPLIED"), "no notice when the selection is the active genre");
  display.goToPage(WorkflowPages::kGenre);
  frame(display, gfx);

  // --- U3: an unapplied choice is named on the way out and changes nothing.
  const int bank = engine.current303BankIndex(0);
  const int slot = engine.current303PatternIndex(0);
  const SynthPattern before = scene.synthABanks[bank].patterns[slot];
  press(display, gfx, nav(GROOVEPUTER_LEFT));  // House selected, not applied
  expectShown(gfx, "House  112-128", "House is selected");
  expectShown(gfx, "+SOUND", "pending House profile warns about the Enter preset");
  expectShown(gfx, "SCENE Techno", "pending change leaves the active profile visible");
  expectShown(gfx, "* EDIT", "pending change is visible without colour");
  display.goToPage(WorkflowPages::kPhrase);
  frame(display, gfx);
  expectShown(gfx, "HOUSE NOT APPLIED: STILL TECHNO", "leaving names the active genre");
  expect(scene.genre.generativeMode == static_cast<uint8_t>(GenerativeMode::Techno),
         "leaving GENRE applies nothing");
  expect(samePattern(before, scene.synthABanks[bank].patterns[slot]),
         "leaving GENRE keeps the pattern");
  expect(std::lround(engine.bpm()) == 134, "leaving GENRE keeps the tempo");
  expectShown(gfx, "TECHNO 134 BPM (124-146)", "MATERIAL names the active genre and tempo");

  // --- RECIPE list: the new recipes first; a newly chosen genre starts on the first one, the
  // genre of the scene comes back with the recipe it plays.
  scene.genre = GenreSettings{};
  scene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::LoFi);
  scene.genre.recipe = kMinimalSleepRecipeId;
  display.goToPage(WorkflowPages::kPhrase);
  frame(display, gfx);
  MiniAcidDisplay lofi(gfx, engine, keyboard);
  lofi.dismissSplash();
  lofi.goToPage(WorkflowPages::kGenre);
  frame(lofi, gfx);
  expectRecipe(gfx, "Minimal Sleep", "the page opens on the recipe of the scene");
  press(lofi, gfx, nav(GROOVEPUTER_LEFT));
  press(lofi, gfx, nav(GROOVEPUTER_RIGHT));
  expectRecipe(gfx, "Minimal Sleep", "the genre of the scene keeps its recipe");
  scene.genre.generativeMode = static_cast<uint8_t>(GenerativeMode::UkGarage);
  scene.genre.recipe = kBaseRecipeId;
  press(lofi, gfx, nav(GROOVEPUTER_LEFT));
  press(lofi, gfx, nav(GROOVEPUTER_RIGHT));
  expectRecipe(gfx, "Lazy Beat", "a newly chosen genre starts on its first recipe");
  press(lofi, gfx, nav(GROOVEPUTER_DOWN));
  for (const char* name : {"Night Melody", "Original", "Classic Chill", "Drunken Groove",
                           "Lo-Fi House", "Minimal Sleep", "Lazy Beat"}) {
    press(lofi, gfx, nav(GROOVEPUTER_RIGHT));
    expectRecipe(gfx, name, "RECIPE order");
  }

  // Exercise real labels, the widest APPLY and G summaries, and every focus.
  engine.setBpm(300);
  ProfileGfx layout;
  unsigned frames = 0;
  GroovePuterState::toggleGenerationKeepsDrums();
  for (int mode = 0; mode < kGenerativeModeCount; ++mode) {
    const auto genre = static_cast<GenerativeMode>(mode);
    for (uint8_t i = 0; i < GroovePuterRhythm::availableRecipeCount(genre); ++i) {
      GenreRecipeId recipe = kBaseRecipeId;
      if (!GroovePuterRhythm::availableRecipeAt(genre, i, recipe)) continue;
      GenreSettings settings{};
      settings.generativeMode = static_cast<uint8_t>(mode);
      settings.recipe = recipe;
      scene.genre = settings;
      scene.genre.regenerateOnApply = true;
      scene.genre.applyTempoOnApply = true;
      GenrePage page(layout, engine, {});
      for (int field = 0; field < 6; ++field) {
        layout.labels.clear();
        layout.texts.clear();
        page.draw(layout);
        expectShown(layout, "KEEP DRUMS", "drum protection stays visible at every focus");
        expect(!shows(layout, "OWN DRUMS"), "protected drum tracks do not advertise recipe drums");
        expect(std::find(layout.texts.begin(), layout.texts.end(), "KEEP DR") != layout.texts.end(),
               "Enter protection is explicit");
        auto next = nav(GROOVEPUTER_DOWN);
        page.handleEvent(next);
        ++frames;
      }
      const GenreTempoText::Info inside = GenreTempoText::infoFor(settings, 0.0f);
      expect(inside.fit == GenreTempoText::Fit::Below && inside.suggestedBpm >= inside.bpmMin &&
                 inside.suggestedBpm <= inside.bpmMax,
             "every profile has a corridor");
      expect(!GenreTempoText::outside(GenreTempoText::infoFor(
                 settings, static_cast<float>(inside.suggestedBpm))),
             "the suggested tempo is inside its own corridor");
      char row[40];
      GenreTempoText::formatGenreRow(settings, inside, row, sizeof(row));
      expect(std::strlen(row) <= 26, "GENRE row value fits the row");
      char status[56];
      GenreTempoText::formatStatus(settings, GenreTempoText::infoFor(settings, 300.0f),
                                   "G SETS 174", status, sizeof(status));
      expect(std::strlen(status) <= 39, "status line fits 240 px");
    }
  }

  std::printf("Checked %u GENRE frames across %d genres\n", frames, kGenerativeModeCount);
  std::printf(failures ? "FAILED\n" : "test_genre_page_usability OK\n");
  return failures ? 1 : 0;
}
