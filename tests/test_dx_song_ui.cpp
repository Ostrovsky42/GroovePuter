// SONG uses the same grid, Clipboard and Undo owner for the project-wide
// DX bank as for page-specific patterns. The legacy Voice lane stays intact.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include "tests/seqtrak_ui_screen.h"
#include "src/midi/pattern_route_view.h"
#include "src/ui/pages/song_page.h"
#include "src/ui/ui_common.h"
#include "src/ui/arrangement_style.h"
#include "src/ui/workflow_mode.h"
#include "src/ui/screen_geometry.h"

SerialMock Serial;
SDMock SD;

int main() {
  MiniAcid engine(SAMPLE_RATE, nullptr);
  engine.init();
  engine.setSongMode(false);
  auto& scene = engine.sceneManager().currentScene();
  scene.activeSongSlot = 0;
  auto& a = scene.songs[0];
  auto& b = scene.songs[1];
  a = Song{};
  b = Song{};
  a.length = b.length = 2;
  a.positions[0].dx = 16;
  b.positions[0].dx = 7;
  for (auto* song : {&a, &b})
    for (int t = 0; t < 3; ++t) song->positions[1].patterns[t] = 255;

  Screen screen;
  screen.begin();
  SongPage page(screen, engine, AudioGuard{});
  page.setBoundaries(Rect(0, 0, 240, 135));
  page.onEnter(1);
  auto key = [&](char c, bool ctrl = false, bool alt = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = c;
    e.ctrl = ctrl;
    e.alt = alt;
    assert(page.handleEvent(e));
  };

  auto arrow = [&](KeyScanCode code, bool ctrl = false, bool alt = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.scancode = code;
    e.ctrl = ctrl;
    e.alt = alt;
    assert(page.handleEvent(e));
  };
  auto app = [&](ApplicationEventType type) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_APPLICATION_EVENT;
    e.app_event_type = type;
    assert(page.handleEvent(e));
  };
  auto undo = [&] { app(GROOVEPUTER_APP_EVENT_UNDO); };
  auto toDx = [&] {
    arrow(GROOVEPUTER_RIGHT);  // B
    arrow(GROOVEPUTER_RIGHT);  // DX
  };
  toDx();
  assert(engine.activeSongSlot() == 0);
  auto check = [&](int panes, const char* name) {
    screen.clear(IGfxColor::Black());
    screen.boxes.clear();
    screen.text.clear();
    screen.fills.clear();
    page.draw(screen);
    const std::string hint = UI::publishedShellInfoLeft();
    assert(hint.find("ENT OPEN") != std::string::npos);
    assert(hint.find("D LINK") != std::string::npos && hint.find("UNIQUE") == std::string::npos);
    std::istringstream labels(screen.text);
    std::string text;
    int dxColumns = 0, drumColumns = 0;
    int dxX[2]{};
    bool have16 = false, have7 = false, focused = false;
    for (size_t i = 0; i < screen.boxes.size(); ++i) {
      assert(std::getline(labels, text));
      const auto& box = screen.boxes[i];
      if (box.y < Layout::CONTENT.y + 10 || box.y >= Layout::PERFORMANCE_HUD.y) continue;
      for (size_t j = 0; j < i; ++j) {
        const auto& prior = screen.boxes[j];
        if (box.y == prior.y) assert(prior.x + prior.w <= box.x || box.x + box.w <= prior.x);
      }
      if (text == "DX") {
        assert(dxColumns < 2);
        dxX[dxColumns++] = box.x;
      }
      if (text == "DR") {
        assert(dxColumns == drumColumns + 1 && box.x > dxX[drumColumns]);
        ++drumColumns;
      }
      if (dxColumns && text == "16" && box.x == dxX[0]) {
        have16 = true;
        for (const auto& fill : screen.fills)
          if (fill.x <= box.x && fill.x + fill.w >= box.x + box.w &&
              fill.y <= box.y && fill.y + fill.h >= box.y + box.h &&
              fill.rgb == UI::arrangementStyle().cursor.color24()) focused = true;
      }
      if (dxColumns == 2 && text == "07" && box.x == dxX[1]) have7 = true;
    }
    assert(dxColumns == panes && drumColumns == panes);
    assert(focused && have16 && have7 == (panes == 2));
    if (std::getenv("GP_DX_SHOTS")) screen.capture(name);
  };

  GroovePuterMidi::PatternRouteView routes{};
  GroovePuterMidi::publishPatternRouteView(routes);
  for (auto style : {VisualStyle::MINIMAL, VisualStyle::RETRO_CLASSIC}) {
    UI::currentStyle = style;
    page.setVisualStyle(style);
    check(2, style == VisualStyle::MINIMAL ? "split-clean.bmp" : "split-cyber.bmp");
    key('x');
    check(1, style == VisualStyle::MINIMAL ? "song-clean.bmp" : "song-cyber.bmp");
    key('x');
  }
  routes.dxChannel = 9;
  GroovePuterMidi::publishPatternRouteView(routes);
  check(2, "split-routed.bmp");
  key('x');
  check(1, "song-routed.bmp");
  key('x');
  GroovePuterMidi::publishPatternRouteView({});
  key('\r');
  assert(page.getRequestedPage() == WorkflowPages::kDx && page.getRequestedContext() == 16);
  page.clearPageRequest();
  // A single edit cannot change the hidden Voice reference or the other song.
  a.positions[0].patterns[3] = 127;
  const Song initialA = a, initialB = b;
  // Redo must also work when Undo returns to the initial revision zero.
  GroovePuterState::restoreSceneRevision({});
  key('q');
  assert(a.positions[0].dx == 1 && a.positions[0].patterns[3] == 127);
  assert(GroovePuterUndo::sameSong(b, initialB));
  assert(GroovePuterUndo::undoOwner().kind() == GroovePuterUndo::UndoKind::Song);
  undo();
  assert(GroovePuterUndo::sameSong(a, initialA) && !GroovePuterState::sceneDirty());
  undo();
  assert(a.positions[0].dx == 1 && GroovePuterState::sceneDirty());
  key('b');
  key('i');
  assert(a.positions[0].dx == 16);
  key('b', false, true);
  assert(a.positions[0].dx == 8);
  undo();
  assert(a.positions[0].dx == 16);
  arrow(GROOVEPUTER_DOWN, false, true);
  assert(a.positions[0].dx == 15);
  arrow(GROOVEPUTER_UP, false, true);
  assert(a.positions[0].dx == 16);
  key('\b');
  assert(a.positions[0].dx == 0 && a.positions[0].patterns[3] == 127);
  key('\r');
  assert(page.getRequestedPage() == WorkflowPages::kDx && page.getRequestedContext() == 0);
  page.clearPageRequest();
  undo();
  assert(GroovePuterUndo::sameSong(a, initialA));

  app(GROOVEPUTER_APP_EVENT_COPY);
  arrow(GROOVEPUTER_RIGHT);  // DR follows DX in the same song.
  assert(engine.activeSongSlot() == 0);
  key('\r');
  assert(page.getRequestedPage() == WorkflowPages::kDrums);
  page.clearPageRequest();
  arrow(GROOVEPUTER_RIGHT);  // Only after DR do we cross to B.
  assert(engine.activeSongSlot() == 1);
  toDx();
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(b.positions[0].dx == 16 && GroovePuterUndo::sameSong(a, initialA));
  undo();
  assert(GroovePuterUndo::sameSong(b, initialB));
  app(GROOVEPUTER_APP_EVENT_CUT);
  assert(b.positions[0].dx == 0);
  arrow(GROOVEPUTER_DOWN);
  arrow(GROOVEPUTER_DOWN);
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(b.length == 3 && b.positions[2].dx == 7);
  undo();
  assert(b.length == 2 && b.positions[2].dx == 0);
  undo();
  assert(b.length == 3 && b.positions[2].dx == 7);

  // Fill, move and clear one mixed DX+DR rectangle without affecting A/B.
  arrow(GROOVEPUTER_UP);
  arrow(GROOVEPUTER_RIGHT);  // DR
  arrow(GROOVEPUTER_LEFT, true);
  arrow(GROOVEPUTER_UP, true);
  key('w');
  for (int r : {0, 1}) {
    assert(b.positions[r].dx == 10 && b.positions[r].patterns[2] == 9);
    assert(b.positions[r].patterns[0] == initialB.positions[r].patterns[0]);
  }
  arrow(GROOVEPUTER_RIGHT, true);
  app(GROOVEPUTER_APP_EVENT_COPY);
  arrow(GROOVEPUTER_DOWN);
  arrow(GROOVEPUTER_DOWN);
  app(GROOVEPUTER_APP_EVENT_PASTE);
  assert(b.positions[2].dx == 10 && b.positions[2].patterns[2] == 9);
  undo();
  assert(b.positions[2].dx == 7 && b.positions[2].patterns[2] == -1);
  arrow(GROOVEPUTER_LEFT, true);
  arrow(GROOVEPUTER_UP, true);
  key('\b');
  for (int r : {1, 2}) {
    assert(b.positions[r].dx == 0 && b.positions[r].patterns[2] == -1);
  }
  undo();
  assert(b.positions[2].dx == 7 && b.positions[1].dx == 10);
  assert(GroovePuterUndo::sameSong(a, initialA));

  arrow(GROOVEPUTER_UP);
  arrow(GROOVEPUTER_LEFT);
  arrow(GROOVEPUTER_LEFT);
  arrow(GROOVEPUTER_LEFT);
  assert(engine.activeSongSlot() == 0);
  arrow(GROOVEPUTER_LEFT);  // Entered A at DR, move to DX.
  a.positions[0].patterns[3] = -1;
  key('u', true);
  assert(a.length == 2 && a.positions[0].dx == 16);
  key('d', true);  // Unique must not silently create another reference.
  assert(a.length == 2 && a.positions[0].dx == 16);
  key('d');
  assert(a.length == 3 && a.positions[1].dx == 16);
  key('n', true);
  assert(a.length == 4 && a.positions[1].dx == 0 && a.positions[2].dx == 16);
  key('m', true);
  assert(a.length == 3 && a.positions[1].dx == 16 && a.positions[2].patterns[0] == 255);
  key('v');  // AB view has no DX column.
  key('q');
  assert(a.positions[1].patterns[0] == 8 && a.positions[1].dx == 16);
  key('v');  // DR
  key('v');  // ALL preserves the drum focus
  arrow(GROOVEPUTER_LEFT);
  key('q');
  assert(a.positions[1].dx == 9 && a.positions[1].patterns[0] == 8);
  std::puts("SONG DX editing, selection, clipboard, undo and row operations PASS");
}
