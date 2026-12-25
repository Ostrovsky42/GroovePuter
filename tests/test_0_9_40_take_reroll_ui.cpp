#include <cassert>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/state/slot_content_token.h"
#include "src/state/generation_shape_state.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/performance_keyboard.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/workflow_mode.h"
#include "src/ui/pages/genre_page.h"
#include "src/ui/pages/take_grid.h"
SerialMock Serial;
SDMock SD;
class TextGfx : public IGfx {
 public:
  std::vector<std::string> text;
  void begin() override {} void clear(IGfxColor) override {} void drawPixel(int,int,IGfxColor) override {}
  void drawText(int,int,const char* s) override { if(s) text.emplace_back(s); }
  void drawImage(int,int,const uint16_t*,int,int) override {} void drawRect(int,int,int,int,IGfxColor) override {}
  void drawCircle(int,int,int,IGfxColor) override {} void drawKnobFace(int,int,int,IGfxColor,IGfxColor) override {}
  int head = -1, underline = -1;
  void fillRect(int x,int y,int w,int h,IGfxColor) override {
    if (w == 34 && h == 12 && y == 31) head = x;
    if (w == 34 && h == 2 && y == 95) underline = x;
  } void fillCircle(int,int,int,IGfxColor) override {}
  void drawLine(int32_t,int32_t,int32_t,int32_t,IGfxColor) override {} void setRotation(int) override {}
  void setTextColor(IGfxColor) override {} void setTextColor(uint16_t) override {} void setFont(GfxFont) override {}
  void startWrite() override {} void endWrite() override {} void flush() override {}
  int textWidth(const char* s) const override { return s ? std::strlen(s)*6 : 0; }
  int fontHeight() const override { return 8; } int width() const override { return 240; } int height() const override { return 135; }
};

// Draw only the page so the shell cannot hide a hint crossing into the HUD.
static void checkTakeLayout(MiniAcid& engine) {
  struct GridGfx : TextGfx {
    bool shaded = false, framed = false, keptTile = false, marked = false;
    void drawText(int x, int y, const char* s) override {
      assert(x >= 0 && x + textWidth(s) <= width());
      assert(y >= Layout::CONTENT.y && y + fontHeight() <= Layout::PERFORMANCE_HUD.y);
      if (!std::strcmp(s, "#")) marked = true;
      TextGfx::drawText(x, y, s);
    }
    void fillRect(int x, int y, int w, int h, IGfxColor color) override {
      assert(y >= Layout::CONTENT.y && y + h <= Layout::PERFORMANCE_HUD.y);
      if (w == 38 && h == 12 && color.color16() == UI::themePalette().selectBg.color16())
        shaded = true;
      if (w == 14 && h == 10 && color.color16() == UI::themePalette().text.color16())
        keptTile = true;
      TextGfx::fillRect(x, y, w, h, color);
    }
    void drawRect(int, int, int w, int h, IGfxColor color) override {
      if (w == 38 && h == 14 && color.color16() == UI::themePalette().focus.color16())
        framed = true;
    }
  };
  GridGfx gfx;
  GenrePage page(gfx, engine, {});
  auto& grid = TakeUi::grid;
  grid.take_session_.active = true;
  grid.take_grid_row_ = 3;
  page.draw(gfx);
  assert(gfx.framed && gfx.shaded && !gfx.keptTile && !gfx.marked);
  assert(gfx.text.back().find("ENT KEEP") != std::string::npos);
  grid.take_kept_mask_ = 1u << 8;  // LEAD, bar 1, under the cursor.
  grid.take_session_.clipboard = {true, 0, 3};
  gfx = {};
  page.draw(gfx);
  assert(gfx.framed && gfx.shaded && gfx.keptTile && gfx.marked);
  assert(gfx.text.back().find("PASTE  LEAD") != std::string::npos);
  grid = {};
}

