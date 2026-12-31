#include "legacy_generation_fixture.h"
#include <algorithm>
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
#include "src/generation/migration/quantized_generation_commit.h"
#include "src/input/performance_keyboard.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/ui/arrangement_style.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/workflow_mode.h"
#include "src/ui/pages/genre_page.h"
#include "src/ui/pages/take_grid.h"
#include "src/ui/project_mute_keys.h"
SerialMock Serial;
SDMock SD;
class TextGfx : public IGfx {
 public:
  std::vector<std::string> text;
  void begin() override {} void clear(IGfxColor) override {} void drawPixel(int,int,IGfxColor) override {}
  int loopRows[2]{};
  std::string joinRows[2], joinFooter;
  void drawText(int x,int y,const char* s) override {
    if (!s) return;
    text.emplace_back(s);
    if (y < 32 && std::strncmp(s, "ROW ", 4) == 0) joinRows[x >= 120] = s;
    if (y >= 119 && std::strstr(s, "JOIN ") && std::strchr(s, '>')) joinFooter = s;
  }
  void drawImage(int,int,const uint16_t*,int,int) override {} void drawRect(int,int,int,int,IGfxColor) override {}
  void drawCircle(int,int,int,IGfxColor) override {} void drawKnobFace(int,int,int,IGfxColor,IGfxColor) override {}
  int head = -1, playX[3] = {-1, -1, -1};
  int traceLeft = -1, traceRight = -1;
  bool playingBar(int bar, int step) const {
    const int left = 40 + 50 * (bar - 1);
    const int marker = left + 9 + step * 2 + step / 4;
    return head == left && playX[0] == marker && playX[1] == marker && playX[2] == marker;
  }
  void fillRect(int x,int y,int w,int h,IGfxColor) override {
    // Full row bands in the two SONG panes, excluding cell and cursor fills.
    if (y >= 37 && y < 109 && h == 9 && w >= 110 && w < 120) ++loopRows[x >= 120];
    if (w == 46 && h == 9 && y == 39) head = x;
    if (w == 1 && h == 12 && (y == 51 || y == 67 || y == 83)) playX[(y - 51) / 16] = x;
  } void fillCircle(int,int,int,IGfxColor) override {}
  void drawLine(int32_t x0,int32_t y0,int32_t x1,int32_t y1,IGfxColor) override {
    if (y0 == 26 && y1 == 26) { traceLeft = x0; traceRight = x1; }
  }
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {} void setTextColor(uint16_t) override {} void setFont(GfxFont) override {}
  void startWrite() override {} void endWrite() override {} void flush() override {}
  int textWidth(const char* s) const override { return s ? std::strlen(s)*6 : 0; }
  int fontHeight() const override { return 8; } int width() const override { return 240; } int height() const override { return 135; }
};

