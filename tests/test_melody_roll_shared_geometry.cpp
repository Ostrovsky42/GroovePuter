#include "src/ui/components/melody_roll_geometry.h"
#include "src/ui/components/seqtrak_roll_layout.h"
#include <cassert>
#include <cstdio>

int main() {
  using namespace MelodyRollGeometry;
  Window window{0,4*kBarUnits,8*kBarUnits,960,255*960,-1};
  assert(window.x(0)==16 && window.x(1920)==19 && window.x(3840)==23);
  assert(window.x(window.span)==240 && window.x(-1920)<16);
  assert(window.x(-1920,true)==16);
  assert(SeqtrakRollLayout::positionX(3840,0,4)==23);
  auto low=PitchMap::make(0,0,0,0);
  auto high=PitchMap::make(127,127,127,0);
  assert(low.rowFor(0)==16 && high.rowFor(127)==0);
  bool mask[128]{};
  for (int i=0;i<128;++i) mask[i]=(i%12==0 || i%12==2 || i%12==4 ||
                                      i%12==5 || i%12==7 || i%12==9 || i%12==11);
  mask[61]=true; // an out-of-scale event retained by the source
  auto folded=PitchMap::make(61,60,64,0,mask);
  assert(folded.rowFor(61)>=0 && folded.pitch[folded.rowFor(61)]==61);
  assert(folded.rowFor(62)>=0 && folded.rowFor(63)==-1);
  for (int i=1;i<kRows;++i) assert(folded.pitch[i-1]>folded.pitch[i]);
  std::puts("shared melody geometry PASS");
}
