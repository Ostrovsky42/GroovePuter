// SONG page Opt on a cell: refuses an empty or Pattern cell with the Song
// unchanged; on a Melody cell it flips only that cell's bit and toasts.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#define private public
#include "src/dsp/miniacid_engine.h"
#include "src/ui/pages/song_page.h"
#undef private
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/state/undo_receipts.h"
#include "src/ui/ui_common.h"
#include "song_cell_source_common.h"

SerialMock Serial;
SDMock SD;

namespace {
class RecordingGfx : public IGfx {
 public:
  std::vector<std::string> texts;
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int, int, const char* text) override { if (text) texts.push_back(text); }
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
  int textWidth(const char* t) const override { return t ? (int)std::strlen(t) * 6 : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

std::string toastAfterOpt(SongPage& page) {
  UIEvent e;
  e.event_type = GROOVEPUTER_APPLICATION_EVENT;
  e.app_event_type = GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE;
  UI::showToast("", 0);  // clear
  assert(page.handleEvent(e));
  RecordingGfx gfx;
  UI::drawToast(gfx);
  return gfx.texts.empty() ? std::string() : gfx.texts.back();
}
}  // namespace

int main() {
  using namespace cellsrc;
  const std::string proj = "cell_src_opt";
  setupProject("gp_test_cell_src_opt", proj);
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");
  constexpr int kX = 0, kY = 1;

  MiniAcid engine{44100.0f, &storage};
  engine.init();
  engine.setSongMode(false);
  writePattern(engine, kX, 40);
  bindPattern(engine, kX);
  acceptMelody(engine, kY, makeMelody(60));
  engine.set303PatternIndex(0, kX);
  engine.releaseSavedWorkingMelody_(0);
  assert(engine.rebuildPatternRuntimeEventBank());
  // rows: 0 = Pattern X, 1 = empty, 2 = empty, 3 = empty, 4 = Melody Y, 5 = Melody Y
  engine.sceneManager().currentScene().songs[engine.sceneManager().activeSongSlot()] = Song{};
  engine.setSongPattern(0, SongTrack::SynthA, kX);
  engine.setSongPattern(4, SongTrack::SynthA, kY);
  engine.setSongPattern(5, SongTrack::SynthA, kY);
  engine.setSongLength(6);

  RecordingGfx gfx;
  SongPage page(gfx, engine, AudioGuard{});
  page.onEnter(0);
  bool valid = false;
  page.cursor_track_ = 0;
  assert(page.trackForColumn(page.cursor_track_, valid) == SongTrack::SynthA && valid);

  auto song = [&]() -> const Song& {
    return engine.sceneManager().currentScene().songs[engine.sceneManager().activeSongSlot()];
  };
  const Song before = song();

  page.cursor_row_ = 1;  // empty cell
  assert(toastAfterOpt(page) == "A: EMPTY CELL");
  assert(GroovePuterUndo::sameSong(before, song()));

  page.cursor_row_ = 0;  // Pattern cell
  assert(toastAfterOpt(page) == "A A1: NO MELODY (ALT+N ON STEPS)");
  assert(GroovePuterUndo::sameSong(before, song()));

  page.cursor_row_ = 4;  // Melody cell -> STEPS
  assert(toastAfterOpt(page) == "ROW 05 A: STEPS");
  assert(song().stepsOverrideAt(0, 4));
  for (int r = 0; r < Song::kMaxPositions; ++r) {
    assert(song().stepsOverrideAt(1, r) == false);
    if (r != 4) assert(song().stepsOverrideAt(0, r) == false);
  }
  assert(engine.songCellMaterialKind(0, kY, 4) == MiniAcid::SongCellMaterialKind::Pattern);
  assert(engine.songCellMaterialKind(0, kY, 5) == MiniAcid::SongCellMaterialKind::Melody);

  assert(toastAfterOpt(page) == "ROW 05 A: MELODY");  // flips back
  assert(GroovePuterUndo::sameSong(before, song()));

  assert(toastAfterOpt(page) == "ROW 05 A: STEPS");
  // Undo restores the Song.
  assert(page.undoPreparedSongState());
  assert(GroovePuterUndo::sameSong(before, song()));

  const auto press = [&](char key, bool ctrl = false, bool repeat = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = key;
    e.ctrl = ctrl;
    e.repeat = repeat;
    assert(page.handleEvent(e));
  };
  const auto app = [&](auto action) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_APPLICATION_EVENT;
    e.app_event_type = action;
    assert(page.handleEvent(e));
  };
  auto& scene = engine.sceneManager().currentScene();
  auto& arrangement = scene.songs[0];
  // Both clipboard paths must preserve a deliberate STEPS choice, even
  // when the target already points to the same Melody.
  arrangement.setStepsOverride(0, 4, true);
  app(GROOVEPUTER_APP_EVENT_COPY);
  page.cursor_row_ = 5;
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(song().stepsOverrideAt(0, 5));
  app(GROOVEPUTER_APP_EVENT_CUT);
  assert(song().positions[5].patterns[0] == -1 && !song().stepsOverrideAt(0, 5));
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(song().stepsOverrideAt(0, 5));
  page.cursor_row_ = 4;
  engine.setLoopRange(2, 5);
  engine.setLoopMode(true);
  press('d');
  assert(page.cursorRow() == 5 && song().length == 7 && engine.loopEndRow() == 6);
  assert(song().positions[5].patterns[0] == kY && song().stepsOverrideAt(0, 5));
  assert(song().stepsOverrideAt(0, 6));
  press('d', false, true);
  assert(song().length == 7);
  assert(page.undoPreparedSongState());
  assert(song().length == 6 && page.cursorRow() == 4 && engine.loopEndRow() == 5);
  assert(page.undoPreparedSongState());
  assert(song().length == 7 && page.cursorRow() == 5 && engine.loopEndRow() == 6);

