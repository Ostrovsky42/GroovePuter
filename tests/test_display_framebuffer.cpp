#include <cassert>
#include <limits>
#include "src/ui/dirty_tile_tracker.h"
#include "display.h"
#include "src/ui/display_framebuffer.h"
#include "src/ui/screen_geometry.h"

uint16_t* rejectAllocation(std::size_t) { return nullptr; }

void checkClipRect() {
  constexpr int max = std::numeric_limits<int>::max();
  constexpr int min = std::numeric_limits<int>::min();
  const LayoutRect disjoint[] = {
    {-2, 0, 1, 1}, {240, 0, 1, 1}, {0, -2, 1, 1}, {0, 135, 1, 1},
    {4, 5, 0, 1}, {4, 5, 1, -1},
    {min, 1, max, 1}, {1, min, 1, max}, {max, 1, max, 1}, {1, max, 1, max}
  };
  for (const LayoutRect& rect : disjoint) {
    const LayoutRect clipped = Layout::clipRect(rect, 240, 135);
    assert(clipped.w == 0 && clipped.h == 0);
  }
  const LayoutRect clipped = Layout::clipRect({-2, -3, max, max}, 240, 135);
  assert(clipped.x == 0 && clipped.y == 0 && clipped.w == 240 && clipped.h == 135);
  const LayoutRect corner = Layout::clipRect({239, 134, max, max}, 240, 135);
  assert(corner.x == 239 && corner.y == 134 && corner.w == 1 && corner.h == 1);
}

void checkFillRows(DisplayFrameBuffer::Allocator alloc = nullptr) {
  constexpr int width = 5;
  constexpr int height = 4;
  constexpr uint16_t background = 0x9abc;
  constexpr uint16_t color = 0x1234;
  CardputerFrame actual;
  CardputerFrame expected;
  assert(actual.assign(width * height, background, alloc));
  assert(expected.assign(width * height, background, alloc));

  actual.fillRows(width + 2, width, 3, 3, color);
  for (int y = 1; y < height; ++y) {
    for (int x = 2; x < width; ++x) expected.set(y * width + x, color);
  }
  for (int i = 0; i < width * height; ++i) {
    if (alloc) assert(actual.compact()[i] == expected.compact()[i]);
    else assert(actual.data()[i] == expected.data()[i]);
  }
}

int main() {
  checkClipRect();
  checkFillRows();
  checkFillRows(rejectAllocation);
  CardputerFrame screen;
  assert(screen.assign(32400, 0, rejectAllocation));
  const auto* pixels = screen.compact();
  assert(pixels && !screen.data() && screen.size()==32400);
  DirtyTileTracker tracker;
  assert(tracker.reset(240,135));
  int runs=0;
  auto push=[&](const DirtyTileRun&){ ++runs; };
  tracker.scan(pixels,240,push);
  assert(runs==1);
  tracker.scan(pixels,240,push);
  assert(runs==1);
  uint16_t row[240]{};
  screen.set(32399,IGfxColor::Red().toCardputerColor());
  screen.set(32398,IGfxColor(0x00ff00).toCardputerColor());
  screen.set(32397,IGfxColor(0x0000ff).toCardputerColor());
  screen.expand(32160,row,240);
  assert(row[239]==0x00f8 && row[238]==0xe007 && row[237]==0x1f00 && !row[236]);
  tracker.scan(pixels,240,push);
  assert(runs==2);
  assert(screen.assign(32400,0xffff) && screen.compact()==pixels);
  screen.expand(0,row,240);
  assert(row[0]==0xffff && row[239]==0xffff);
  assert(screen.assign(0,0) && screen.empty());
  assert(screen.assign(32400,0x1234) && !screen.compact());
  assert(screen.data()[32399]==0x1234);
  DisplayFrameBuffer frame;
  assert(frame.empty());
  assert(frame.assign(240u * 135u, 0x1234));
  uint16_t* original = frame.data();
  assert(frame[0] == 0x1234 && frame[32399] == 0x1234);
  assert(frame.assign(32400, 0, rejectAllocation));
  assert(frame.data() == original && frame[32399] == 0);
  assert(!frame.assign(1, 0, rejectAllocation));
  assert(frame.empty() && frame.data() == nullptr);
  assert(frame.assign(32400, 0xabcd));
  assert(frame[32399] == 0xabcd);
  assert(frame.assign(0, 0));
  assert(frame.empty());
}
