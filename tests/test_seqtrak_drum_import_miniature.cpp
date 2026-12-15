#include "src/ui/seqtrak_drum_import.h"
#include "platform_sdl/sdl_display.h"
#include <cassert>
#include <cstdio>

SerialMock Serial;
SDMock SD;

class MiniScreen : public SDLDisplay {
 public:
  MiniScreen() : SDLDisplay(240, 135) {}
  std::array<uint16_t, seqtrak::kDrumLanes> hits{};
  void fillRect(int x, int y, int w, int h, IGfxColor color) override {
    if (w == 2 && h == 4 && x >= 186 && x < 234 &&
        (x - 186) % 3 == 0 && y >= Layout::CONTENT.y + 14 &&
        (y - Layout::CONTENT.y - 14) % 6 == 0) {
      const int lane = (y - Layout::CONTENT.y - 14) / 6;
      if (lane < seqtrak::kDrumLanes) hits[lane] |= uint16_t(1u << ((x - 186) / 3));
    }
    SDLDisplay::fillRect(x, y, w, h, color);
  }
};

int main() {
  using namespace seqtrak;
  DrumRhythmImport browser;
  std::array<DrumGridRow, kDrumLanes> rows{};
  for (auto& row : rows) { row.state = DrumRowState::Ready; row.steps = 16; }
  rows[0].setHit(0, true); rows[0].setCustom(0, true);
  rows[1].state = DrumRowState::Failed; rows[1].setHit(3, true);
  rows[2].steps = 4;
  Reader& reader = deviceReader();
  MiniScreen screen;
  RhythmBrowser::Workspace workspace{};
  RhythmBrowser::Candidate candidate{};
  auto press = [&](KeyScanCode code) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.scancode = code;
    assert(browser.handle(e, rows, false, reader));
  };
  for (uint8_t i = 0; i < RhythmBrowser::count(); ++i) {
    RhythmBrowser::Descriptor d{};
    assert(RhythmBrowser::descriptorAt(i, d));
    for (uint8_t v = 0; v < d.variantCount; ++v) {
      browser.tick(false, 0, 0, rows, reader);
      screen.hits.fill(0);
      browser.draw(screen);
      assert(RhythmBrowser::materialize({d.source, d.stableId, v,
              RhythmBrowser::kBrowserPreviewSeed, 1u}, workspace, candidate) == RhythmBrowser::Status::Ok);
      for (int lane = 0; lane < kDrumLanes; ++lane) {
        for (int step = 0; step < 16; ++step) {
          bool expected = rows[lane].hit(step);
          if (rows[lane].state == DrumRowState::Ready && step < rows[lane].steps && !rows[lane].isCustom(step)) {
            expected = false;
            for (int voice = 0; voice < 8; ++voice)
              if (DrumRhythmImport::kLocalToSeqtrak[voice] == lane && candidate.drums.voices[voice].steps[step].hit) expected = true;
          }
          assert(bool(screen.hits[lane] & (1u << step)) == expected);
        }
      }
      press(GROOVEPUTER_RIGHT);  // Wrap back to variant zero before changing rhythm.
    }
    press(GROOVEPUTER_DOWN);
  }
  // An eight-bar plan may exceed 255 deletions. No writes during preview.
  rows = {};
  for (auto& row : rows) {
    row.state = DrumRowState::Ready;
    row.steps = 128;
    row.hits.fill(0xff);
  }
  auto key = [&](DrumRhythmImport& imp, char k) {
    UIEvent e{};
    e.event_type = GROOVEPUTER_KEY_DOWN;
    e.key = k;
    assert(imp.handle(e, rows, false, reader));
  };
  DrumRhythmImport single;
  key(single, '\n');
  DrumRhythmImport all;
  for (int n = 0; n < 10; ++n) key(all, '=');
  key(all, '\n');
  assert(all.delCount() == 8 * single.delCount() && all.delCount() > 255);
  assert(all.plannedTotal() == all.delCount());
  key(all, '\n');
  all.tick(false, 1, 2, rows, reader);
  assert(all.phase() == DrumRhythmImport::Phase::Summary && all.okCount() == 0);
  assert(all.leftCount() == all.plannedTotal());
  // One remaining step on each lane. Opposite source state forces one op per lane.
  RhythmBrowser::Descriptor first{};
  assert(RhythmBrowser::descriptorAt(0, first));
  assert(RhythmBrowser::materialize({first.source, first.stableId, 0,
      RhythmBrowser::kBrowserPreviewSeed, 1u}, workspace, candidate) == RhythmBrowser::Status::Ok);
  for (int l = 0; l < kDrumLanes; ++l) {
    rows[l].steps = 17;
    for (int v = 0; v < 8; ++v)
      if (DrumRhythmImport::kLocalToSeqtrak[v] == l && candidate.drums.voices[v].steps[0].hit)
        rows[l].setHit(16, false);
  }
  rows[0].steps = 16;
  rows[1].setCustom(16, true);
  DrumRhythmImport partial(1);
  key(partial, '\n');
  assert(partial.plannedTotal() == 5 && partial.lockedSkipped() == 1 && partial.skippedLanes() == 1);
  std::puts("SEQTRAK import miniature PASS");
}
