#include "src/dsp/perf_stats.h"
#include <cassert>
#include <cstdint>

int main() {
  using namespace DspTiming;
  // Work and audio task can start and finish on opposite sides of a timer wrap.
  // A job which had already returned before join cannot accrue wake latency.
  JobTotals jobs{};
  jobs.add({UINT32_MAX - 15, UINT32_MAX - 5, 4, 14}, 20, 22, 7);
  assert(jobs.dispatch == 10 && jobs.voices == 10 && jobs.fx == 10);
  assert(jobs.resume == 0 && jobs.peakStep == 7);
  jobs.add({100, 115, 150, 165}, 125, 174, 8);
  assert(jobs.dispatch == 25 && jobs.voices == 45 && jobs.fx == 25);
  assert(jobs.resume == 9 && jobs.peakStep == 8);
  jobs.add({200, 210, 216, 220}, 221, 224, 9);
  assert(jobs.resume == 9 && jobs.peakStep == 8);
  Cycles ticks{};
  ticks.start(UINT32_MAX - 119);
  ticks.finish(SynthA, 120);
  ticks.finish(Effects, 600);
  ticks.finish(SynthB, 840);
  ticks.finish(Effects, 1080);
  // Shared drum work and each voice occupy adjoining intervals. Sum the
  // cycles before converting so fractions of a microsecond survive.
  ticks.finish(Drums, 1200);
  ticks.finish(Kick, 1440);
  ticks.finish(Snare, 1800);
  ticks.finish(Clap, 2760);
  const auto times = ticks.microseconds(240);
  assert(times[SynthA] == 1 && times[Effects] == 3 && times[SynthB] == 1);
  assert(times[Dx] == 0 && times[Drums] == 7);
  assert(times[Kick] == 1 && times[Snare] == 1 && times[Clap] == 4);
  assert(times[ClosedHat] == 0 && times[OpenHat] == 0 && times[Total] == 0);
  assert(ticks.microseconds(0)[Effects] == 0);

  PerfStats s;
  Snapshot snap{};
  assert(!s.readProfile(snap));
  auto block = [&](uint32_t total, uint32_t a, uint32_t drums) {
    s.beginWrite();
    s.renderParts = {};
    if (s.blockMode == RenderMode::Dual) {
      s.renderParts[CoreDrums] = 7500;
      s.renderParts[JoinWait] = 500;
      s.renderParts[ParallelFrames] = 256;
    }
    s.renderParts[SynthA] = a;
    s.renderParts[Drums] = drums;
    s.renderParts[Kick] = a > 10000 ? 1500 : 100;
    s.renderParts[Clap] = drums / 4;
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
  assert(snap.worst[Kick] == 100 && snap.average[Kick] == 800);
  assert(snap.worst[Clap] == 4500 && snap.average[Clap] == 2500);
  // The columns describe one block, not maxima added across different blocks.
  assert(snap.worst[Total] == 29000 && snap.worst[SynthA] == 9000);
  s.beginWrite();
  assert(!s.readProfile(snap));
  s.endWrite();
  block(2000, 500, 600);
  assert(s.readProfile(snap) && snap.worst[Total] == 2000);
  assert(snap.average[Other] == 900 && snap.average[Drums] == 600);
  assert(snap.worst[Clap] == 150 && snap.average[Kick] == 100);
  for (unsigned i = 0; i < 200000; ++i) block(40000, 30000, 5000);
  assert(s.readProfile(snap) && snap.average[SynthA] == 29999);
  s.recordPlaybackBlock(false, 0, 0, 0);
  block(3000, 1100, 1300);
  assert(s.readProfile(snap) && snap.average[SynthA] == 1100 && snap.average[Total] == 3000);
  // Time spent on CPU0 overlaps synth work. Only CPU1 waits and inline
  // fragments in Drums are subtracted from the residual.
  s.recordPlaybackBlock(false, 0, 0, 0);
  s.blockMode = RenderMode::Dual;
  block(10000, 7000, 1000);
  assert(s.readProfile(snap) && snap.mode == RenderMode::Dual);
  assert(snap.average[Other] == 2000 && snap.average[CoreDrums] == 7500);
  assert(snap.worst[JoinWait] == 500 && snap.average[ParallelFrames] == 256);
  // A quick stop and restart can change the mode between callbacks
  // without an intervening stopped audio block.
  s.blockMode = RenderMode::Serial;
  block(1000, 300, 200);
  assert(s.readProfile(snap) && snap.mode == RenderMode::Serial);
  assert(snap.average[ParallelFrames] == 0 && snap.average[CoreDrums] == 0);
  s.blockMode = RenderMode::Dual;
  s.jobTotals = jobs;
  block(31000, 1000, 15000);
  assert(s.readProfile(snap) && snap.worstStep == 8 && snap.lateStep == 8);
  assert(snap.lateAtStep == 1 && snap.worst[Dispatch] == 35);
  assert(snap.worst[DrumVoices] == 51 && snap.worst[DrumBus] == 29);
  assert(snap.worst[Resume] == 9 && snap.worst[Other] == 15000);
  // Most frequent step among late blocks need not be the slowest block.
  for (int n = 0; n < 2; ++n) {
    s.jobTotals.add({0, 5, 10, 11}, 9, 14, 16);
    block(24000, 1000, 14000);
  }
  block(10000, 100, 100);
  assert(s.readProfile(snap) && snap.worstStep == 8 && snap.lateStep == 16);
  assert(snap.lateAtStep == 2 && snap.average[Dispatch] == 11);
  s.recordPlaybackBlock(false, 0, 0, 0);
  block(23000, 100, 100);
  assert(s.readProfile(snap) && !snap.worstStep && !snap.lateStep && !snap.lateAtStep);
  assert(!snap.average[Dispatch] && !snap.worst[DrumVoices]);
  s.recordUiLoop(true, UINT32_MAX - 199, UINT32_MAX - 119);
  s.recordUiLoop(true, 300, 220, 270);
  s.recordUiLoop(true, 400, 230, 80);
  assert(s.maxUiGapUs == 500 && s.uiGapRenderUs == 340 && s.uiGapDrawUs == 270);
  s.recordUiLoop(false, 500, 420);
  assert(s.uiGapRenderUs == 340);
  s.recordUiLoop(true, 10000, 500);
  assert(!s.maxUiGapUs && !s.uiGapRenderUs && !s.uiGapDrawUs);
}
