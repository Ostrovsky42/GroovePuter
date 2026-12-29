// Main SONG stays navigable across the original columns. DX is the slot
// edited with Fn+- on the selected row, including when it is the only part.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include "tests/seqtrak_ui_screen.h"
#include "src/midi/pattern_route_view.h"
#include "src/ui/pages/song_page.h"
#include "src/ui/ui_common.h"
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
  auto key = [&](char c, bool ctrl = false) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = c;
    e.ctrl = ctrl;
    assert(page.handleEvent(e));
  };

  auto check = [&](int panes, const char* name) {
    screen.clear(IGfxColor::Black());
    screen.boxes.clear();
    screen.text.clear();
    page.draw(screen);
    const std::string hint = UI::publishedShellInfoLeft();
    assert(hint.find("FN+- DX") != std::string::npos);
    assert(hint.find("D LINK") != std::string::npos && hint.find("UNIQUE") == std::string::npos);
    std::istringstream labels(screen.text);
    std::string text;
    int dxColumns = 0;
    int dxX[2]{};
    bool have16 = false, have7 = false;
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
      if (dxColumns && text == "16" && box.x == dxX[0]) have16 = true;
      if (dxColumns == 2 && text == "07" && box.x == dxX[1]) have7 = true;
    }
    assert(dxColumns == panes);
    assert(have16 && have7 == (panes == 2));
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
  key('d', true);  // Unique must not silently create another reference.
  assert(a.length == 2 && a.positions[0].dx == 16);
  key('d');
  assert(a.length == 3 && a.positions[1].dx == 16 && page.dxCursorRow() == 1);
  key('n', true);
  assert(a.length == 4 && a.positions[1].dx == 0 && a.positions[2].dx == 16);
  key('m', true);
  assert(a.length == 3 && a.positions[1].dx == 16 && a.positions[2].patterns[0] == 255);
  std::puts("SONG DX route, split labels, linked row and insert/delete PASS");
}
