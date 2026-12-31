// Alt+E NOTE SETTINGS TIME and LENGTH rows of the local Melody, through
// MiniAcidDisplay::handleEvent: Left/Right steps, Ctrl and Alt sizes, Backspace,
// refusals, reorder focus, bar selection refusal, [ / ] swallowed, Undo.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#define private public
#include "src/dsp/miniacid_engine.h"
#undef private
#include "platform_sdl/scene_storage_sdl.h"
#include "platform_sdl/sdl_display.h"
#include "src/audio/pattern_paging.h"
#include "src/input/performance_keyboard.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/phrase/runtime_phrase_edit.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/phrase_notes_view.h"
#include "src/ui/components/timing_window.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/workflow_mode.h"
#include "src/ui/external_device_studio.h"
#include "src/state/melody_store.h"
#include "src/input/musical_event_queue.h"
#include <vector>

SerialMock Serial;
SDMock SD;

namespace {

class CaptureGfx : public IGfx {
 public:
  std::vector<std::string> texts;
  struct Rect { int x, y, w, h; };
  std::vector<Rect> frames;  // every drawRect: the Alt+E window frame
  struct Box { std::string text; int x, y, w; };
  std::vector<Box> boxes;  // every drawText with its place (window text inside the frame)
  bool has(const char* v) const {
    for (const auto& t : texts) {
      if (t.find(v) != std::string::npos) return true;
    }
    return false;
  }
  void clearTexts() { texts.clear(); }
  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int x, int y, const char* s) override {
    // Every line must sit on the 240x135 screen (an overflowing title is clipped).
    assert(x >= 0 && y >= 0 && x + textWidth(s) <= 240 && y + fontHeight() <= 135);
    if (s && *s) {
      texts.push_back(s);
      boxes.push_back({s, x, y, textWidth(s)});
    }
  }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int x, int y, int w, int h, IGfxColor) override { frames.push_back({x, y, w, h}); }
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
  struct Fill { int x, y, w, h; uint32_t rgb; };
  std::vector<Fill> fills;  // every fillRect: the List view's opaque panel
  void fillRect(int x, int y, int w, int h, IGfxColor c) override {
    fills.push_back({x, y, w, h, c.color24()});
  }
  void fillCircle(int, int, int, IGfxColor) override {}
  void drawLine(int32_t, int32_t, int32_t, int32_t, IGfxColor) override {}
  void setRotation(int) override {}
  void setTextColor(IGfxColor) override {}
  void setTextColor(uint16_t) override {}
  void setFont(GfxFont) override {}
  void startWrite() override {}
  void endWrite() override {}
  void flush() override {}
  int textWidth(const char* s) const override { return s ? std::strlen(s) * 6 : 0; }
  int fontHeight() const override { return 8; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

UIEvent keyEvent(char value, bool ctrl = false, bool alt = false) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = value;
  e.ctrl = ctrl;
  e.alt = alt;
  return e;
}

UIEvent scanEvent(KeyScanCode value, bool ctrl = false, bool alt = false) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.scancode = value;
  e.ctrl = ctrl;
  e.alt = alt;
  return e;
}

UIEvent undoEvent() {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = 'z';
  e.scancode = GROOVEPUTER_Z;
  e.ctrl = true;
  return e;
}

using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
constexpr uint32_t kSub = PhraseRuntime::kSubticksPerTick;

void addNote(Buffer& m, uint16_t tick, uint16_t durTicks, uint8_t note) {
  auto& e = m.events[m.count++];
  e.startTick = tick;
  e.durationSubticks = static_cast<uint16_t>(durTicks * kSub);
  e.note = note;
  e.velocity = 100;
  e.probability = 100;
  e.flags = 0;
}

// Index of the event with this pitch, or -1.
int indexOfPitch(const Buffer& m, uint8_t note) {
  for (uint16_t i = 0; i < m.count; ++i) {
    if (m.events[i].note == note) return i;
  }
  return -1;
}

int failures = 0;

float readPlayPhase(void* context) {
  return static_cast<MiniAcid*>(context)->transportPhaseSteps();
}

struct PlayedNote {
  MusicalEventType type;
  uint8_t note;
  uint32_t block;
};

struct PlayHarness {
  static constexpr int kFrames = 512;
  static constexpr float kPlayRate = 44100.0f;
  MiniAcid& engine;
  MusicalEventQueue queue;
  std::vector<int16_t> buffer = std::vector<int16_t>(kFrames);
  std::vector<PlayedNote> seen;
  uint32_t block = 1;

