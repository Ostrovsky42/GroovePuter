#include "src/ui/display_framebuffer.h"
#include "src/ui/dirty_tile_tracker.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

int main() {
  constexpr int w = 240, h = 135, n = w*h;
  CardputerFrame frame;
  assert(frame.assignScreen(w,h,0));
  assert(frame.indexed() && !frame.data() && frame.size() == n);
  assert(frame.storageBytes() <= 20480);
  auto size = frame.storageBytes();
  DirtyTileTracker dirty;
  dirty.reset(w,h);
  int pushes = 0;
  auto scan = [&] {
    return dirty.scanPixels([&](int pos){return frame.indexedPixel(pos);},w,
                            [&](const DirtyTileRun&){++pushes;});
  };
  assert(scan().full_refresh && pushes == 1);
  assert(scan().dirty_tiles == 0);
  frame.fill(0xabcd); // all zero indices again, only the palette changes
  assert(scan().dirty_tiles == 135);
  frame.set(n-1,0x0f0f);
  assert(scan().dirty_tiles == 1 && frame.indexedPixel(n-1)==0x0f0f);
  assert(frame.assignScreen(w,h,0) && frame.indexedPixel(n-1)==0);
  std::vector<uint16_t> ref(n);
  std::mt19937 gen(9752);
  for (int i=0; i<3000; ++i) {
    int x=gen()%w, y=gen()%h;
    int width=1+gen()%(w-x), height=1+gen()%(h-y);
    uint16_t c=(gen()%32)*0x0801;
    frame.fillRows(y*w+x,w,width,height,c);
    for(int j=0;j<height;++j) std::fill_n(&ref[(y+j)*w+x],width,c);
    frame.set(y*w+x,0x580b);
    ref[y*w+x]=0x580b;
  }
  uint16_t row[w];
  for(int y=0;y<h;++y) {
    frame.expand(y*w,row,w);
    for(int x=0;x<w;++x) assert(row[x]==ref[y*w+x]);
  }
  // Even pathological inputs must never replace a live palette entry.
  frame.fill(0);
  for (int k=0;k<32;++k) frame.set(k,k*0x0801);
  frame.set(72,0xffff);
  for (int k=0;k<32;++k) assert(frame.indexedPixel(k)==k*0x0801);
  frame.set(1,0);
  frame.set(73,0x1234);
  assert(frame.indexedPixel(73)==0x1234);
  frame.set(2,0); // recycle another global palette entry
  frame.set(512,0x5678);
  assert(frame.indexedPixel(512)==0x5678);
  assert(frame.assignScreen(135,240,0x1234) && frame.indexedPixel(n-1)==0x1234);
  assert(frame.assignScreen(5,4,0x1234) && !frame.indexed() && frame.data()[19]==0x1234);
  assert(frame.assignScreen(0,0,0) && frame.empty());
  printf("PASS indexed frame: %zu bytes, reference fill, palette/dirty, edges, rotation\n",size);
}
