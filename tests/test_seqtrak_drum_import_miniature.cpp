#include "src/ui/seqtrak_drum_import.h"
#include "platform_sdl/sdl_display.h"
#include <cassert>
#include <cstdio>
#include <string>

SerialMock Serial;
SDMock SD;

class MiniScreen : public SDLDisplay {
 public:
  MiniScreen() : SDLDisplay(240, 135) {}
  std::array<uint16_t, seqtrak::kDrumLanes> hits{};
  std::string text;
  std::array<std::string, seqtrak::kDrumLanes> slots{};
  void drawText(int x, int y, const char* label) override {
    if (label) text += label;
    if (label && y == Layout::CONTENT.y + 46 && x >= 4 && (x - 4) % 33 == 0) {
      const unsigned lane = (x - 4) / 33;
      if (lane < slots.size()) slots[lane] = label;
    }
    SDLDisplay::drawText(x, y, label);
  }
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
#ifndef GROOVEPUTER_SEQTRAK_DEVICE_EDIT
  DrumRhythmImport readOnly;
  key(readOnly, '\n');
  screen.text.clear();
  readOnly.draw(screen);
  assert(screen.text.find("SQ 1  BAR 1") != std::string::npos);
  assert(screen.text.find("WRITE") == std::string::npos);
  assert(std::string(UI::publishedShellInfoLeft()) == "READ ONLY");
  key(readOnly, '\n');
  assert(readOnly.phase() == DrumRhythmImport::Phase::Preview);
  std::puts("SEQTRAK read-only import preview PASS");
#else
  if (!kBenchWrites) {
    DrumRhythmImport guarded;
    key(guarded, '\n');
    assert(guarded.delCount() > 0);
    guarded.draw(screen);
    assert(std::string(UI::publishedShellInfoLeft()) == "READ ONLY");
    key(guarded, '\n');
    guarded.tick(false, 0, 0, rows, reader);
    assert(guarded.phase() == DrumRhythmImport::Phase::Preview && !reader.engaged());
    for (auto& row : rows) row.hits.fill(0);
    DrumRhythmImport additive;
    key(additive, '\n');
    assert(additive.delCount() == 0 && additive.addCount() > 0);
    key(additive, '\n');
    assert(additive.phase() == DrumRhythmImport::Phase::Applying);
    std::puts("SEQTRAK production rhythm protection PASS");
    return 0;
  }
  // Even equal operation counts must not authorize a new slot, length or set of cells.
  {
    DrumRhythmImport preview(0, 2);
    using Phase = DrumRhythmImport::Phase;
    auto confirm = [&] { key(preview, '\n'); assert(preview.phase() == Phase::Preview); };
    confirm();
    rows[0].slot = 1;
    confirm();
    screen.text.clear();
    preview.draw(screen);
    assert(screen.text.find("SQ 3  BAR 1") != std::string::npos);
    for (unsigned lane = 0; lane < kDrumLanes; ++lane)
      assert(screen.slots[lane] == (lane == 0 ? "P2" : "P1"));
    assert(std::string(UI::publishedShellInfoLeft()).find("ENT WRITE") != std::string::npos);
    rows[0].steps = 64;
    confirm();
    rows[0].setHit(1, false);
    confirm();
    const auto ops = preview.plannedTotal();
    rows[0].setHit(1, true);
    rows[0].setHit(2, false);
    confirm();
    assert(ops == preview.plannedTotal());
    key(preview, '\n');
    assert(preview.phase() == Phase::Applying);
    rows[0].setHit(2, true);
    rows[0].steps = 128;
    rows[0].slot = 0;
  }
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
#endif
}
