// Local DRUMS and SONG: exercise actual page handlers and the 240x135 shell.
// Set FRAME_CAPTURE to an existing directory to keep the native SDL bitmaps.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include "tests/seqtrak_ui_screen.h"
#include "src/ui/pages/drum_sequencer_page.h"
#include "src/ui/pages/song_page.h"
#include "src/ui/arrangement_style.h"
#include "src/ui/components/drum_grid_geometry.h"
#include "src/ui/ui_common.h"

SerialMock Serial;
SDMock SD;

namespace {
using Context = UI::UiStatusContext;

struct Session {
  Screen& screen;
  Context context;
  bool play;
  MiniAcid engine{SAMPLE_RATE, nullptr};

  Session(Screen& gfx, Context page, bool running) : screen(gfx), context(page), play(running) {
    engine.init();
    engine.setSongMode(false);
    engine.sceneManager().wipeToZero();
    engine.setDrumBankIndex(0);
    engine.setDrumPatternIndex(0);
    UI::showToast("", 0);
    std::printf("\n%s %s %s\n", context == Context::Drums ? "DRUMS" : "SONG",
                UI::currentStyle == VisualStyle::MINIMAL ? "CLEAN" : "CYBER", play ? "PLAY" : "STOP");
  }

  void start() {
    if (!play) return;
    engine.start();
    assert(engine.advanceStartPhase(4) == 4);
    int16_t buf[64]{};
    engine.generateAudioBuffer(buf, 64);
    assert(engine.currentStep() == 4);
  }

  template<class Page>
  void frame(Page& page, const char* stage) {
    assert(engine.isPlaying() == play);
    screen.clear(UI::arrangementStyle().background);
    screen.text.clear();
    screen.boxes.clear();
    screen.fills.clear();
    screen.outlines.clear();
    UI::UiShellFrameModel shell{};
    UI::beginShellFrameModel(shell);
    page.tick();
    page.draw(screen);
    UI::endShellFrameModel();
    UI::drawStatusChrome(screen, UI::captureUiStatusSnapshot(engine, context));
    UI::drawShellFooter(screen, shell.footer);
    UI::drawPerformanceHud(screen, engine, false, shell.feelOverlay);
    UI::drawToast(screen);
    if (const char* dir = std::getenv("FRAME_CAPTURE")) {
      auto prefix = std::string(dir) + "/" + (context == Context::Drums ? "drums-" : "song-")
                    + (UI::currentStyle == VisualStyle::MINIMAL ? "clean-" : "cyber-")
                    + (play ? "play-" : "stop-");
      screen.capture(prefix + stage + ".bmp");
    }
  }
};

template<class Page>
void key(Page& page, KeyScanCode scan, char ch = 0, bool ctrl = false) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_KEY_DOWN;
  e.scancode = scan;
  e.key = ch;
  e.ctrl = ctrl;
  assert(page.handleEvent(e));
}

template<class Page>
void undo(Page& page) {
  UIEvent e{};
  e.event_type = GROOVEPUTER_APPLICATION_EVENT;
  e.app_event_type = GROOVEPUTER_APP_EVENT_UNDO;
  assert(page.handleEvent(e));
}

// Check the final pixels, after the focus, grid and shell have all drawn.
void checkPlayhead(bool drums) {
  SDL_Rect strip = drums ? SDL_Rect{82, 32, 1, 73} : SDL_Rect{0, 37, 1, 9};
  uint32_t pixels[73]{};
  auto* renderer = SDL_GetRenderer(SDL_GetWindowFromID(1));
  assert(renderer && SDL_RenderReadPixels(renderer, &strip, SDL_PIXELFORMAT_ARGB8888,
                                          pixels, sizeof(uint32_t)) == 0);
  for (int i = 0; i < strip.h; ++i)
    assert((pixels[i] & 0xffffffu) == UI::arrangementStyle().live.color24());
}

