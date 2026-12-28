// DRUMS SOUND page after the DRUMS AUTO sub-page was removed: GROOVE SWING and
// GROOVE HUMANIZE now live here with the old AUTO semantics, the DRUMS Tab
// cycle has no AUTO stop, the page fits CONTENT on a 240x135 screen, and drum
// automation plus pattern groove still round-trip through the scene JSON.
#undef NDEBUG  // the checks below have side effects inside assert()
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"
#include "src/state/scene_revision.h"
#include "src/ui/pages/drum_sequencer_page.h"
#include "src/ui/screen_geometry.h"
#include "src/ui/ui_theme.h"
#include "src/ui/arrangement_style.h"

SerialMock Serial;
SDMock SD;

namespace {

constexpr float kSampleRate = 44100.0f;
constexpr int kGlyphAdvance = 6;   // 5x7 font advance used by the recorder
constexpr int kFontHeight = 8;     // 7 px ink plus 1 px spacing
constexpr int kRowSwing = 6;       // SOUND rows: 0 engine, 1-5 FX, 6-7 groove
constexpr int kRowHumanize = 7;

class SoundGfx final : public IGfx {
 public:
  struct Entry {
    int x;
    int y;
    std::string text;
  };
  std::vector<Entry> texts;
  struct Rect4 {
    int x;
    int y;
    int w;
    int h;
    uint32_t rgb;
  };
  std::vector<Rect4> fills;

  void begin() override {}
  void clear(IGfxColor) override {}
  void drawPixel(int, int, IGfxColor) override {}
  void drawText(int x, int y, const char* text) override {
    if (text && text[0] != '\0') texts.push_back({x, y, text});
  }
  void drawImage(int, int, const uint16_t*, int, int) override {}
  void drawRect(int, int, int, int, IGfxColor) override {}
  void drawCircle(int, int, int, IGfxColor) override {}
  void drawKnobFace(int, int, int, IGfxColor, IGfxColor) override {}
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
  int textWidth(const char* text) const override {
    return text ? static_cast<int>(std::strlen(text)) * kGlyphAdvance : 0;
  }
  int fontHeight() const override { return kFontHeight; }
  int width() const override { return 240; }
  int height() const override { return 135; }
};

UIEvent keyEvent(char key) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.key = key;
  return e;
}

UIEvent navEvent(decltype(UIEvent{}.scancode) code) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.scancode = code;
  return e;
}

UIEvent tabEvent() {
  UIEvent e{};
  e.event_type = GROOVEPUTER_APPLICATION_EVENT;
  e.app_event_type = GROOVEPUTER_APP_EVENT_MULTIPAGE_DOWN;
  return e;
}

// handleEvent takes a non-const reference, so events are passed by value here.
bool press(DrumSequencerPage& page, UIEvent event) {
  return page.handleEvent(event);
}

bool drawsField(const SoundGfx& gfx, const char* name, const char* value) {
  for (const auto& label : gfx.texts) {
    if (label.text != name) continue;
    for (const auto& field : gfx.texts) {
      if (field.y == label.y && field.x == label.x + 36 && field.text == value) return true;
    }
  }
  return false;
}

PatternGroove& currentGroove(MiniAcid& engine) {
  return engine.sceneManager().editCurrentDrumPattern().groove;
}

void drawPage(DrumSequencerPage& page, SoundGfx& gfx) {
  gfx.texts.clear();
  gfx.fills.clear();
  page.draw(gfx);
}

void testTabCycleHasNoAutoStop() {
  MiniAcid engine(kSampleRate, nullptr);
  SoundGfx gfx;
  DrumSequencerPage page(gfx, engine, AudioGuard{});
  page.setBoundaries(Rect{Layout::CONTENT.x, Layout::CONTENT.y,
                          Layout::CONTENT.w, Layout::CONTENT.h});
  page.onEnter(0);

  assert(page.activePageIndex() == 0);
  assert(press(page, tabEvent()));
  assert(page.activePageIndex() == 1);  // SOUND
  assert(press(page, tabEvent()));
  // SDL attaches SAMPLES on the first DRUMS event (three tabs); the device
  // has two tabs, so Tab wraps to GRID. Either way AUTO is not a stop.
  const int wrapIndex = page.pageCount() == 3 ? 2 : 0;
  assert(page.activePageIndex() == wrapIndex);
  assert(page.pageCount() == 2 || page.pageCount() == 3);
  std::puts("DRUMS Tab cycle GRID/SOUND (no AUTO stop) PASS");
}

