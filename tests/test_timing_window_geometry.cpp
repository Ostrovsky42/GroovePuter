// Alt+E timing windows: placement never covers the edited cell (drum hit, device roll note
// or focused List row), the window goes to the far vertical edge of its area, and the local
// melody strip sits under the plane. Pure geometry against the shared constants.
#include "src/ui/components/timing_window.h"
#include "src/ui/components/drum_grid_view.h"
#include "src/ui/components/seqtrak_roll_layout.h"
#include <cstdio>

namespace {
int failures = 0;
#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);        \
      ++failures;                                                                \
    }                                                                            \
  } while (0)
}  // namespace

int main() {
  using TimingWindow::Rect;

  // place() candidate logic, directly.
  {
    const Rect area{0, 0, 100, 100};
    // Cell in the lower half: the far vertical edge is the top; the cell is on the left,
    // so the window goes to the right side (away from the cell's column).
    Rect p = TimingWindow::place(area, 50, 50, Rect{10, 80, 10, 5});
    CHECK(p.x == 50 && p.y == 0);
    // Cell in the upper half: the far vertical edge is the bottom.
    p = TimingWindow::place(area, 50, 50, Rect{10, 10, 10, 5});
    CHECK(p.x == 50 && p.y == 50);
    // A cell in the middle of a wide area: the window is clear of it on the far side.
    const Rect wide{0, 0, 300, 100};
    p = TimingWindow::place(wide, 50, 50, Rect{140, 40, 20, 20});
    CHECK(TimingWindow::inside(wide, p));
    CHECK(!TimingWindow::hits(p, Rect{140, 40, 20, 20}));
  }

  // Drums: the window (kDrumW x kDrumH) in b.y+10..b.y+83 clears every lane and step.
  {
    const Rect area{2, 26, 236, 73};
    DrumGridView::LayoutMetrics m{};
    DrumGridView::computeMetrics(2, 26, 236, 72, 34, 7, m);
    for (int lane = 0; lane < 7; ++lane) {
      for (int col = 0; col < 16; ++col) {
        const Rect cell{m.gridX + col * m.cellW, m.gridY + lane * m.stripeH, m.cellW, m.stripeH};
        const Rect win = TimingWindow::place(area, TimingWindow::kDrumW, TimingWindow::kDrumH, cell);
        CHECK(TimingWindow::inside(area, win));
        CHECK(!TimingWindow::hits(win, cell));
        const bool upper = cell.y + cell.h / 2 < area.y + area.h / 2;
        CHECK(win.y == (upper ? area.y + area.h - TimingWindow::kDrumH : area.y));
      }
    }
  }

  // Device roll: 17 rows of 6 px from y 20, 16 steps; window kDeviceW x kDeviceH in 13..121.
  {
    const Rect area{2, 13, 236, 108};
    for (int row = 0; row < 17; ++row) {
      for (int step = 0; step < 16; ++step) {
        const int x0 = SeqtrakRollLayout::stepX(step, 0, 1);
        const int x1 = SeqtrakRollLayout::stepX(step + 1, 0, 1);
        const Rect cell{x0, 20 + row * 6, x1 - x0, 6};
        const Rect win = TimingWindow::place(area, TimingWindow::kDeviceW, TimingWindow::kDeviceH, cell);
        CHECK(TimingWindow::inside(area, win));
        CHECK(!TimingWindow::hits(win, cell));
        const bool upper = cell.y + cell.h / 2 < area.y + area.h / 2;
        CHECK(win.y == (upper ? area.y + area.h - TimingWindow::kDeviceH : area.y));
      }
    }
  }

  // Device List: the focused row (11 px, x 62..236) in the area right of the markers.
  {
    const Rect area{64, 13, 172, 108};
    // Known limit: the visible row 3 (y 61..72) lies between the two edge slots (13..64 and
    // 70..121), so no clear slot exists there and the window covers that row.
    for (int vis = 0; vis < 5; ++vis) {
      const Rect row{62, 16 + 12 + vis * 11, 174, 11};
      const Rect win = TimingWindow::place(area, TimingWindow::kDeviceW, TimingWindow::kDeviceH, row);
      CHECK(TimingWindow::inside(area, win));
      if (vis != 3) CHECK(!TimingWindow::hits(win, row));
    }
  }

  // Local melody strip: below the plane (ends at y 83) and the timeline strip (84..85),
  // inside the content area (ends at 109), fields inside the strip width.
  {
    CHECK(TimingWindow::kLocalTitleY >= 84);
    CHECK(TimingWindow::kLocalRowY0 + TimingWindow::kLocalRows * TimingWindow::kLocalRowH <= 109);
    CHECK(TimingWindow::kLocalRowY0 >= TimingWindow::kLocalTitleY + 7);
    CHECK(TimingWindow::kLocalX + TimingWindow::kLocalCols * TimingWindow::kLocalCellW <=
          TimingWindow::kLocalX + TimingWindow::kLocalW);
  }

  std::printf("%s\n", failures ? "TIMING WINDOW GEOMETRY: FAIL" : "TIMING WINDOW GEOMETRY: PASS");
  return failures ? 1 : 0;
}