// Draw only the page so the shell cannot hide a hint crossing into the HUD.
static void checkTakeLayout(MiniAcid& engine) {
  struct GridGfx : TextGfx {
    bool shaded = false, framed = false, lockBody = false, lockLoop = false;
    void drawText(int x, int y, const char* s) override {
      assert(x >= 0 && x + textWidth(s) <= width());
      assert(y >= Layout::CONTENT.y && y + fontHeight() <= Layout::PERFORMANCE_HUD.y);
      TextGfx::drawText(x, y, s);
    }
    void fillRect(int x, int y, int w, int h, IGfxColor color) override {
      assert(y >= Layout::CONTENT.y && y + h <= Layout::PERFORMANCE_HUD.y);
      const auto palette = UI::arrangementStyle();
      if (x == 40 && y == 82 && w == 46 && h == 14 && color.color16() == palette.cellOff.color16())
        shaded = true;
      if (x == 41 && y == 89 && w == 7 && h == 5 && color.color16() == palette.cursor.color16())
        lockBody = true;
      TextGfx::fillRect(x, y, w, h, color);
    }
    void drawRect(int x, int y, int w, int h, IGfxColor color) override {
      assert(y >= Layout::CONTENT.y && y + h <= Layout::PERFORMANCE_HUD.y);
      if (color.color16() != UI::arrangementStyle().cursor.color16()) return;
      if (x == 39 && y == 81 && w == 48 && h == 16) framed = true;
      if (x == 42 && y == 86 && w == 5 && h == 5) lockLoop = true;
    }
  };
  GridGfx gfx;
  GenrePage page(gfx, engine, {});
  auto& grid = TakeUi::grid;
  grid.take_session_.active = true;
  grid.take_grid_row_ = 3;
  page.draw(gfx);
  assert(gfx.framed && gfx.shaded && !gfx.lockBody && !gfx.lockLoop);
  assert(std::find(gfx.text.begin(), gfx.text.end(), "ENT KEEP") != gfx.text.end());
  grid.take_kept_mask_ = 1u << 8;  // LEAD, bar 1, under the cursor.
  grid.take_session_.clipboard = {true, 0, 3};
  gfx = {};
  page.draw(gfx);
  assert(gfx.framed && gfx.shaded && gfx.lockBody && gfx.lockLoop);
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

static void checkHouseLeadKeep() {
  assert(PatternPagingService::setProjectName("take-house-ui"));
  SceneStorageSdl storage;
  MiniAcid engine(44100, &storage);
  engine.init();
  engine.setSongMode(false);
  engine.genreManager().setGenerativeMode(GenerativeMode::House);
  engine.genreManager().setRecipe(kHouseCorpusRecipeId);
  engine.modeManager().setGenerationSeed(654321);
  GroovePuterState::resetGenerationAttemptState();
  GroovePuterState::selectTakeTarget();
  GroovePuterState::setGenerationLevel(GroovePuterRhythm::RealizationLevel::P3Transformation);
  auto& scene = engine.sceneManager().currentScene();
  scene.feel.patternBars = 1;
  scene.songs[0] = Song{};
  scene.songs[1] = Song{};
  const auto before = scene;
  TextGfx gfx;
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, engine, keyboard);
  display.dismissSplash();
  display.goToPage(WorkflowPages::kGenre);
  display.update();
  press(display, 'g');
  const auto& grid = TakeUi::grid;
  const auto& draft = grid.take_session_;
  assert(draft.active && draft.draft && draft.recipe.genre.recipe == kHouseCorpusRecipeId);
  const int first = draft.recipe.firstLocalSlot;
  constexpr int n = Bank<SynthPattern>::kPatterns;
  assert(!scene.synthBBanks[first / n].patterns[first % n].isEmpty());
  scan(display, GROOVEPUTER_DOWN);
  scan(display, GROOVEPUTER_DOWN);
  press(display, '\n');  // KEEP the opening lead.
  scan(display, GROOVEPUTER_LEFT);
  scan(display, GROOVEPUTER_UP);
  press(display, '\n');  // KEEP all bass.
  scan(display, GROOVEPUTER_UP);
  press(display, '\n');  // KEEP all drums.
  assert(grid.take_kept_mask_ == 0x1ff);
  for (int i = 0; i < 4; ++i) scan(display, GROOVEPUTER_RIGHT);
  press(display, 'o');
  assert(draft.onBars == 7);

  auto checkRoll = [&](unsigned open) {
    const auto previous = draft;
    const auto prior = scene;
    press(display, 'g');
    unsigned changed = 0;
    for (int bar = 0; bar < 4; ++bar) {
      const int slot = first + bar, b = slot / n, i = slot % n;
      assert(!memcmp(&prior.drumBanks[b].patterns[i], &scene.drumBanks[b].patterns[i],
                     sizeof(DrumPatternSet)));
      assert(!memcmp(&prior.synthABanks[b].patterns[i], &scene.synthABanks[b].patterns[i],
                     sizeof(SynthPattern)));
      if (memcmp(&prior.synthBBanks[b].patterns[i], &scene.synthBBanks[b].patterns[i],
                 sizeof(SynthPattern))) changed |= 0x100u << bar;
    }
    assert(!(changed & ~open) && bool(changed) == bool(open));
    for (int cell = 0; cell < 12; ++cell)
      assert((previous.rerollOrdinal[cell] != draft.rerollOrdinal[cell]) ==
             bool(changed & (1u << cell)));
  };
  checkRoll(0x600); // Grid G covers ALL enabled bars even with the cursor on OFF.
  scan(display, GROOVEPUTER_LEFT);
  scan(display, GROOVEPUTER_TAB);
  assert(grid.scopedBar() == 2);
  checkRoll(0x400);
  scan(display, GROOVEPUTER_TAB);
  scan(display, GROOVEPUTER_RIGHT);
  press(display, 'o');
  assert(draft.onBars == 15);
  for (int i = 0; i < 4; ++i) scan(display, GROOVEPUTER_LEFT);
  scan(display, GROOVEPUTER_UP);
  press(display, '\n');
  assert(grid.take_confirm_exit_ && grid.take_kept_mask_ == 0xfff);
  scan(display, GROOVEPUTER_ESCAPE);
  checkRoll(0); // ALL kept, no publication.
  ctrl(display, 'z');
  assert(!draft.active && engine.draftFirstSlot() < 0);
  assert(!memcmp(before.songs, scene.songs, sizeof before.songs));
  for (int bar = 0; bar < 4; ++bar)
    assert(GroovePuterMaterial::slotContentToken(before, first + bar) ==
           GroovePuterMaterial::slotContentToken(scene, first + bar));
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
  auto digest = [](const auto& value, uint64_t h = 1469598103934665603ULL) {
    const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
    for (size_t i = 0; i < sizeof(value); ++i) h = (h ^ bytes[i]) * 1099511628211ULL;
    return h;
  };
  // STEPS edits the project key only. Restore it before the first draw.
  const auto originalBass = digest(scene.synthABanks);
  const int originalRoot = scene.generatorParams.scaleRoot;
  for (int i = 0; i < 4; ++i) scan(display, GROOVEPUTER_DOWN);
  scan(display, GROOVEPUTER_RIGHT);
  assert(scene.generatorParams.scaleRoot == (originalRoot + 1) % 12);
  assert(originalBass == digest(scene.synthABanks));
  scan(display, GROOVEPUTER_LEFT);
  for (int i = 0; i < 4; ++i) scan(display, GROOVEPUTER_UP);
  {
    using namespace GroovePuterRhythm;
    using namespace QuantizedGenerationDetail;
    assert(GroovePuterState::generationTarget() == GroovePuterState::GenerationTarget::Steps);
    assert(scene.generatorParams.scaleRoot == originalRoot);
    const auto target = captureTarget(engine.sceneManager());
    const auto mode = GenreCatalog::grooveboxModeForRecipe(0, GenerativeMode::Techno);
    PendingGeneration firstDraw{};
    // Prepare the first Techno draw without consuming a G or publishing it.
    assert(preparePlayingCandidate(engine, scene.genre, mode, false, engine.bpm(), target,
                                   RealizationLevel::P3Transformation, 0, false, firstDraw));
    auto expected = scene;
    expected.drumBanks[target.drumBank].patterns[target.drumSlot] = firstDraw.drums;
    expected.synthABanks[target.synthBank[0]].patterns[target.synthSlot[0]] = firstDraw.synth[0];
    expected.synthBBanks[target.synthBank[1]].patterns[target.synthSlot[1]] = firstDraw.synth[1];

    // The GENRE key must commit exactly once to the expected slots only.
    const auto serial = quantizedGenerationCommitSerial();
    press(display, 'g');
    assert(quantizedGenerationCommitSerial() == serial + 1);
    assert(!memcmp(scene.drumBanks, expected.drumBanks, sizeof expected.drumBanks));
    assert(!memcmp(scene.synthABanks, expected.synthABanks, sizeof expected.synthABanks));
    assert(!memcmp(scene.synthBBanks, expected.synthBBanks, sizeof expected.synthBBanks));

    // Musical snapshot, independent of the key routing. The Techno lead
    // holds its opening stab and repeats that pitch half a bar later.
    assert(digest(expected.drumBanks) == 6472282039330289497ULL);
    assert(digest(expected.synthABanks) == 4046888539404498226ULL);
    assert(digest(expected.synthBBanks) == 14457272575977060384ULL);
  }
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
    press(display, GroovePuterUi::projectMuteKey(2));
    assert(engine.isKickMuted() != kick);
  };
  const bool initialA = engine.is303Muted(), initialKick = engine.isKickMuted();
  checkMutes();
  assert(engine.draftFirstSlot() >= 0);
  auto hasText = [&](const char* fragment) {
    for (const auto& label : gfx.text)
      if (label.find(fragment) != std::string::npos) return true;
    return false;
  };
  auto frame = [&](const char* fragment) {
    gfx.text.clear();
    gfx.loopRows[0] = gfx.loopRows[1] = 0;
    gfx.joinRows[0].clear();
    gfx.joinRows[1].clear();
    gfx.joinFooter.clear();
    gfx.traceLeft = gfx.traceRight = -1;
    gfx.head = gfx.playX[0] = gfx.playX[1] = gfx.playX[2] = -1;
    display.update();
    return hasText(fragment);
  };
  press(display,'x');
  assert(engine.draftFirstSlot() >= 0 && frame("KEEP 0/12"));
