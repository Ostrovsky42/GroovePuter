#include "arduino_compat.h"
#include "../src/generation/idiom/genre_idiom.h"
#include "../src/phrase/runtime_synth_events.h"
#include <cassert>
#include <cstdio>
#include <set>
SerialMock Serial;
SDMock SD;

using namespace GenreIdiom;
namespace c = GenreIdiom::genre_lab::cells;

static void timing(const SynthPattern& p, unsigned voice) {
  using namespace PhraseRuntime;
  for (int pct : {50, 63}) {
    PatternProjectionSettings settings{};
    settings.swingEnabled = true;
    settings.swingPercent = pct;
    settings.synthIndex = voice;
    RuntimeSynthEventBuffer buffer{};
    uint8_t steps[16]{};
    assert(projectPatternToRuntimeEventsWithSourceSteps(p,settings,buffer,steps) ==
           PatternProjectionStatus::Ready);
    for (unsigned i=0;i<buffer.count;++i) {
      const int step=steps[i];
      assert(p.steps[step].timing==0);
      assert(buffer.events[i].startTick == 24*step + (pct==63 && step%2 ? 6 : 0));
    }
  }
}
int main() {
  for (int recipe : {0,36,38}) {
    std::set<uint32_t> seen[2];
    int changed=0;
    for(int press=0;press<16;press++) {
      Request r{};
      r.generativeMode=13;
      r.recipe=recipe;
      r.press=press;
      r.salt=press*977u;
      uint32_t before=0;
      for(int depth : {1,2}) {
        r.realizationDepth=depth;
        SynthPattern a{},b{};
        DrumPatternSet drums{};
        assert(apply(r,a,b,nullptr,&drums));
        timing(a,0);
        timing(b,1);
        const uint32_t rhythm=(uint32_t(c::onsetMask(a))<<16) | c::onsetMask(b);
        seen[depth-1].insert(rhythm);
        if(depth==2 && rhythm!=before) ++changed;
        before=rhythm;
        if(recipe!=38) {
          auto held=r;
          held.hasKeptBass=true;
          held.keptBassMask=0x1249;
          apply(held,a,b);
          assert(!(c::onsetMask(b)&held.keptBassMask));
          continue;
        }
        for(uint16_t kicks : {0x0401,0x1411,0x1891,0xFFFF}) {
          auto kept=r;
          kept.keptKickMask=kicks;
          kept.kickFromKept=true;
          apply(kept,a,b);
          const auto x=c::onsetMask(a), y=c::onsetMask(b);
          assert(!(x&0x1010) && (x & kicks)==(kicks & ~0x1010u));
          assert(!(x&y) && y);
          for(uint16_t held : {0x0401,0x1249,0xfffe,0xffff}) {
            auto reply=kept;
            reply.hasKeptBass=true;
            reply.keptBassMask=held;
            apply(reply,a,b);
            assert(!(c::onsetMask(b)&held));
            assert(bool(c::onsetMask(b))==(held!=0xffff));
          }
        }
      }
    }
    std::printf("recipe %d P2 %zu P3 %zu changed %d/16\n",recipe,seen[0].size(),seen[1].size(),changed);
    assert(seen[0].size()>=8 && seen[1].size()>=8 && changed>=12);
  }
}
