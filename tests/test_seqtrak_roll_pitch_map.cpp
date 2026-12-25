#include "src/ui/seqtrak_roll_pitch_map.h"
#include <array>
#include <cassert>
#include <cstdio>

struct Note { int32_t start, length; int pitch; };
int main() {
  constexpr int cell = MelodyRollGeometry::kTickUnitsPerStep;
  bool scale[128]{};
  for (int p=0; p<128; ++p) scale[p] = p%12 == 0 || p%12 == 2 || p%12 == 4 ||
      p%12 == 5 || p%12 == 7 || p%12 == 9 || p%12 == 11;
  std::array<Note,3> notes{{{0,cell,60}, {17*cell,cell,61}, {-cell/2,cell,63}}};
  auto at = [&](unsigned i) { return notes[i]; };
  // Each call starts a fresh view; the old scroll argument is the view's pending scroll.
  auto make = [&](unsigned c, int st, int z, int a, int f, int anc, int scroll, const bool* m, auto fn) {
    SeqtrakRollPitchMap::View view;
    view.scroll = scroll;
    return SeqtrakRollPitchMap::build(c, st, z, a, f, anc, true, 0, view, m, fn);
  };
  auto chrom = make(3,32,1,0,0,0,0,nullptr,at);
  assert(!chrom.folded && chrom.firstStep==0 && chrom.map.rowFor(0)==16);
  auto top = make(0,128,4,127,127,127,0,nullptr,at);
  assert(top.firstStep==64 && top.map.rowFor(127)==0);
  auto fold1 = make(3,32,1,0,0,60,0,scale,at);
  assert(fold1.folded && fold1.map.rowFor(63)>=0); // pickup intersects first bar
  assert(fold1.map.rowFor(61)==-1); // onset in another bar
  auto fold2 = make(3,32,1,17,17,60,0,scale,at);
  assert(fold2.firstStep==16 && fold2.map.rowFor(61)>=0);
  auto foldZoom = make(3,32,2,0,0,60,0,scale,at);
  assert(foldZoom.firstStep==0 && foldZoom.map.rowFor(61)>=0);
  auto shifted=make(3,32,2,0,0,60,1,scale,at);
  assert(shifted.map.first==foldZoom.map.first+1);
  notes[0].pitch=66; // caller projection models a pitch draft
  auto draft=make(3,32,1,0,0,66,0,scale,at);
  assert(draft.map.rowFor(66)>=0);
  bool empty[128]{};
  auto fallback=make(0,13,1,12,12,60,0,empty,at);
  assert(!fallback.folded && fallback.map.total==128);
  std::puts("SEQTRAK shared pitch map PASS");
}