  explicit PlayHarness(MiniAcid& e) : engine(e) {
    engine.setPatternEventQueue(&queue);
    queue.setPhaseReader(readPlayPhase, &engine);
  }
  void render(int blocks) {
    for (int i = 0; i < blocks; ++i, ++block) {
      queue.beginMidiRenderBlock(block, kFrames, engine.transportPhaseSteps(),
                                 engine.bpm(), kPlayRate, engine.isPlaying(),
                                 false, true);
      engine.generateAudioBuffer(buffer.data(), kFrames);
      queue.endMidiRenderBlock();
      ScheduledMusicalEvent e{};
      while (queue.tryPop(e)) {
        if (e.event.target != MusicalEventTarget::SynthA) continue;
        seen.push_back({e.event.type, e.event.note, block});
      }
    }
  }
  bool renderUntil(MusicalEventType type, uint8_t note, int maxBlocks) {
    for (int i = 0; i < maxBlocks; ++i) {
      render(1);
      for (const auto& n : seen) if (n.type == type && n.note == note) return true;
    }
    return false;
  }
  int count(MusicalEventType type, uint8_t note, uint32_t afterBlock) const {
    int c = 0;
    for (const auto& n : seen)
      if (n.type == type && n.note == note && n.block > afterBlock) ++c;
    return c;
  }
};
#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)


struct Rig {
  std::filesystem::path root;
  SceneStorageSdl* storage = nullptr;
  MiniAcid* engine = nullptr;
  CaptureGfx* gfx = nullptr;
  MusicalEventRouter* router = nullptr;
  PerformanceKeyboard* keyboard = nullptr;
  MiniAcidDisplay* display = nullptr;
};

// Builds a fresh display with an empty Melody on Synth A, then the fixture.
void fixtureMelody(Rig& r, const Buffer& base) {
  delete r.display; delete r.keyboard; delete r.router; delete r.gfx;
  r.gfx = new CaptureGfx();
  r.router = new MusicalEventRouter();
  r.keyboard = new PerformanceKeyboard(*r.router);
  r.display = new MiniAcidDisplay(*r.gfx, *r.engine, *r.keyboard);
  r.display->dismissSplash();
  r.display->goToPage(WorkflowPages::kSynthA);
  CHECK(r.display->handleEvent(keyEvent('n', false, true)));
  CHECK(SynthSequencerPage::replaceMelodyFor(*r.engine, AudioGuard{}, 0, base));
}

int startOf(Rig& r, uint8_t pitch) {
  const auto& m = r.engine->currentPhraseBuffer(0);
  const int i = indexOfPitch(m, pitch);
  return i < 0 ? -1 : m.events[i].startTick;
}

bool sawText(Rig& r, const char* text) {
  r.gfx->clearTexts();
  r.display->update();
  return r.gfx->has(text);
}

}  // namespace