  // The independent copy gets its own GPML payload, underlying steps and ID.
  press(0x04, true);
  assert(song().length == 8 && page.cursorRow() == 6);
  const int m = song().positions[6].patterns[0];
  assert(m != kY && m >= 0 && m < 16 && song().stepsOverrideAt(0, 6));
  assert(scene.materialSlots[0][m].kind == GroovePuterMaterial::MaterialKind::Melody);
  assert(scene.materialSlots[0][m].id != scene.materialSlots[0][kY].id);
  Buffer payload{};
  assert(MelodyPromotion::loadMaterial(MelodyPromotion::defaultFileSystem(),
      PatternPagingService::currentProjectName(), {0, static_cast<uint8_t>(m)}, payload));
  assert(MelodyPromotion::sameMelody(payload, makeMelody(60)));
  assert(engine.saveSceneToStorage());
  assert(page.undoPreparedSongState());
  assert(scene.materialSlots[0][m].isFree() && song().length == 7);
  assert(page.undoPreparedSongState());
  assert(song().positions[6].patterns[0] == m && song().length == 8);
  assert(page.undoPreparedSongState());
  press('d', true);
  assert(song().positions[6].patterns[0] == m); // same slot, no file overwrite
  assert(engine.loadSceneByName("default"));
  assert(song().positions[6].patterns[0] == m && song().stepsOverrideAt(0, 6));
  assert(scene.materialSlots[0][m].kind == GroovePuterMaterial::MaterialKind::Melody);