#if GROOVEPUTER_ENABLE_WAVEFORM
  // TECHNO and the widest KEEP counter leave room for all 128 points.
  assert(gfx.traceLeft == 44 && gfx.traceRight == 171);
#endif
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
  assert(frame("2 P1 C") && gfx.playingBar(2, engine.currentStep()));
  int16_t audio[512]{};
  for (int n = 0; n < 512 && engine.draftBar() == 1; ++n)
    engine.generateAudioBuffer(audio, 512);
  assert(frame("03") && gfx.playingBar(3, engine.currentStep()));
  press(display,'g');
  assert(engine.isPlaying() && engine.draftBar() == 1);
  press(display,' ');
  press(display,'o');
  assert(frame("KEEP 0/12"));
  press(display,0x1b);
  assert(frame("PLACE IN SONG") && frame("4 ROWS   1 BAR/ROW") && frame("OPEN = EMPTY"));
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
  assert(frame("PLACE IN SONG") && frame("3 ROWS   1 BAR/ROW") && frame("OPEN = EMPTY"));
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
  assert(frame("GENRE 1/3") && hasText("TAKE 4B DRAFT") && hasText("TAB GEN"));
  press(display, 'g');
  assert(frame("G ROLL"));
  const int takeStart = engine.draftFirstSlot();
  assert(takeStart >= 0);
  const auto keptDrumsOnly = GroovePuterMaterial::slotContentToken(
      scene.drumBanks[takeStart/n].patterns[takeStart%n], SynthPattern{}, SynthPattern{});
  press(display, '\n'); // Keep only the drums in bar 1.
  scan(display, GROOVEPUTER_RIGHT);
  scan(display, GROOVEPUTER_RIGHT);
  press(display, 'o');
  scan(display, GROOVEPUTER_RIGHT);
  press(display, 'o');
  scan(display, GROOVEPUTER_ESCAPE);
  assert(frame("PLACE IN SONG") && frame("2 ROWS   1 BAR/ROW") && frame("OPEN = EMPTY"));
  press(display, '\n');
  assert(frame("OVERWRITE ROWS 3-4? ENT YES  ESC NO"));
  scan(display, GROOVEPUTER_ESCAPE);
  assert(frame("PLACE TAKE  2 BARS  003-004"));
  assert(!memcmp(&beforeOverwrite, &scene.songs[0], sizeof(Song)));
  press(display, '\n');
  assert(frame("OVERWRITE ROWS 3-4?"));
  press(display, '\n');
  assert(engine.draftFirstSlot() < 0);
  assert(GroovePuterMaterial::slotContentToken(scene, takeStart) == keptDrumsOnly);
  assert(GroovePuterMaterial::slotContentToken(scene, takeStart + 1) ==
         GroovePuterMaterial::slotContentToken(DrumPatternSet{}, SynthPattern{}, SynthPattern{}));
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

  // JAM entry is a shortcut into the same TAKE grid. Unlike TAKE, it
  // places enabled material even when KEEP was never pressed.
  press(display, 'j');
  assert(frame("SAVE SYNTH EDITS FIRST") && engine.draftFirstSlot() < 0);
  for (int v : {0,1}) engine.discardCurrentMaterial(v);
  scene.songs[0] = Song{};
  scene.songs[0].length = 7;
  scene.songs[0].positions[0].patterns[2] = 0;
  scene.feel.patternBars = 2;
  engine.setSongMode(true);
  engine.setSongPosition(0);
  press(display, 'p');
  const auto beforeJam = scene.songs[0];
  const bool kickBefore = engine.isKickMuted();
  press(display, 'j');
  assert(frame("JAM") && engine.draftFirstSlot() >= 0 && engine.isPlaying());
  const int jamStart = engine.draftFirstSlot();
  uint64_t heard[4];
  for (int bar = 0; bar < 4; ++bar)
    heard[bar] = GroovePuterMaterial::slotContentToken(scene, jamStart + bar);