// Draw both the immediate copy confirmation and the persistent frame.
template<class Page, class Compare, class CheckFrame>
void transfer(Session& s, Page& page, Compare compare, CheckFrame checkFrame) {
  const bool drums = s.context == Context::Drums;
  auto capture = [&](const char* stage, bool pasted = false) {
    s.frame(page, stage);
    compare(stage, pasted);
  };
  auto check = [&](int delta, const char* phase, int dash) {
    const std::string label = std::string(phase) + " 8 CELLS";
    assert(s.screen.text.find(label) != std::string::npos);
    assert(s.screen.text.find(dash ? "CTRL+V" : "CTRL+C") != std::string::npos);
    const char* anchor = drums ? (delta ? "PR1 S09" : "PR1 S03")
                               : (delta ? "A R04 A" : "A R01 A");
    assert(s.screen.text.find(anchor) != std::string::npos);
    checkFrame(delta, dash);
    if (s.play) checkPlayhead(drums);
  };
  capture("0-before");
  for (int i = 0; i < 3; ++i) key(page, GROOVEPUTER_RIGHT, 0, true);
  key(page, GROOVEPUTER_DOWN, 0, true);
  capture("1-select");
  check(0, "SELECT", 0);
  key(page, GROOVEPUTER_C, 'c', true);
  capture("2-copy");
  assert(s.screen.text.find(drums ? "COPIED 8 CELLS" : "COPIED AREA") != std::string::npos);
  UI::showToast("", 0);
  capture("3-settled");
  check(0, "COPY", 6);
  const int distance = drums ? 6 : 3;
  for (int i = 1; i <= distance; ++i) {
    key(page, drums ? GROOVEPUTER_RIGHT : GROOVEPUTER_DOWN);
    compare("move", false);
    if (drums && i == 2) {
      capture("3b-edge");
      checkFrame(i, 2);
      if (s.play) checkPlayhead(true);
    }
  }
  capture("4-preview");
  check(distance, "PASTE", 2);
  // Reversing the move returns to COPY, with no writes.
  for (int i = 0; i < distance; ++i) key(page, drums ? GROOVEPUTER_LEFT : GROOVEPUTER_UP);
  capture("4b-return");
  check(0, "COPY", 6);
  for (int i = 0; i < distance; ++i) key(page, drums ? GROOVEPUTER_RIGHT : GROOVEPUTER_DOWN);
  key(page, GROOVEPUTER_V, 'v', true);
  capture("5-paste", true);
  UI::showToast("", 0);
  capture("6-result", true);
  undo(page);
  UI::showToast("", 0);
  capture("7-undo");
  key(page, GROOVEPUTER_A, 'a', true);
  UI::showToast("", 0);
  capture("8-all");
  assert(s.screen.text.find(drums ? "SELECT 112 CELLS" : "SELECT 48 CELLS") != std::string::npos);
  key(page, GROOVEPUTER_ESCAPE, 27);
  capture("9-escape");
  assert(s.screen.text.find("CELLS") == std::string::npos);
  if (s.play) s.engine.stop();
}

void checkContour(const Screen& screen, int x, int y, int right, int bottom, int dash) {
  if (!dash) {
    for (const auto& b : screen.outlines)
      if (b.x == x && b.y == y && b.w == right - x + 1 && b.h == bottom - y + 1) return;
    assert(false && "missing solid selection");
  }
  int top = 0, base = 0;
  for (const auto& f : screen.fills) {
    if (f.x < x + 5 || f.x > right - 5 || f.w != dash || f.h != 1 ||
        f.rgb != UI::arrangementStyle().cursor.color24()) continue;
    top += f.y == y;
    base += f.y == bottom;
  }
  assert(top >= 3 && base == top);
}