  // A real three-track row. Keep detailed drum/synth settings, never alias
  // either the source slot or a silent slot referenced from the other song.
  using namespace SongPatternMaterializer;
  auto& a = scene.songs[0];
  a = Song{};
  a.positions[0] = SongPosition{{0,0,0,-1}};
  a.positions[1] = SongPosition{{0,0,0,-1}};
  a.length = 2;
  scene.songs[1] = Song{};
  scene.songs[1].positions[0].patterns[2] = 1;
  auto& bass = scene.synthABanks[0].patterns[0].steps[0];
  bass.note = 49; bass.velocity = 72; bass.timing = -3; bass.slide = 1; bass.accent = 1;
  bass.fx = 1; bass.fxParam = 6; bass.probability = 81;
  scene.synthBBanks[0].patterns[0].steps[0].note = 72;
  auto& drums = scene.drumBanks[0].patterns[0];
  drums.groove.swing = 0.48f;
  drums.groove.humanize = 0.34f;
  drums.lanes[3].targetParam = DRUM_AUTOMATION_REVERB_MIX;
  drums.lanes[3].nodeCount = 1;
  drums.lanes[3].nodes[0].value = 0.66f;
  auto& hit = drums.voices[7].steps[15];
  hit.hit = 1; hit.accent = 1; hit.timing = -7; hit.velocity = 55;
  hit.fx = DRUM_FX_ROLL; hit.fxParam = 3; hit.probability = 84;
  page.cursor_row_ = 0;
  page.cursor_track_ = 0;
  engine.setLoopRange(0, 1);
  press('d', true);
  assert(a.length == 3 && page.cursorRow() == 1);
  const auto variation = a.positions[1];
  const int sa = variation.patterns[0], sb = variation.patterns[1], dr = variation.patterns[2];
  assert(sa > 0 && sb > 0 && dr > 1);
  const auto& altBass = synthPatternAtLocalSlot(scene, SongTrack::SynthA, sa).steps[0];
  assert(altBass.note == 49 && altBass.timing == -3 && altBass.velocity == 72);
  assert(altBass.slide && altBass.accent && altBass.fx == 1 && altBass.fxParam == 6 &&
         altBass.probability == 81);
  assert(synthPatternAtLocalSlot(scene, SongTrack::SynthB, sb).steps[0].note == 72);
  auto& fill = drumPatternAtLocalSlot(scene, dr);
  assert(fill.groove.swing == 0.48f && fill.groove.humanize == 0.34f);
  assert(fill.lanes[3].nodeCount == 1 && fill.lanes[3].nodes[0].value == 0.66f);
  const auto& roll = fill.voices[7].steps[15];
  assert(roll.hit && roll.accent && roll.timing == -7 && roll.velocity == 55 &&
         roll.fx == DRUM_FX_ROLL && roll.fxParam == 3 && roll.probability == 84);
  assert(page.undoPreparedSongState());
  assert(a.length == 2 && page.cursorRow() == 0);
  assert(slotContentIsEmpty(scene, SongTrack::SynthA, sa));
  assert(slotContentIsEmpty(scene, SongTrack::SynthB, sb));
  assert(slotContentIsEmpty(scene, SongTrack::Drums, dr));
  assert(page.undoPreparedSongState());
  assert(a.length == 3 && fill.groove.swing == 0.48f && roll.hit && altBass.velocity == 72);
  assert(page.undoPreparedSongState());

  page.cursor_track_ = 2;
  press(0x15, true);
  const int isolated = a.positions[0].patterns[2];
  assert(isolated > 1 && a.length == 2 && a.positions[1].patterns[2] == 0);
  assert(a.positions[0].patterns[0] == 0 && a.positions[0].patterns[1] == 0);
  drumPatternAtLocalSlot(scene, isolated).voices[7].steps[15].hit = false;
  assert(hit.hit);

  const Song stopped = a;
  engine.start();
  press('d', true);
  engine.stop();
  assert(GroovePuterUndo::sameSong(stopped, a));

  // A refused operation never consumes the two available synth slots.
  for (int i = 0; i < 16; ++i) drumPatternAtLocalSlot(scene, i).voices[0].steps[1].hit = true;
  const Song intact = a;
  press('d', true);
  assert(GroovePuterUndo::sameSong(intact, a));
  assert(slotContentIsEmpty(scene, SongTrack::SynthA, sa));
  assert(slotContentIsEmpty(scene, SongTrack::SynthB, sb));
  a.length = Song::kMaxPositions;
  const Song full = a;
  press('d');
  assert(GroovePuterUndo::sameSong(full, a));
  // Undo and redo move the loop with its rows. A loop set after the copy must
  // not jump back to the range that was active when D was pressed.
  a = Song{};
  a.length = 13;
  for (int r = 0; r < a.length; ++r) a.positions[r].patterns[0] = 0;
  engine.setLoopRange(0, 3);
  engine.setLoopMode(true);
  page.cursor_row_ = 0;
  press('d');
  assert(a.length == 14 && engine.loopStartRow() == 0 && engine.loopEndRow() == 4);
  page.cursor_row_ = 8;
  press('l');
  assert(engine.loopStartRow() == 8 && engine.loopEndRow() == 11);
  assert(page.undoPreparedSongState());
  assert(a.length == 13 && engine.loopStartRow() == 7 && engine.loopEndRow() == 10);
  assert(page.undoPreparedSongState());
  assert(a.length == 14 && engine.loopStartRow() == 8 && engine.loopEndRow() == 11);
  // A loop entirely before the copied row does not move.
  page.cursor_row_ = 9;
  press('d');
  page.cursor_row_ = 0;
  press('l');
  assert(page.undoPreparedSongState());
  assert(a.length == 14 && engine.loopStartRow() == 0 && engine.loopEndRow() == 3);
  assert(page.undoPreparedSongState());
  assert(a.length == 15 && engine.loopStartRow() == 0 && engine.loopEndRow() == 3);
  std::puts("SONG linked, independent, cell, override, loop, Undo, redo, SD, no slots: PASS");
  std::puts("test_song_cell_source_opt PASS");
  return 0;
}
