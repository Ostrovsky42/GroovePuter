#include "arduino_compat.h"
#include "src/generation/migration/stab_development.h"
#include <cassert>
#include <cstdio>
#include <cstring>
SerialMock Serial;
SDMock SD;
using namespace GroovePuterRhythm;
using GenreIdiom::genre_lab::cells::onsetMask;

int main() {
  GenreIdiom::Request r{};
  r.generativeMode=4;
  r.phraseBars=4;
  SynthPattern original{};
  for(int i : {0,4,8,12}) {
    original.steps[i].note = 60+i/4;
    original.steps[i].velocity = 100;
  }
  for (int recipe : {0,4,24}) {
    r.recipe=recipe;
    for (int press=0;press<16;++press) {
      r.press=press;
      auto run=[&](int depth,int bar,StepMask clock,uint16_t blocked) {
        auto out=original;
        r.realizationDepth=depth;
        r.barOrdinal=bar;
        stab_development::apply(r,clock,blocked,out);
        for(int i=0;i<16;i++) {
          if((i%4==0) || (blocked&(1u<<i)) || (clock&stepBit(i)))
            assert(!std::memcmp(&out.steps[i],&original.steps[i],sizeof(SynthStep)));
          if(i%4 && out.steps[i].note>=0) assert(out.steps[i].note==original.steps[i-i%4].note);
        }
        return out;
      };
      const auto faithful=run(0,1,0,0);
      assert(!std::memcmp(&faithful,&original,sizeof original));
      const auto p2=run(1,1,0,0), p3=run(2,1,0,0);
      assert(onsetMask(p2)==0x1111 && std::memcmp(&p2,&original,sizeof p2));
      assert(__builtin_popcount(onsetMask(p3))==5);
      const auto start=run(2,0,0,0), back=run(2,2,0,0);
      assert(!std::memcmp(&start,&back,sizeof start));
      const auto end=run(2,3,0,0);
      assert(!(onsetMask(end)&0xe000));
      for(int i=0;i<16;i++) run(2,1,stepBit(i),1u<<((i+5)%16));
      const auto none=run(2,1,0,0xffff);
      assert(!std::memcmp(&none,&original,sizeof none));
      r.keptKickMask=0xffff;
      const auto kicks=run(2,1,0,0);
      assert(!std::memcmp(&kicks,&original,sizeof kicks));
      r.keptKickMask=0;
    }
  }
  r.barFunction=BarFunction::Break;
  auto copy=original;
  stab_development::apply(r,0,0,copy);
  assert(!std::memcmp(&copy,&original,sizeof copy));
  std::puts("Stab development: PASS");
}