void testGrooveRowsKeepAutoSemantics() {
  MiniAcid engine(kSampleRate, nullptr);
  SoundGfx gfx;
  DrumSequencerPage page(gfx, engine, AudioGuard{});
  page.setBoundaries(Rect{Layout::CONTENT.x, Layout::CONTENT.y,
                          Layout::CONTENT.w, Layout::CONTENT.h});
  page.onEnter(0);
  assert(press(page, tabEvent()));
  assert(page.activePageIndex() == 1);
  for (int i = 0; i < kRowSwing; ++i) {
    assert(press(page, navEvent(GROOVEPUTER_DOWN)));
  }

  currentGroove(engine) = PatternGroove{};  // both AUTO (the global groove), as a new pattern
  GroovePuterState::markSceneSaveSucceeded();

  // SWING: AUTO -> 0 on a step right, back to AUTO on a step left below 0.
  assert(press(page, navEvent(GROOVEPUTER_RIGHT)));
  assert(currentGroove(engine).swing == 0.0f);
  assert(GroovePuterState::sceneDirty());  // edit marks the scene dirty
  assert(press(page, navEvent(GROOVEPUTER_LEFT)));
  assert(currentGroove(engine).swing == -1.0f);
  // A step left from AUTO stays AUTO.
  assert(press(page, navEvent(GROOVEPUTER_LEFT)));
  assert(currentGroove(engine).swing == -1.0f);
  assert(currentGroove(engine).humanize == -1.0f);  // other row untouched

  // Clamp at the top: 0..0.66, and the display shows the percentage.
  assert(press(page, navEvent(GROOVEPUTER_RIGHT)));
  for (int i = 0; i < 80; ++i) press(page, navEvent(GROOVEPUTER_RIGHT));
  assert(currentGroove(engine).swing == 0.66f);
  assert(press(page, navEvent(GROOVEPUTER_RIGHT)));
  assert(currentGroove(engine).swing == 0.66f);
  drawPage(page, gfx);
  assert(drawsField(gfx, "SWING", "66%"));

  // Stepping left walks down to AUTO exactly, not to a small negative value.
  for (int i = 0; i < 200 && currentGroove(engine).swing != -1.0f; ++i) {
    assert(press(page, navEvent(GROOVEPUTER_LEFT)));
  }
  assert(currentGroove(engine).swing == -1.0f);
  drawPage(page, gfx);
  assert(drawsField(gfx, "SWING", "AUTO"));

  // Enter on the SWING row sets AUTO.
  assert(press(page, navEvent(GROOVEPUTER_RIGHT)));
  assert(press(page, navEvent(GROOVEPUTER_RIGHT)));
  assert(currentGroove(engine).swing > 0.0f);
  assert(press(page, keyEvent('\n')));
  assert(currentGroove(engine).swing == -1.0f);

  // HUMANIZE (next row): same AUTO -> 0 -> AUTO transitions, clamp 0..1.
  assert(press(page, navEvent(GROOVEPUTER_DOWN)));
  assert(press(page, navEvent(GROOVEPUTER_RIGHT)));
  assert(currentGroove(engine).humanize == 0.0f);
  assert(currentGroove(engine).swing == -1.0f);
  for (int i = 0; i < 80; ++i) press(page, navEvent(GROOVEPUTER_RIGHT));
  assert(currentGroove(engine).humanize == 1.0f);
  drawPage(page, gfx);
  assert(drawsField(gfx, "HUMAN", "100%"));
  for (int i = 0; i < 200 && currentGroove(engine).humanize != -1.0f; ++i) {
    assert(press(page, navEvent(GROOVEPUTER_LEFT)));
  }
  assert(currentGroove(engine).humanize == -1.0f);
  drawPage(page, gfx);
  assert(drawsField(gfx, "HUMAN", "AUTO"));
  std::puts("SOUND GROOVE SWING/HUMANIZE AUTO<->0, clamps and dirty mark PASS");
}