static void press(MiniAcidDisplay& d, char c) { UIEvent e{}; e.event_type=GROOVEPUTER_KEY_DOWN; e.key=c; d.handleEvent(e); }
static void ctrl(MiniAcidDisplay& d, char key, KeyScanCode code = GROOVEPUTER_NO_SCANCODE) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.ctrl = true;
  e.key = key;
  e.scancode = code;
  assert(d.handleEvent(e));
}
static void scan(MiniAcidDisplay& d, KeyScanCode code) {
  UIEvent e{}; e.event_type = GROOVEPUTER_KEY_DOWN; e.scancode = code;
  assert(d.handleEvent(e));
}
int main() {
  SD.setRoot(std::filesystem::current_path());
  PatternPagingService::setProjectName("take-ui");
  SceneStorageSdl storage; storage.setCurrentSceneName("default"); MiniAcid engine(44100,&storage); engine.init();
  checkTakeLayout(engine);
  engine.setSongMode(false); auto& scene=engine.sceneManager().currentScene();
  scene.songs[0] = Song{}; scene.songs[0].length = 1;
  scene.genre.harmonicAuto = false; scene.genre.harmonicStrategy = 0;
  scene.genre.generativeMode=static_cast<uint8_t>(GenerativeMode::Techno); scene.genre.recipe=0;
  engine.genreManager().setGenerativeMode(GenerativeMode::Techno); engine.genreManager().setRecipe(0);
  TextGfx gfx; MusicalEventRouter router; PerformanceKeyboard keyboard(router); MiniAcidDisplay display(gfx,engine,keyboard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kGenre);
  display.update();
  // Techno STEPS follows the 0.9.65 ostinato. Working melodies derive from those steps.
  auto digest = [](const auto& value, uint64_t h = 1469598103934665603ULL) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
    for (size_t i = 0; i < sizeof(value); ++i) h = (h ^ bytes[i]) * 1099511628211ULL;
    return h;
  };
  // STEPS edits the project key only. Return to the original key for the goldens.
  const auto originalBass = digest(scene.synthABanks);
  const int originalRoot = scene.generatorParams.scaleRoot;
  for (int i = 0; i < 4; ++i) scan(display, GROOVEPUTER_DOWN);
  scan(display, GROOVEPUTER_RIGHT);
  assert(scene.generatorParams.scaleRoot == (originalRoot + 1) % 12);
  assert(originalBass == digest(scene.synthABanks));
  scan(display, GROOVEPUTER_LEFT);
  for (int i = 0; i < 4; ++i) scan(display, GROOVEPUTER_UP);
  press(display, 'g');
  const auto steps = digest(scene.synthABanks, digest(scene.synthBBanks, digest(scene.drumBanks)));
  assert(steps == 5919862018149230916ULL);
  scan(display, GROOVEPUTER_TAB);
  for (int voice = 0; voice < 2; ++voice) {
    scan(display, GROOVEPUTER_RIGHT);
    press(display, 'g');
    const auto* notes = engine.readableWorkingMelody(voice);
    assert(notes && notes->count);
    assert(digest(*notes) == (voice ? 8118384534966265142ULL : 4541988343926366289ULL));
  }
  scan(display, GROOVEPUTER_RIGHT);
  const Song original = scene.songs[0];
  press(display,'g');
  assert(!memcmp(&original, &scene.songs[0], sizeof original));
  gfx.text.clear(); display.update();
  bool grid=false, drum=false, hint=false;
  for(const auto& s:gfx.text) { grid |= s=="ALL"; drum |= s=="DRUM"; hint |= s.find("G ROLL")!=std::string::npos; }
  grid = grid && drum && hint;
  if(!grid) { for(const auto& s:gfx.text) std::fprintf(stderr,"UI: %s\n",s.c_str()); }
  assert(grid);
  auto checkMutes = [&] {
    const bool a = engine.is303Muted(), kick = engine.isKickMuted();
    press(display, '1');
    assert(engine.is303Muted() != a && engine.isKickMuted() == kick);
    press(display, '3');
    assert(engine.isKickMuted() != kick);
  };
  const bool initialA = engine.is303Muted(), initialKick = engine.isKickMuted();
  checkMutes();
  assert(engine.draftFirstSlot() >= 0);
  auto frame = [&](const char* fragment) {
    gfx.text.clear();
    gfx.head = gfx.underline = -1;
    display.update();
    for (const auto& label : gfx.text)
      if (label.find(fragment) != std::string::npos) return true;
    return false;
  };
  press(display,'x');
  assert(engine.draftFirstSlot() >= 0 && frame("KEEP 0/12"));
  const int first = engine.draftFirstSlot();
  constexpr int n = Bank<SynthPattern>::kPatterns;
  const auto common = scene.genre;
  const auto snapshot = scene;
  scan(display, GROOVEPUTER_RIGHT);
  scan(display, GROOVEPUTER_DOWN);
  press(display, '\n'); // KEEP bass in BAR2.
  scan(display, GROOVEPUTER_TAB);
  assert(frame("TAKE BAR 2") && frame("RECIPE") && frame("RHYTHM") && frame("LIVELY"));
  scan(display, GROOVEPUTER_RIGHT);
  assert(frame(GenreCatalog::recipeName(kTechnoCorpusRecipeId)));
  scan(display, GROOVEPUTER_DOWN);
  scan(display, GROOVEPUTER_RIGHT);
  scan(display, GROOVEPUTER_DOWN);
  scan(display, GROOVEPUTER_RIGHT);
  assert(frame("P1"));
  scan(display, GROOVEPUTER_DOWN);
  scan(display, GROOVEPUTER_RIGHT); // KEY is locked.
  press(display, 'm');
  assert(frame("TAB ON ALL TO CHANGE KEY"));
  assert(scene.generatorParams.scaleRoot == snapshot.generatorParams.scaleRoot &&
         scene.generatorParams.scale == snapshot.generatorParams.scale);
  scan(display, GROOVEPUTER_DOWN);
  scan(display, GROOVEPUTER_LEFT);
  assert(frame("CALM"));
  press(display, 'g');
  assert(!memcmp(&common, &scene.genre, sizeof common));
  for (int j = 0; j < 4; ++j) {
    const int slot = first + j;
    assert(!memcmp(&scene.synthABanks[slot/n].patterns[slot%n],
                   &snapshot.synthABanks[slot/n].patterns[slot%n], sizeof(SynthPattern)));
    const bool changed = GroovePuterMaterial::slotContentToken(scene, slot) !=
                         GroovePuterMaterial::slotContentToken(snapshot, slot);
    assert(changed == (j == 1));
  }
  scan(display, GROOVEPUTER_TAB);
  assert(frame("P1 C") && frame("KEEP 1/12"));
  ctrl(display, 'c');
  assert(frame("PASTE  BASS  BAR 2 -> 2"));
  scan(display, GROOVEPUTER_ESCAPE);
  press(display, '\n');
  scan(display, GROOVEPUTER_LEFT);
  scan(display, GROOVEPUTER_UP);
  scan(display, GROOVEPUTER_TAB);
  assert(frame("TAKE BAR 1"));
  scan(display, GROOVEPUTER_ESCAPE);
  press(display,'o');
  assert(frame("OFF"));
  press(display,' ');
  assert(engine.isPlaying() && engine.draftBar() == 1);
  assert(frame("BAR 2/4 >") && gfx.head == 118 && gfx.underline == gfx.head);
  int16_t audio[512]{};
  for (int n = 0; n < 512 && engine.draftBar() == 1; ++n)
    engine.generateAudioBuffer(audio, 512);
  assert(frame("BAR 3/4 >") && gfx.head == 158 && gfx.underline == gfx.head);
  press(display,'g');
  assert(engine.isPlaying() && engine.draftBar() == 1);
  press(display,' ');
  press(display,'o');
  assert(frame("KEEP 0/12"));
  press(display,0x1b);
  assert(frame("SAVE 4 BARS"));
  press(display,0x1b);
  assert(frame("G ROLL"));
  press(display,'\n'); press(display,'g'); press(display,0x1b);
  assert(frame("DRUM"));
  press(display,'x');
  assert(engine.draftFirstSlot() < 0);
  assert(engine.is303Muted() == initialA && engine.isKickMuted() == initialKick);
  checkMutes();
  const Song beforePaste = scene.songs[0];
  press(display,'g');
  scan(display, GROOVEPUTER_DOWN);
  ctrl(display, 'c');
  assert(frame("PASTE  BASS"));
  scan(display, GROOVEPUTER_UP);
  scan(display, GROOVEPUTER_RIGHT);
  scan(display, GROOVEPUTER_DOWN);
  assert(frame("PASTE  BASS  BAR 1 -> 2"));
  const int local = engine.draftFirstSlot();
  const auto beforeCancel = GroovePuterMaterial::slotContentToken(scene, local + 1);
  press(display,0x1b);
  assert(frame("KEEP 0/12"));
  assert(beforeCancel == GroovePuterMaterial::slotContentToken(scene, local + 1));
  scan(display, GROOVEPUTER_LEFT);
  ctrl(display, 'c');
  scan(display, GROOVEPUTER_RIGHT);
  press(display, 'g');
  assert(!frame("PASTE  BASS"));
  ctrl(display, 'v');
  assert(frame("KEEP 0/12"));
  assert(beforeCancel == GroovePuterMaterial::slotContentToken(scene, local + 1));
  scan(display, GROOVEPUTER_LEFT);
  for (char cancel : {'i', 'p', 'o', '\t', '1'}) {
    ctrl(display, 'c');
    assert(frame("PASTE  BASS"));
    press(display, cancel);
    assert(!frame("PASTE  BASS"));
    assert(frame("KEEP 0/12"));
  }
  ctrl(display, 3, GROOVEPUTER_C);
  assert(frame("PASTE  BASS"));
  scan(display, GROOVEPUTER_RIGHT);
  ctrl(display, 22, GROOVEPUTER_V);
  assert(frame("KEEP 1/12"));
  const auto bass = [&](int slot) -> const SynthPattern& {
    return scene.synthABanks[slot / Bank<SynthPattern>::kPatterns]
        .patterns[slot % Bank<SynthPattern>::kPatterns];
  };
  assert(!memcmp(&bass(local), &bass(local + 1), sizeof(SynthPattern)));
  scan(display, GROOVEPUTER_UP);
  scan(display, GROOVEPUTER_UP);
  ctrl(display, 'c');
  assert(frame("PASTE  FULL"));
  scan(display, GROOVEPUTER_RIGHT);
  ctrl(display, 'v');
  assert(frame("KEEP 4/12"));
  assert(GroovePuterMaterial::slotContentToken(scene, local + 1) ==
         GroovePuterMaterial::slotContentToken(scene, local + 2));
  ctrl(display, 'z');
  assert(!memcmp(&scene.songs[0], &beforePaste, sizeof(Song)));
  press(display,'g');
  press(display,'o');
  scan(display, GROOVEPUTER_RIGHT);
  press(display,'\n');
  press(display,0x1b);
  assert(frame("SAVE 3 BARS"));
  press(display,'\n');
  assert(frame("PLACE TAKE  3 BARS"));
  assert(!memcmp(&scene.songs[0], &beforePaste, sizeof(Song)));
  scan(display, GROOVEPUTER_ESCAPE);
  assert(frame("G ROLL"));
  scan(display, GROOVEPUTER_ESCAPE);
  press(display, '\n');
  scene.songs[0].positions[1].patterns[3] = 9;
  press(display, '\n');
  assert(frame("OVERWRITE ROWS 1-3? ENT YES  ESC NO"));
  const Song beforeNo = scene.songs[0];
  scan(display, GROOVEPUTER_DOWN); // The confirmation locks its range.
  assert(frame("OVERWRITE ROWS 1-3?"));
  scan(display, GROOVEPUTER_ESCAPE);
  assert(frame("PLACE TAKE  3 BARS  001-003"));
  assert(!memcmp(&beforeNo, &scene.songs[0], sizeof(Song)));
  scan(display, GROOVEPUTER_DOWN);
  scan(display, GROOVEPUTER_DOWN);
  press(display, '\n');
  assert(scene.songs[0].length == 5 && !frame("G ROLL"));
  assert(scene.songs[0].positions[1].patterns[3] == 9);
  ctrl(display, 'z');
  assert(scene.songs[0].length == 1 && scene.songs[0].positions[1].patterns[3] == 9);
  // Placement left the stopped SONG cursor on row 3. The transport position
  // can differ from that cursor. Alt+J must carry the cursor, even after G.
  auto jump = [&] {
    UIEvent event{};
    event.event_type = GROOVEPUTER_KEY_DOWN;
    event.alt = true;
    event.key = 'j';
    event.scancode = GROOVEPUTER_J;
    assert(display.handleEvent(event));
  };
  assert(GroovePuterState::cycleGenerationTarget() == GroovePuterState::GenerationTarget::Steps);
  engine.start();
  jump();
  assert(frame("STOP FIRST") && engine.isPlaying());
  assert(GroovePuterState::generationTarget() == GroovePuterState::GenerationTarget::Steps);
  engine.stop();
  scene.songs[0].length = 7;
  scene.songs[0].positions[2].patterns[3] = 8;
  scene.songs[0].positions[3].patterns[3] = 7;
  const Song beforeOverwrite = scene.songs[0];
  engine.setSongPosition(0);
  jump();
  assert(GroovePuterState::generationTarget() == GroovePuterState::GenerationTarget::Take);
  assert(frame("DRAFT") && frame("TAB GEN"));
  press(display, 'g');
  assert(frame("G ROLL"));
  press(display, '\n');
  scan(display, GROOVEPUTER_RIGHT);
  scan(display, GROOVEPUTER_RIGHT);
  press(display, 'o');
  scan(display, GROOVEPUTER_RIGHT);
  press(display, 'o');
  scan(display, GROOVEPUTER_ESCAPE);
  assert(frame("SAVE 2 BARS"));
  press(display, '\n');
  assert(frame("OVERWRITE ROWS 3-4? ENT YES  ESC NO"));
  scan(display, GROOVEPUTER_ESCAPE);
  assert(frame("PLACE TAKE  2 BARS  003-004"));
  assert(!memcmp(&beforeOverwrite, &scene.songs[0], sizeof(Song)));
  press(display, '\n');
  assert(frame("OVERWRITE ROWS 3-4?"));
  press(display, '\n');
  assert(engine.draftFirstSlot() < 0);
  for (int row : {2, 3}) {
    assert(scene.songs[0].positions[row].patterns[3] == -1);
    assert(scene.songs[0].positions[row].patterns[2] >= 0);
  }
  ctrl(display, 'z');
  assert(!memcmp(&beforeOverwrite, &scene.songs[0], sizeof(Song)));
  scene.generatorParams.scale = static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor);
  display.goToPage(WorkflowPages::kGenre);
  press(display, 'g');
  assert(frame("G ROLL"));
  const int oldKey = scene.generatorParams.scaleRoot;
  const int start = engine.draftFirstSlot();
  scan(display, GROOVEPUTER_DOWN);
  press(display, '\n'); // Keep the first bass.
  auto& kept = scene.synthABanks[start/n].patterns[start%n];
  kept = {};
  kept.steps[0].note = 39 + oldKey; // minor third
  for (int slot = start; slot < start + 4; ++slot) {
    scene.synthABanks[slot/n].patterns[slot%n] = kept;
    scene.synthBBanks[slot/n].patterns[slot%n] = kept;
  }
  auto& lead = scene.synthBBanks[start/n].patterns[start%n];
  auto& last = scene.synthBBanks[(start+3)/n].patterns[(start+3)%n];
  auto keyRow = [&] {
    scan(display, GROOVEPUTER_TAB);
    assert(frame("TAKE ALL") && frame("RECIPE"));
    for (int i = 0; i < 4; ++i) scan(display, GROOVEPUTER_DOWN);
  };
  const auto beats = digest(scene.drumBanks);
  const int newKey = (oldKey + 1) % 12;
  scan(display, GROOVEPUTER_LEFT);
  keyRow();
  scan(display, GROOVEPUTER_RIGHT);
  assert(scene.generatorParams.scaleRoot == newKey);
  assert(kept.steps[0].note == 39 + newKey && lead.steps[0].note == 39 + newKey);
  scan(display, GROOVEPUTER_TAB);
  assert(frame("G ROLL") && scene.generatorParams.scaleRoot == newKey);
  const auto& draft = TakeUi::grid.take_session_;
  assert(draft.recipe.materialization.rootPitchClass == newKey);
  assert(beats == digest(scene.drumBanks));
  const auto rolls = digest(draft.rerollOrdinal);
  press(display, 'g');
  assert(rolls != digest(draft.rerollOrdinal));
  assert(draft.recipe.materialization.rootPitchClass == newKey && kept.steps[0].note == 39 + newKey);

  for (int slot = start; slot < start + 4; ++slot) {
    scene.synthABanks[slot/n].patterns[slot%n] = kept;
    scene.synthBBanks[slot/n].patterns[slot%n] = kept;
  }
  // An out-of-range shift on the last lead refuses the entire edit.
  last.steps[0].note = newKey == 11 ? 0 : 127;
  keyRow();
  scan(display, GROOVEPUTER_RIGHT);
  assert(frame("CANNOT TRANSPOSE"));
  assert(scene.generatorParams.scale == static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor));
  assert(kept.steps[0].note == 39 + newKey && lead.steps[0].note == 39 + newKey);
  assert(scene.generatorParams.scaleRoot == newKey);
  last = kept;
  last.steps[1].note = 40 + newKey;
  press(display, 'm');
  assert(last.steps[1].note == 41 + newKey);
  assert(kept.steps[0].note == 40 + newKey && last.steps[0].note == 40 + newKey);
  assert(lead.steps[0].note == 40 + newKey);
  press(display, '\n');
  assert(frame("SCALE SELECT"));
  scan(display, GROOVEPUTER_DOWN);
  press(display, '\n');
  assert(kept.steps[0].note == 39 + newKey && last.steps[0].note == 39 + newKey);
  scan(display, GROOVEPUTER_ESCAPE);
  assert(frame("G ROLL") && draft.recipe.materialization.scaleTypeValue == GroovePuterRhythm::kScaleDorian);
  assert(scene.generatorParams.scale == static_cast<ScaleType>(GroovePuterRhythm::kScaleDorian));
  scan(display, GROOVEPUTER_RIGHT);
  press(display, 'o');
  scan(display, GROOVEPUTER_LEFT);
  keyRow();
  scan(display, GROOVEPUTER_RIGHT);
  scan(display, GROOVEPUTER_TAB);
  const int finalKey = (newKey + 1) % 12;
  assert(kept.steps[0].note == 39 + newKey && last.steps[0].note == 39 + finalKey);
  scan(display, GROOVEPUTER_RIGHT);
  press(display, 'o');
  assert(kept.steps[0].note == 39 + finalKey);
  ctrl(display, 'c');
  assert(frame("PASTE  BASS  BAR 1 -> 1"));
  display.goToPage(WorkflowPages::kArrange);
  assert(engine.draftFirstSlot() < 0);
  assert(scene.generatorParams.scaleRoot == oldKey);
  assert(scene.generatorParams.scale == static_cast<ScaleType>(GroovePuterRhythm::kScaleMinor));
  assert(!engine.songModeEnabled());
  checkMutes();
  return 0;
}