#if GROOVEPUTER_ENABLE_WAVEFORM
  UIEvent wave{};
  wave.event_type = GROOVEPUTER_KEY_DOWN;
  wave.alt = true;
  wave.key = 'w';
  assert(UI::waveformOverlay.enabled && frame("JAM TAKE"));
  assert(display.handleEvent(wave) && !UI::waveformOverlay.enabled);
  assert(frame("DRUM 01"));
  assert(gfx.traceLeft == -1 && gfx.traceRight == -1);
  wave.repeat = true;
  assert(display.handleEvent(wave) && !UI::waveformOverlay.enabled);
  wave.repeat = false;
  assert(display.handleEvent(wave) && UI::waveformOverlay.enabled);
  assert(!frame("DRUM 01") && engine.isPlaying());
#endif
  assert(keyboard.transportPlaying());
  assert(!memcmp(&beforeJam, &scene.songs[0], sizeof(Song)));
  press(display, GroovePuterUi::projectMuteKey(2));
  assert(engine.isKickMuted() != kickBefore);
  press(display, 'j');
  assert(frame("PLACE IN SONG") && frame("4 ROWS   2 BAR/ROW") && frame("ALL ON PARTS") && frame("! ROW IN USE"));
  press(display, ' ');
  assert(!engine.isPlaying());
  press(display, ' ');
  assert(engine.isPlaying());
  press(display, '\n');
  assert(frame("OVERWRITE ROWS 1-4?") && !engine.isPlaying());
  UIEvent heldEnter{};
  heldEnter.event_type = GROOVEPUTER_KEY_DOWN;
  heldEnter.key = '\n';
  heldEnter.repeat = true;
  assert(display.handleEvent(heldEnter));
  assert(!memcmp(&beforeJam, &scene.songs[0], sizeof(Song)));
  press(display, '\n');
  assert(engine.draftFirstSlot() < 0 && engine.isKickMuted() == kickBefore);
  assert(scene.feel.patternBars == 2 && engine.songModeEnabled());
  for (int row = 0; row < 4; ++row) {
    const int slot = jamStart + row;
    assert(GroovePuterMaterial::slotContentToken(scene, slot) == heard[row]);
    const auto ref = songPatternFromPageBankIndex(engine.currentPageIndex(), slot / n, slot % n);
    for (int track = 0; track < 3; ++track)
      assert(scene.songs[0].positions[row].patterns[track] == ref);
  }
  ctrl(display, 'z');
  assert(!memcmp(&beforeJam, &scene.songs[0], sizeof(Song)));

  // Discard from the summary frees the draft without placing it.
  press(display, 'j');
  assert(frame("JAM"));
  press(display, 'j');
  press(display, 'x');
  assert(!engine.isPlaying() && !keyboard.transportPlaying() && engine.draftFirstSlot() < 0);
  assert(!memcmp(&beforeJam, &scene.songs[0], sizeof(Song)));
  display.goToPage(WorkflowPages::kArrange);
  engine.setSongPosition(0);
  press(display, 'p');
  engine.setLoopMode(false);
  press(display, 'k'); // first row cannot have a predecessor
  assert(!engine.isPlaying());
  for (int i = 0; i < 5; ++i) scan(display, GROOVEPUTER_DOWN);
  press(display, 'l');
  assert(engine.loopModeEnabled() && engine.loopStartRow() == 4 && engine.loopEndRow() == 6);
  assert(engine.currentSongPosition() == 4);
  assert(frame("LOOP A") && hasText("05-07") && hasText("6 BARS"));
  assert(gfx.loopRows[0] == 3 && gfx.loopRows[1] == 0);
  // The range follows playback even when the editable pane stays on A.
  const int oldLengthB = scene.songs[1].length;
  scene.songs[1].length = 7;
  engine.setSongPlaybackSlot(1);
  assert(engine.activeSongSlot() == 0 && frame("LOOP B"));
  assert(gfx.loopRows[0] == 0 && gfx.loopRows[1] == 3);
  engine.setSongPlaybackSlot(0);
  scene.songs[1].length = oldLengthB;
  const auto revision = GroovePuterState::sceneRevisionSnapshot();
  press(display, 'k');
  assert(frame("JOIN 5>6") && engine.isPlaying() && keyboard.transportPlaying());
  assert(gfx.joinRows[0] == "ROW 05" && gfx.joinRows[1] == "ROW 06");
  assert(gfx.joinFooter.find("JOIN 5>6") != std::string::npos);
  assert(!hasText("LOOP A") && !gfx.loopRows[0] && !gfx.loopRows[1]);
  assert(engine.loopStartRow() == 4 && engine.loopEndRow() == 5);
  press(display, 'd');
  press(display, ' ');
  assert(!keyboard.transportPlaying() && !engine.isPlaying());
  assert(engine.currentSongPosition() == 4 && engine.loopStartRow() == 4 && engine.loopEndRow() == 6);
  assert(frame("LOOP A") && hasText("05-07") && hasText("6 BARS"));
  assert(gfx.joinRows[0].empty() && gfx.joinRows[1].empty() && gfx.joinFooter.empty());
  assert(GroovePuterState::sceneRevisionSnapshot().currentRevision == revision.currentRevision);
  assert(!memcmp(&beforeJam, &scene.songs[0], sizeof(Song)));
  ctrl(display, 0, GROOVEPUTER_UP);
  ctrl(display, 0, GROOVEPUTER_UP);
  assert(engine.loopStartRow() == 4 && engine.loopEndRow() == 6);
  press(display, 'l');
  scan(display, GROOVEPUTER_ESCAPE);
  assert(engine.loopModeEnabled() && engine.loopStartRow() == 3 && engine.loopEndRow() == 5);
  engine.setSongReverse(true);
  press(display, 'k');
  assert(frame("JOIN 5>4") && engine.songPlayheadPosition() == 4);
  assert(gfx.joinRows[0] == "ROW 05" && gfx.joinRows[1] == "ROW 04");
  assert(gfx.joinFooter.find("JOIN 5>4") != std::string::npos);
  engine.stop(); // external STOP before the next display frame
  display.update();
  assert(!keyboard.transportPlaying() && engine.loopStartRow() == 3 && engine.loopEndRow() == 5);
  assert(frame("LOOP A") && gfx.joinRows[0].empty() && gfx.joinRows[1].empty());
  press(display, 'k');
  display.goToPage(WorkflowPages::kGenre);
  assert(!engine.isPlaying() && !keyboard.transportPlaying());
  assert(engine.loopStartRow() == 3 && engine.loopEndRow() == 5);
  // FORM counts Song rows separately from the duration heard in transport.
  engine.setLoopMode(false);
  engine.setSongReverse(false);
  scene.songs[0] = Song{};
  scene.songs[0].length = 4;
  scene.feel.patternBars = 2;
  engine.setSongPosition(0);
  display.goToPage(WorkflowPages::kArrange);
  press(display, 'p');
  press(display, 'f');
  press(display, '3');  // WAVE has four sections of four rows each.
  assert(frame("GENRE > TAKE") && !hasText("G INSERT"));
  for (int i = 0; i < 4; ++i) scene.songs[0].positions[i].patterns[2] = i;
  const auto beforeForm = scene.songs[0];
  assert(frame("SRC 01-04   +32 BARS") && hasText("4 ROWS  8 BARS"));
  assert(hasText("G INSERT 16 ROWS AT 05"));
  press(display, '\n');
  assert(frame("SRC 01-04   +40 BARS") && hasText("8 ROWS  16 BARS"));
  assert(hasText("G INSERT 20 ROWS AT 05"));
  assert(!memcmp(&beforeForm, &scene.songs[0], sizeof(Song)));
  scene.songs[0].length = Song::kMaxPositions;
  assert(frame("SONG FULL") && !hasText("G INSERT"));
  scene.songs[0] = beforeForm;
  press(display, 'g');
  assert(scene.songs[0].length == 24);
  ctrl(display, 'z');
  assert(!memcmp(&beforeForm, &scene.songs[0], sizeof(Song)));
  std::puts("JAM / section loop / transition preview / FORM: PASS");
  checkHouseLeadKeep();
  return 0;
}