void testSoundPageFitsScreen() {
  // The display gives the page the whole screen (miniacid_display.cpp), not
  // CONTENT, so the layout is checked with those real bounds.
  MiniAcid engine(kSampleRate, nullptr);
  SoundGfx gfx;
  DrumSequencerPage page(gfx, engine, AudioGuard{});
  page.setBoundaries(Rect{0, 0, 240, 135});
  page.onEnter(0);
  assert(press(page, tabEvent()));
  assert(page.activePageIndex() == 1);
  for (int i = 0; i < 7; ++i) press(page, navEvent(GROOVEPUTER_DOWN));  // HUMAN field
  drawPage(page, gfx);

  const int headerBottom = Layout::HEADER.y + Layout::HEADER.h;  // 16
  bool sawKit = false;
  bool sawHumanize = false;
  for (const auto& entry : gfx.texts) {
    const int right = entry.x + static_cast<int>(entry.text.size()) * kGlyphAdvance;
    assert(right <= 240);  // no horizontal overflow
    if (entry.text == "KIT") {
      sawKit = true;
      // The first row must start below the header, not under it.
      assert(entry.y >= headerBottom);
    }
    if (entry.text == "HUMAN") sawHumanize = drawsField(gfx, "HUMAN", "AUTO");
    // Every row is fully visible below the header and above the info line
    // (CONTENT bottom 108, inclusive), with the real screen bounds in use.
    if (entry.y < Layout::FOOTER.y) {
      assert(entry.y >= headerBottom);
      assert(entry.y + kFontHeight - 1 <= Layout::CONTENT.y + Layout::CONTENT.h - 1);
    }
    assert(entry.y + kFontHeight - 1 < 135);
  }
  assert(sawKit && sawHumanize);
  // Only the value, never the neighbouring label, can receive the fill.
  const auto expectFocus = [&](int valueX) {
    int found = 0;
    for (const auto& fill : gfx.fills) {
      if (fill.rgb != UI::arrangementStyle().cursor.color24()) continue;
      assert(fill.x == valueX - 3 && fill.w == 4 * kGlyphAdvance + 5);
      assert(fill.y == 94 && fill.h == 11);
      ++found;
    }
    assert(found == 1);
  };
  expectFocus(208);  // HUMAN
  press(page, navEvent(GROOVEPUTER_UP));
  drawPage(page, gfx);
  expectFocus(131);  // SWING
  std::puts("SOUND page fits the 240x135 screen below the header PASS");
}

// Observe the real AudioTask producer, including the same drum triggers used
// by the internal kit. Sampling the editor state alone missed issue #509.
std::vector<int> drumTicks(float swing, float human, int lastMicro = 0) {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(120);
  engine.setMute303(0, true);
  engine.setMute303(1, true);
  auto& feel = engine.sceneManager().currentScene().feel;
  feel.swingPct = 75;
  feel.swingMask = 1u << static_cast<int>(VoiceId::DrumKick);
  auto& drums = engine.sceneManager().editCurrentDrumPattern();
  drums = {};
  drums.groove = {swing, human};
  for (int s : {0, 1, 4, 15}) drums.voices[0].steps[s].hit = true;
  drums.voices[0].steps[1].timing = -3;
  drums.voices[0].steps[15].timing = lastMicro;
  drums.voices[2].steps[3].hit = true;  // hats are outside the FEEL mask

  MusicalEventQueue queue;
  queue.setPhaseReader([](void* context) {
    return static_cast<MiniAcid*>(context)->transportPhaseSteps();
  }, &engine);
  engine.setPatternEventQueue(&queue);
  engine.start();
  std::vector<int> ticks;
  constexpr int blockSize = 256;
  constexpr int twoBars = SAMPLE_RATE * 4;
  for (int frame = 0; frame < twoBars; frame += blockSize) {
    int16_t samples[blockSize]{};
    const int count = std::min(blockSize, twoBars - frame);
    queue.beginMidiRenderBlock(frame / blockSize, count, engine.transportPhaseSteps(),
                               engine.bpm(), SAMPLE_RATE, true, false);
    engine.generateAudioBuffer(samples, count);
    queue.endMidiRenderBlock();
    ScheduledMusicalEvent event;
    while (queue.tryPop(event)) {
      if (event.event.type != MusicalEventType::NoteOn ||
          event.event.target != MusicalEventTarget::Drums) continue;
      ticks.push_back(std::lround((frame + event.frameOffset) * 192.0 / SAMPLE_RATE));
    }
  }
  engine.setPatternEventQueue(nullptr);
  assert(queue.droppedCount() == 0);
  return ticks;
}

