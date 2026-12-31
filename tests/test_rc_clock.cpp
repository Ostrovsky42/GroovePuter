// Offline control run. Queue timestamps are sample positions, not the arrival
// times of packets at a host, and timings here do not describe the Cardputer CPU.
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"
#include "src/midi/pattern_drum_gate_scheduler.h"
#include "src/midi/midi_companion_settings.h"
SerialMock Serial;
SDMock SD;

int main() {
  constexpr int rate = 22050, bpm = 97, duration = 180, frames = rate * duration;
  constexpr int blockSize = 512;
  constexpr double interval = rate * 60.0 / (24 * bpm);
  MiniAcid engine(rate, nullptr);
  engine.init();
  auto& manager = engine.sceneManager();
  manager.wipeToZero();
  engine.setSongMode(false);
  engine.setBpm(bpm);
  engine.setDxLocalEnabled(true);
  for (int v = 0; v <= 10; ++v) engine.setTrackMuted(v, false);
  auto& s = manager.currentScene();
  // Fixed calibration strikes. Identical pitch, gate, velocity and routing
  // across revisions. Leave rests at the end for note-release inspection.
  for (int i : {0, 4, 8, 12}) {
    s.synthABanks[0].patterns[0].steps[i].note = 40;
    s.synthBBanks[0].patterns[0].steps[i+1].note = 64;
    s.dx.patterns[0].steps[i+2] = {55, 87, 12};
    s.drumBanks[0].patterns[0].voices[0].steps[i].hit = true;
  }
  assert(engine.rebuildPatternRuntimeEventBank());
  MusicalEventQueue q;
  q.setPhaseReader([](void* ctx) { return static_cast<MiniAcid*>(ctx)->transportPhaseSteps(); }, &engine);
  engine.setPatternEventQueue(&q);
  std::vector<int> pulses;
  int ons[4]{}, offs[4]{}, held[4][128]{}, starts=0, stops=0, peak=0;
  int late = 0, clipped = 0;
  double worst = 0;
  using Clock = std::chrono::steady_clock;
  PatternDrumGateScheduler gates;
  engine.start();
  // Invalidate the previous generation before dispatching this block.
  q.takePendingAllNotesOffMask();
  uint32_t id = 0;
  for (int frame = 0; frame <= frames; frame += std::min(blockSize, frames - frame)) {
    const bool done = frame == frames;
    const int n = done ? blockSize : std::min(blockSize, frames - frame);
    int16_t pcm[blockSize]{};
    if (done) engine.stop();
    q.beginMidiRenderBlock(++id, n, engine.transportPhaseSteps(), engine.bpm(), rate, !done);
    const auto t = Clock::now();
    engine.generateAudioBuffer(pcm, n);
    const double elapsed = std::chrono::duration<double>(Clock::now()-t).count();
    worst = std::max(worst, elapsed);
    late += elapsed > double(n)/rate;
    q.endMidiRenderBlock();
    for (int i = 0; i < n; ++i) {
      peak = std::max(peak, std::abs(int(pcm[i])));
      clipped += std::abs(int(pcm[i])) >= 32767;
    }
    ScheduledMidiTransportEvent transport{};
    while (q.transportQueue().tryPop(transport)) {
      assert(transport.blockSequence == id && transport.frameOffset < n);
      if (transport.type == MidiTransportEventType::Clock) pulses.push_back(frame + transport.frameOffset);
      starts += transport.type == MidiTransportEventType::Start;
      stops += transport.type == MidiTransportEventType::Stop;
    }
    ScheduledMusicalEvent event{};
    while (q.tryPop(event)) {
      const auto& e = event.event;
      const auto v = int(e.target);
      assert(v >= 0 && v < 4 && e.note <= 127);
      if (e.type == MusicalEventType::NoteOn) {
        ++ons[v];
        ++held[v][e.note];
        if (e.target == MusicalEventTarget::Drums)
          assert(gates.scheduleOrExtend(event, GroovePuterMidi::kDefaultDrumGateMs, rate, blockSize));
      }
      if (e.type == MusicalEventType::NoteOff) { ++offs[v]; --held[v][e.note]; }
    }
    while (gates.peekEarliest(event) && event.blockSequence <= id) {
      const auto& e = event.event;
      assert(event.blockSequence == id && e.type == MusicalEventType::NoteOff);
      const int count = gates.releaseCount(e.channel);
      offs[int(e.target)] += count;
      held[int(e.target)][e.note] -= count;
      gates.consume(e.channel);
    }
    // Require a matching release even if a blanket All Notes Off was sent.
    q.takePendingAllNotesOffMask();
    if (done) break;
  }
  int low = frames, high = 0, complete = 0;
  double drift = 0;
  FILE* log = nullptr;
  if (const auto* filename = std::getenv("GP_CLOCK_TRACE")) {
    log = std::fopen(filename, "w");
    assert(log);
    std::fprintf(log, "index,frame,delta,drift_frames\n");
  }
  for (unsigned i = 0; i < pulses.size(); ++i) {
    const int distance = pulses[i] - (i ? pulses[i-1] : 0);
    if (i) { low = std::min(low, distance); high = std::max(high, distance); }
    complete += pulses[i] < std::lround(72 * 96 * interval);
    drift = std::max(drift, std::fabs(pulses[i] - i * interval));
    if (log) std::fprintf(log, "%u,%d,%d,%.5f\n", i, pulses[i], distance, pulses[i]-i*interval);
  }
  if (log) std::fclose(log);
  std::printf("97 BPM %d frames. Clock first 72 bars %d, total %zu, min %d max %d, max error %.3f samples, dropped %u, Start/Stop %d/%d\n",
      frames, complete, pulses.size(), low, high, drift, q.transportQueue().droppedClockCount(), starts, stops);
  std::printf("Offline PCM peak %d clipped %d, max host block %.3f ms, over budget %d, queue drops %u\n",
              peak, clipped, worst*1000, late, q.droppedCount());
  int stuck = 0;
  for (int v=0; v<4; ++v) {
    int open = 0;
    for (auto key : held[v]) open += std::abs(key);
    std::printf("target %d on %d off %d unmatched after Stop %d\n",v,ons[v],offs[v],open);
    stuck += open;
  }
  std::fflush(stdout);
  assert(starts == 1 && stops == 1 && complete == 6912);
  assert(pulses.size() == 6984 && drift <= 2 && high - low <= 2);
  assert(!q.transportQueue().droppedClockCount() && !q.droppedCount());
  assert(peak && !clipped && !stuck);
  for (int i = 0; i < 4; ++i) assert(ons[i] == 291 && offs[i] == ons[i]);
  engine.setPatternEventQueue(nullptr);
}