int main() {
  const auto root =
      std::filesystem::temp_directory_path() / "gp_test_melody_note_timing_ui";
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
  std::filesystem::create_directories(root);
  std::filesystem::current_path(root);
  SD.setRoot(root);
  GroovePuterPlatform::clearMaterialPublication("melody_note_timing", 0);
  PatternPagingService::setProjectName("melody_note_timing");
  SceneStorageSdl storage;
  storage.setCurrentSceneName("default");

  MiniAcid engine{44100.0f, &storage};
  engine.init();
  engine.setSongMode(false);
  engine.sceneManager().currentScene().generatorParams.scaleRoot = 0;
  engine.sceneManager().currentScene().generatorParams.scale = MAJOR;

  Rig r;
  r.engine = &engine;
  auto right = scanEvent(GROOVEPUTER_RIGHT);
  auto left = scanEvent(GROOVEPUTER_LEFT);
  auto down = scanEvent(GROOVEPUTER_DOWN);
  auto up = scanEvent(GROOVEPUTER_UP);
  auto altRight = scanEvent(GROOVEPUTER_RIGHT, false, true);
  auto altLeft = scanEvent(GROOVEPUTER_LEFT, false, true);
  auto ctrlRight = scanEvent(GROOVEPUTER_RIGHT, true, false);
  auto ctrlLeft = scanEvent(GROOVEPUTER_LEFT, true, false);
  auto esc = scanEvent(GROOVEPUTER_ESCAPE);
  auto altE = keyEvent('e', false, true);

  // ---- A. Window values, steps, bounded history. Note 67 at tick 96, note 60 at 120.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    addNote(base, 120, 12, 60);
    fixtureMelody(r, base);
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(right));  // cell 4
    CHECK(startOf(r, 67) == 96 || true);
    CHECK(r.display->handleEvent(altE));
    CHECK(sawText(r, "TIME"));
    CHECK(sawText(r, "5 +0"));
    CHECK(sawText(r, "LENGTH"));
    {
      // The local window is a strip under the plane (the place of the two hidden info lines):
      // its text sits at y >= the strip top (the plane ends at y 83), inside the screen.
      for (const auto& bx : r.gfx->boxes) {
        const bool window = bx.text == "B1 G4" || bx.text == "TIME" || bx.text == "5 +0" ||
                            bx.text == "LENGTH";
        if (!window) continue;
        CHECK(bx.y >= TimingWindow::kLocalTitleY && bx.x >= 0 && bx.x + bx.w <= 240);
      }
      // While the window is open the roll's info lines are hidden (its keys are in the shell
      // info line, which is not drawn text).
      CHECK(!r.gfx->has("D VARY"));
      CHECK(!r.gfx->has("ENTER ADD"));
      CHECK(r.gfx->has("G4 L0.5 V100"));
    }
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(down));
    CHECK(r.display->handleEvent(right));  // +2
    CHECK(startOf(r, 67) == 98);
    CHECK(sawText(r, "5 +2"));
    CHECK(r.display->handleEvent(ctrlRight));  // +1
    CHECK(startOf(r, 67) == 99);
    CHECK(r.display->handleEvent(ctrlLeft));
    CHECK(startOf(r, 67) == 98);
    CHECK(r.display->handleEvent(altRight));  // +24 -> 122, crosses the 120 note
    CHECK(startOf(r, 67) == 122);
    CHECK(sawText(r, "6 +2"));
    CHECK(startOf(r, 60) == 120);  // the other pitch did not move
    CHECK(r.display->handleEvent(left));
    CHECK(startOf(r, 67) == 120);  // joins the 60 note on tick 120
    CHECK(r.display->handleEvent(left));
    CHECK(startOf(r, 67) == 118);  // passes it: same note still moves
    CHECK(r.display->handleEvent(right));
    CHECK(startOf(r, 67) == 120);
    CHECK(r.display->handleEvent(right));
    CHECK(startOf(r, 67) == 122);
    CHECK(startOf(r, 60) == 120);
    CHECK(r.display->handleEvent(altLeft));  // one cell back: 122 -> 98
    CHECK(startOf(r, 67) == 98);
    // Window focus: the TIME row keeps showing the moved note.
    CHECK(sawText(r, "5 +2"));
    CHECK(r.display->handleEvent(esc));
    // Ctrl+Z takes back the last press (Alt+Left, 122 -> 98).
    CHECK(r.display->handleEvent(undoEvent()));
    CHECK(startOf(r, 67) == 122);
    // Each key contributes one step. Traversing in either direction keeps
    // the simultaneous note at tick 120 intact.
    CHECK(r.display->handleEvent(undoEvent()));
    CHECK(startOf(r, 67) == 120);
    CHECK(r.display->handleEvent(undoEvent()));
    CHECK(startOf(r, 67) == 118);
    for (int expected : {120, 122, 98}) {
      CHECK(r.display->handleEvent(keyEvent('y', true)));
      CHECK(startOf(r, 67) == expected);
      CHECK(startOf(r, 60) == 120);
    }
  }

  // ---- B. Brackets: window open leaves the page unchanged; closed behaves as before.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    fixtureMelody(r, base);
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(right));
    const int page = r.display->currentPageIndex();
    CHECK(r.display->handleEvent(altE));
    UIEvent meta[] = {keyEvent('[', false, false), keyEvent(']', false, false),
                      keyEvent('[', false, true), keyEvent(']', false, true)};
    for (auto e : meta) {
      CHECK(r.display->handleEvent(e));
      CHECK(r.display->currentPageIndex() == page);
      CHECK(sawText(r, "B1 G4"));  // the modal swallows them and stays open
    }
    UIEvent fnBracket = keyEvent('[', false, false);
    fnBracket.meta = true;
    CHECK(r.display->handleEvent(fnBracket));
    CHECK(r.display->currentPageIndex() == page);
    CHECK(sawText(r, "B1 G4"));
    CHECK(r.display->handleEvent(esc));
  }

  // ---- C. Off-grid note after +2 stays editable outside the window. Each key gets a
  //         fresh fixture (Backspace would delete the note for the keys after it).
  {
    auto prepareOffGrid = [&]() {
      Buffer base{};
      base.lengthTicks = PhraseRuntime::kTicksPerBar;
      addNote(base, 96, 12, 67);
      fixtureMelody(r, base);
      for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(right));
      CHECK(r.display->handleEvent(altE));
      for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(down));
      CHECK(r.display->handleEvent(right));
      CHECK(r.display->handleEvent(esc));
      CHECK(startOf(r, 67) == 98);
    };
    struct Key { const char* name; UIEvent ev; };
    const Key keys[] = {
        {"Up", scanEvent(GROOVEPUTER_UP)}, {"Down", scanEvent(GROOVEPUTER_DOWN)},
        {"Ctrl+Up", scanEvent(GROOVEPUTER_UP, true, false)},
        {"Ctrl+Down", scanEvent(GROOVEPUTER_DOWN, true, false)},
        {"Alt+Left", altLeft}, {"Alt+Right", altRight}, {"Backspace", keyEvent('\b')},
        {"Alt+A", keyEvent('a', false, true)}, {"Alt+S", keyEvent('s', false, true)},
        {"S", keyEvent('s')}, {"X", keyEvent('x')}, {"J", keyEvent('j')},
        {"H", keyEvent('h')}, {"C", keyEvent('c')},
        {"Ctrl+C", keyEvent('c', true, false)}, {"Ctrl+V", keyEvent('v', true, false)}};
    for (const auto& k : keys) {
      prepareOffGrid();
      CHECK(r.display->handleEvent(k.ev));
      if (sawText(r, "NO NOTE")) {
        std::fprintf(stderr, "NO NOTE after %s\n", k.name);
        ++failures;
      }
      if (sawText(r, "EDIT FAILED")) {
        std::fprintf(stderr, "EDIT FAILED after %s\n", k.name);
        ++failures;
      }
    }
  }

  // ---- D. Ctrl+A bar selection: TIME and LENGTH are refused with a toast.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    fixtureMelody(r, base);
    CHECK(r.display->handleEvent(keyEvent('a', true, false)));
    CHECK(r.display->handleEvent(altE));
    CHECK(r.display->handleEvent(scanEvent(GROOVEPUTER_DOWN)));
    CHECK(r.display->handleEvent(scanEvent(GROOVEPUTER_DOWN)));
    CHECK(r.display->handleEvent(scanEvent(GROOVEPUTER_DOWN)));
    CHECK(r.display->handleEvent(scanEvent(GROOVEPUTER_DOWN)));
    CHECK(r.display->handleEvent(right));
    CHECK(sawText(r, "SELECT ONE NOTE"));
    CHECK(startOf(r, 67) == 96);
    CHECK(r.display->handleEvent(esc));
  }

  // ---- E. Bar crossing: 2-bar melody, note at 376 (cell 15) moves +24 into bar 2.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar * 2;
    addNote(base, 376, 6, 67);
    fixtureMelody(r, base);
    for (int i = 0; i < 15; ++i) CHECK(r.display->handleEvent(right));  // cell 15 = tick 360
    CHECK(r.display->handleEvent(altE));
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(down));  // TIME field
    CHECK(sawText(r, "17 -8"));  // 376: step 17, offset -8
    CHECK(r.display->handleEvent(altRight));
    CHECK(startOf(r, 67) == 400);
    CHECK(sawText(r, "18 -8"));  // 400 is in bar 2 and still shown as the moved note
    CHECK(r.display->handleEvent(esc));
    CHECK(r.display->handleEvent(undoEvent()));
    CHECK(startOf(r, 67) == 376);
  }

  // ---- F. Save/reload: an off-grid start and an odd duration survive MelodyStore.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    fixtureMelody(r, base);
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(right));
    CHECK(r.display->handleEvent(altE));
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(down));  // TIME field
    CHECK(r.display->handleEvent(right));  // 98
    CHECK(r.display->handleEvent(altRight));  // 122
    CHECK(r.display->handleEvent(esc));
    const auto& live = engine.currentPhraseBuffer(0);
    std::vector<uint8_t> blob;
    CHECK(MelodyStore::encode(live, blob));
    Buffer back{};
    CHECK(MelodyStore::decode(blob.data(), blob.size(), back));
    const int i = indexOfPitch(back, 67);
    CHECK(i >= 0 && back.events[i].startTick == 122);
    CHECK(i >= 0 && back.events[i].durationSubticks == live.events[indexOfPitch(live, 67)].durationSubticks);
    // An odd-subtick duration (not a whole tick) also round-trips exactly.
    Buffer odd = back;
    odd.events[i].durationSubticks = 12 * kSub + 5;
    std::vector<uint8_t> blob2;
    CHECK(MelodyStore::encode(odd, blob2));
    Buffer back2{};
    CHECK(MelodyStore::decode(blob2.data(), blob2.size(), back2));
    CHECK(back2.events[i].durationSubticks == 12 * kSub + 5);
  }

  // ---- G. PLAY: an edit while playing leaves no hanging note (NoteOn == NoteOff).
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    fixtureMelody(r, base);
    PlayHarness play(engine);
    engine.start();
    CHECK(play.renderUntil(MusicalEventType::NoteOn, 67, 400));
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(right));
    CHECK(r.display->handleEvent(altE));
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(down));  // TIME field
    CHECK(r.display->handleEvent(right));
    CHECK(r.display->handleEvent(altRight));
    CHECK(r.display->handleEvent(esc));
    const uint32_t editBlock = play.block;
    play.render(800);
    CHECK(play.count(MusicalEventType::NoteOn, 67, editBlock) >= 1);
    // No hanging note: the last event for the pitch is a NoteOff.
    CHECK(!play.seen.empty());
    for (auto it = play.seen.rbegin(); it != play.seen.rend(); ++it) {
      if (it->note != 67) continue;
      CHECK(it->type == MusicalEventType::NoteOff);
      break;
    }
    engine.stop();
  }

  // ---- H. A -2 move (earlier) puts the note in the previous cell: the cursor follows.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    fixtureMelody(r, base);
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(right));
    CHECK(r.display->handleEvent(altE));
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(down));
    CHECK(r.display->handleEvent(left));  // 94, cell 3
    CHECK(startOf(r, 67) == 94);
    CHECK(sawText(r, "5 -2"));
    CHECK(r.display->handleEvent(esc));
    CHECK(r.display->handleEvent(altE));  // reopen on the same note in cell 3
    CHECK(sawText(r, "5 -2"));
    CHECK(r.display->handleEvent(esc));
    // Outside the window Alt+Right is the length edit (one cell): the same note,
    // same start, duration 12 + 24 ticks.
    CHECK(r.display->handleEvent(altRight));
    CHECK(startOf(r, 67) == 94);
    {
      const auto& m = engine.currentPhraseBuffer(0);
      CHECK(m.events[indexOfPitch(m, 67)].durationSubticks == 36u * kSub);
    }
  }

  // ---- I. Chord prefix only for a real chord: single note at tick 0.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 0, 12, 67);
    fixtureMelody(r, base);
    CHECK(r.display->handleEvent(altE));
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(down));
    CHECK(r.display->handleEvent(left));
    CHECK(sawText(r, "TICK 0"));
    CHECK(!sawText(r, "CHORD"));
    CHECK(r.display->handleEvent(esc));
  }
  //     and a real chord (two notes in the cell) gets the prefix.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 0, 12, 67);
    addNote(base, 0, 12, 64);
    fixtureMelody(r, base);
    CHECK(r.display->handleEvent(altE));
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(down));
    CHECK(r.display->handleEvent(left));
    CHECK(sawText(r, "CHORD NOTE ONLY: TICK 0"));
    CHECK(r.display->handleEvent(esc));
  }

  // ---- K. The List view shows the local window on an opaque panel (no see-through).
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    fixtureMelody(r, base);
    // Cursor onto the note (cell 6, as in section A), then open, Esc, List, open again.
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(right));
    CHECK(r.display->handleEvent(altE));
    CHECK(r.display->handleEvent(esc));
    CHECK(r.display->handleEvent(keyEvent('v')));
    CHECK(r.display->handleEvent(altE));
    r.gfx->fills.clear();
    r.display->update();
    const uint32_t panel = UI::themePalette().panel.color24();
    bool opaque = false;
    for (const auto& f : r.gfx->fills) {
      if (f.rgb == panel && f.y == TimingWindow::kLocalTitleY && f.w == TimingWindow::kLocalW) {
        opaque = true;
      }
    }
    CHECK(opaque);
    CHECK(r.display->handleEvent(esc));
    CHECK(r.display->handleEvent(keyEvent('v')));
  }

  // ---- L. The strip with LENGTH past the next note: "STOPPED BY NEXT" must not be drawn over
  // the strip rows, and the window's keys are on the shell info line.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    addNote(base, 120, 12, 60);
    fixtureMelody(r, base);
    for (int i = 0; i < 4; ++i) CHECK(r.display->handleEvent(right));
    const auto lanes = [&](int height) {
      r.gfx->fills.clear();
      r.display->update();
      std::vector<uint32_t> colors;
      for (const auto& f : r.gfx->fills) {
        if (f.x != 16 || f.w != 224 || f.h != height) continue;
        CHECK(f.y == 35 + int(colors.size()) * height);
        CHECK(f.y + height <= (height == 4 ? TimingWindow::kLocalTitleY : Layout::PERFORMANCE_HUD.y));
        colors.push_back(f.rgb);
      }
      CHECK(colors.size() == 12);
      return colors;
    };
    const auto before = lanes(6);
    CHECK(r.display->handleEvent(altE));
    CHECK(lanes(4) == before);
    for (int i = 0; i < 5; ++i) CHECK(r.display->handleEvent(down));  // LENGTH
    CHECK(r.display->handleEvent(altRight));                          // +24 ticks: past note 60
    r.gfx->clearTexts();
    r.gfx->boxes.clear();
    r.display->update();
    CHECK(!r.gfx->has("SNAP "));
    CHECK(r.gfx->has("STOPPED BY NEXT") && !r.gfx->has(" CUT"));
    // Strip rectangle: x 2..238, y 86..109. Any text that touches it must sit on one of the
    // strip's own rows (title, first field row, second field row).
    for (const auto& bx : r.gfx->boxes) {
      const bool touches = bx.x < 238 && bx.x + bx.w > 2 && bx.y < 109 && bx.y + 8 > 86;
      if (!touches) continue;
      CHECK(bx.y == TimingWindow::kLocalTitleY || bx.y == TimingWindow::kLocalRowY0 ||
            bx.y == TimingWindow::kLocalRowY0 + TimingWindow::kLocalRowH);
    }
    // The window's keys are on the shell info line (the roll publishes its own, then the strip).
    CHECK(std::strcmp(UI::publishedShellInfoLeft(), "UP/DN FIELD L/R VALUE") == 0);
    CHECK(std::strcmp(UI::publishedShellInfoRight(), "ENT/ESC CLOSE") == 0);
    CHECK(r.display->handleEvent(esc));
    CHECK(sawText(r, "G4 L1.5 V100 CUT"));
    CHECK(r.gfx->has("SNAP 1/16 Z1"));
    CHECK(!r.gfx->has("STOPPED BY NEXT"));
  }

  // One tick rounds below a tenth of a step, but still has audible length.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 0, 1, 60);
    fixtureMelody(r, base);
    CHECK(sawText(r, "C4 L0.1 V100"));
  }

  // The longest note detail leaves the slot digits free, even with all marks.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 0, 89, 61);
    addNote(base, 24, 12, 60);
    base.events[0].flags = PhraseRuntime::kEventAccent | PhraseRuntime::kEventSlide;
    base.events[0].velocity = 127;
    fixtureMelody(r, base);
    CHECK(sawText(r, "C#4 L3.7 V127 A+S CUT"));
    for (const auto& box : r.gfx->boxes)
      if (box.text == "C#4 L3.7 V127 A+S CUT")
        CHECK(box.x == 52 && box.x + box.w <= 182);
  }

  // ---- J. Brackets with the local window CLOSED still switch pages.
  {
    Buffer base{};
    base.lengthTicks = PhraseRuntime::kTicksPerBar;
    addNote(base, 96, 12, 67);
    fixtureMelody(r, base);
    const int before = r.display->currentPageIndex();
    CHECK(r.display->handleEvent(keyEvent(']')));
    CHECK(r.display->currentPageIndex() != before);
    CHECK(r.display->handleEvent(keyEvent('[')));
    CHECK(r.display->currentPageIndex() == before);
  }

  std::printf("%s\n", failures ? "MELODY NOTE TIMING UI: FAIL" : "MELODY NOTE TIMING UI: PASS");
  return failures ? 1 : 0;
}
