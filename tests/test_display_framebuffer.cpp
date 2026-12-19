#include <cassert>
#include "src/ui/dirty_tile_tracker.h"
#include "display.h"
#include "src/ui/display_framebuffer.h"

uint16_t* rejectAllocation(std::size_t) { return nullptr; }

int main() {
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
