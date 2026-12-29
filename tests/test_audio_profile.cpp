#include "src/dsp/perf_stats.h"
#include <cassert>
#include <cstdint>

int main() {
  using namespace DspTiming;
  Cycles ticks{};
  ticks.start(UINT32_MAX - 119);
  ticks.finish(SynthA, 120);
  ticks.finish(Effects, 600);
  ticks.finish(SynthB, 840);
  ticks.finish(Effects, 1080);
  const auto times = ticks.microseconds(240);
  assert(times[SynthA] == 1 && times[Effects] == 3 && times[SynthB] == 1);
  assert(times[Dx] == 0 && times[Drums] == 0);
  assert(ticks.microseconds(0)[Effects] == 0);

  PerfStats s;
  Snapshot snap{};
  assert(!s.readProfile(snap));
  auto block = [&](uint32_t total, uint32_t a, uint32_t drums) {
    s.beginWrite();
    s.renderParts = {};
    s.renderParts[SynthA] = a;
    s.renderParts[Drums] = drums;
    s.recordPlaybackBlock(true, total, 0, 0);
    s.endWrite();
  };
  s.renderParts = {100, 200, 300, 400, 500, 600};
  s.recordPlaybackBlock(false, 3500, 0, 0);
  assert(s.dspVoicesUs == 600 && s.dspDrumsUs == 400 && s.dspFxUs == 500 && s.dspSamplerUs == 600);
  assert(!s.readProfile(snap));
  block(19000, 11000, 2000);
  block(29000, 9000, 18000);
  s.recordPlaybackBlock(false, 80000, 0, 0);
  assert(s.readProfile(snap));
  assert(snap.average[Total] == 24000 && snap.average[SynthA] == 10000);
  assert(snap.average[Other] == 4000 && snap.worst[Other] == 2000);
  // The columns describe one block, not maxima added across different blocks.
  assert(snap.worst[Total] == 29000 && snap.worst[SynthA] == 9000);
  s.beginWrite();
  assert(!s.readProfile(snap));
  s.endWrite();
  block(2000, 500, 600);
  assert(s.readProfile(snap) && snap.worst[Total] == 2000);
  assert(snap.average[Other] == 900 && snap.average[Drums] == 600);
  for (unsigned i = 0; i < 200000; ++i) block(40000, 30000, 5000);
  assert(s.readProfile(snap) && snap.average[SynthA] == 29999);
  s.recordUiLoop(true, UINT32_MAX - 199, UINT32_MAX - 119);
  s.recordUiLoop(true, 300, 220, 270);
  s.recordUiLoop(true, 400, 230, 80);
  assert(s.maxUiGapUs == 500 && s.uiGapRenderUs == 340 && s.uiGapDrawUs == 270);
  s.recordUiLoop(false, 500, 420);
  assert(s.uiGapRenderUs == 340);
  s.recordUiLoop(true, 10000, 500);
  assert(!s.maxUiGapUs && !s.uiGapRenderUs && !s.uiGapDrawUs);
}