void testGrooveReachesDrumTriggers() {
  assert((drumTicks(-1, -1) == std::vector<int>{0,33,72,96,372,384,417,456,480,756}));
  assert((drumTicks(0, 0) == std::vector<int>{0,21,72,96,360,384,405,456,480,744}));
  const auto local = drumTicks(0.25f, 0);
  assert((local == std::vector<int>{0,27,78,96,366,384,411,462,480,750}));
  const auto human = drumTicks(0.25f, 1);
  assert((human == std::vector<int>{2,22,77,100,370,389,416,468,485,750}));
  assert(drumTicks(0.25f, 1) == human);
  for (size_t i = 0; i < local.size(); ++i) {
    assert(std::abs(human[i] - local[i]) <= 6);
    assert(human[i] / 384 == local[i] / 384);
  }
  // Even the latest editable hit with maximum swing must stay in its own bar.
  const auto late = drumTicks(0.66f, 1, 23);
  assert(late.size() == 10 && late[4] == 383 && late[9] == 767);
  std::puts("DRUMS SOUND rendered timing, FEEL, HUMAN and bar edges PASS");
}

void testAutomationFollowsGrid() {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(120);
  auto& drums = engine.sceneManager().editCurrentDrumPattern();
  drums = {};
  drums.groove.swing = 0;
  auto& lane = drums.lanes[0];
  lane.targetParam = DRUM_AUTOMATION_COMPRESSION;
  lane.nodeCount = 2;
  lane.nodes[0] = {0, 0.25f, 0};
  lane.nodes[1] = {1, 0.75f, 0};
  for (auto& voice : drums.voices) voice.steps[1].timing = -3;
  drums.voices[0].steps[1].hit = true;
  engine.start();
  int16_t block[256]{};
  // At 120 BPM the early kick is around frame 2412 and the grid at 2756.
  for (int i = 0; i < 10; ++i) engine.generateAudioBuffer(block, 256);
  assert(engine.sceneManager().currentScene().drumFX.compression == 0.25f);
  engine.generateAudioBuffer(block, 256);
  assert(engine.sceneManager().currentScene().drumFX.compression == 0.75f);
}

void testAutomationAndGrooveRoundTrip() {
  MiniAcid engine(kSampleRate, nullptr);
  SceneManager& manager = engine.sceneManager();
  manager.loadDefaultScene();

  DrumPatternSet& pattern = manager.editCurrentDrumPattern();
  pattern.lanes[0].targetParam = DRUM_AUTOMATION_REVERB_MIX;
  pattern.lanes[0].nodeCount = 2;
  pattern.lanes[0].nodes[0].step = 0;
  pattern.lanes[0].nodes[0].value = 0.2f;
  pattern.lanes[0].nodes[0].curveType = 0;
  pattern.lanes[0].nodes[1].step = 12;
  pattern.lanes[0].nodes[1].value = 0.8f;
  pattern.lanes[0].nodes[1].curveType = 2;
  pattern.groove.swing = 0.25f;
  pattern.groove.humanize = 0.4f;

  const std::string first = manager.dumpCurrentScene();
  assert(first.find("\"lanes\"") != std::string::npos);
  assert(first.find("\"grv\"") != std::string::npos);

  // Load the document back and save it again: the bytes must not change.
  assert(manager.loadScene(first));
  const DrumPatternSet& loaded = manager.getCurrentDrumPattern();
  assert(loaded.lanes[0].targetParam == DRUM_AUTOMATION_REVERB_MIX);
  assert(loaded.lanes[0].nodeCount == 2);
  assert(loaded.lanes[0].nodes[1].step == 12);
  assert(loaded.lanes[0].nodes[1].curveType == 2);
  assert(loaded.groove.swing == 0.25f);
  assert(loaded.groove.humanize == 0.4f);
  assert(manager.dumpCurrentScene() == first);
  std::puts("drum automation lanes and pattern groove round-trip byte-identically PASS");
}

}  // namespace

int main() {
  testTabCycleHasNoAutoStop();
  testGrooveRowsKeepAutoSemantics();
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    testSoundPageFitsScreen();
  }
  testAutomationAndGrooveRoundTrip();
  testGrooveReachesDrumTriggers();
  testAutomationFollowsGrid();
  return 0;
}