void drums(Screen& screen, bool play) {
  Session s(screen, Context::Drums, play);
  auto& pattern = s.engine.sceneManager().currentScene().drumBanks[0].patterns[0];
  pattern = {};
  for (int v = 0; v < 8; ++v) {
    pattern.voices[v].steps[0].hit = 1;
    for (int i = 2; i < 6; ++i) {
      auto& st = pattern.voices[v].steps[i];
      st.hit = (v + i) % 3 != 0 || i == 4;
      st.accent = st.hit && i == 4;
      st.timing = i - 5;
      st.velocity = 80 + v + i;
      st.probability = 90 + i;
      if (v == 4) st.setPrefersRim(i == 3);
      if (v == 5) st.setCymbal(i == 4);
    }
    pattern.voices[v].steps[9].hit = 1;
  }
  DrumSequencerPage page(screen, s.engine, {});
  page.setBoundaries({0, 0, 240, 135});
  page.onEnter(0);
  page.setContext((4 << 8) | 2); // PR1 at step 3
  s.start();
  const auto before = pattern;
  auto expected = before;
  for (int v : {4, 5, 6})
    for (int i = 2; i < 6; ++i) expected.voices[v].steps[i + 6] = before.voices[v].steps[i];
  auto compare = [&](const char* stage, bool pasted) {
    assert(GroovePuterUndo::sameDrumPattern(pattern, pasted ? expected : before));
    std::printf("%s changed vs initial:", stage);
    for (int v = 0; v < 8; ++v)
      for (int i = 0; i < 16; ++i) {
        const auto& a = before.voices[v].steps[i];
        const auto& b = pattern.voices[v].steps[i];
        if (std::memcmp(&a, &b, sizeof(a)) != 0)
          std::printf(" v%d.s%d=%d/%d/%d/%d/%d/%d", v, i + 1, b.hit, b.accent, b.velocity,
                      b.timing, b.probability, b.toneFlags());
      }
    std::puts(pasted ? "" : " none");
  };
  auto checkFrame = [&](int delta, int dash) {
    using namespace DrumGridGeometry;
    int cells = 0;
    for (const auto& b : screen.outlines) {
      if (b.w != 11 || b.h != 8 || b.y < 42) continue;
      const int step = editorStepAt(b.x - kEditorLabelWidth);
      assert(step >= 2 + delta && step <= 5 + delta && (b.y == 87 || b.y == 96));
      if (step == 5 + delta && b.y == 96) assert(b.rgb == UI::arrangementStyle().cursor.color24());
      cells |= 1 << (step - 2 - delta + (b.y == 96 ? 4 : 0));
    }
    assert(cells == 0xff);
    checkContour(screen, kEditorLabelWidth + editorColumnX(2 + delta) - 1, 86,
                 kEditorLabelWidth + editorColumnX(5 + delta) + 11, 104, dash);
  };
  transfer(s, page, compare, checkFrame);
}

void song(Screen& screen, bool play) {
  Session s(screen, Context::Song, play);
  auto& scene = s.engine.sceneManager().currentScene();
  scene.activeSongSlot = 0;
  auto& a = scene.songs[0];
  a = Song{};
  a.length = 12;
  for (int r = 0; r < a.length; ++r) {
    auto& row = a.positions[r];
    for (int t = 0; t < 4; ++t) row.patterns[t] = (r + t) % 8;
    row.dx = r + 1;
  }
  a.setStepsOverride(0, 0, true);
  a.setStepsOverride(1, 1, true);
  a.positions[1].patterns[2] = -1; // explicit rest overwrites an occupied cell
  s.engine.setSongMode(true);
  s.engine.setLoopMode(false);
  s.engine.setSongPosition(0);
  SongPage page(screen, s.engine, {});
  page.setVisualStyle(UI::currentStyle);
  page.setBoundaries({0, 0, 240, 135});
  page.onEnter(1);
  s.start();
  if (play) assert(s.engine.songPlayheadPosition() == 0);
  const Song before = a, other = scene.songs[1];
  auto expected = before;
  for (int r = 0; r < 2; ++r) {
    for (int t = 0; t < 3; ++t)
      expected.positions[r + 3].patterns[t] = before.positions[r].patterns[t];
    expected.positions[r + 3].dx = before.positions[r].dx;
    for (int t = 0; t < 2; ++t) expected.setStepsOverride(t, r + 3, before.stepsOverrideAt(t, r));
  }
  auto compare = [&](const char* stage, bool pasted) {
    assert(GroovePuterUndo::sameSong(a, pasted ? expected : before));
    assert(GroovePuterUndo::sameSong(other, scene.songs[1]));
    std::printf("%s changed vs initial:", stage);
    for (int r = 0; r < a.length; ++r) {
      const auto& p = a.positions[r];
      if (p.dx == before.positions[r].dx) continue;
      std::printf(" row%d A%d B%d DX%d DR%d STEPS=%d%d", r + 1, p.patterns[0], p.patterns[1],
                  p.dx, p.patterns[2], a.stepsOverrideAt(0, r), a.stepsOverrideAt(1, r));
    }
    std::puts(pasted ? "" : " none");
  };
  auto checkFrame = [&](int delta, int dash) {
    bool cursor = false;
    const int y = 37 + 9 * delta;
    checkContour(screen, 24, y, 114, y + 17, dash);
    for (const auto& f : screen.fills)
      cursor |= f.x == 91 && f.y == y + 9 && f.rgb == UI::arrangementStyle().cursor.color24();
    assert(cursor);
  };
  transfer(s, page, compare, checkFrame);
}
} // namespace

int main() {
  Screen screen;
  screen.begin();
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    for (bool play : {false, true}) {
      drums(screen, play);
      song(screen, play);
    }
  }
  std::puts("drum/song frames PASS");
}
