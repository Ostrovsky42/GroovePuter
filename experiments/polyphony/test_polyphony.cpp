// Real engine, unmodified chord owner and USB serializer, offline PCM.
#undef NDEBUG
#include <cassert>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <vector>
#include "ay_bank.h"
#include "src/input/global_panic.h"
#include "src/input/performance_keyboard.h"
#include "src/ui/miniacid_display.h"
#include "platform_sdl/sdl_display.h"
#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/midi/usb_midi_output.h"
#include "src/midi/midi_pattern_startup_routes.h"
#include "tests/midi_trace_receiver.h"

// GNU ld wraps calls from the linked objects, not from system shared libraries.
static thread_local unsigned allocations = 0;
extern "C" {
void* __real__Znwm(size_t);
void* __real__Znam(size_t);
void* __real_malloc(size_t);
void* __real_calloc(size_t, size_t);
void* __real_realloc(void*, size_t);
void* __wrap__Znwm(size_t n) { ++allocations; return __real__Znwm(n); }
void* __wrap__Znam(size_t n) { ++allocations; return __real__Znam(n); }
void* __wrap_malloc(size_t n) { ++allocations; return __real_malloc(n); }
void* __wrap_calloc(size_t n, size_t m) { ++allocations; return __real_calloc(n, m); }
void* __wrap_realloc(void* p, size_t n) { ++allocations; return __real_realloc(p, n); }
}

SerialMock Serial;
SDMock SD;

namespace {
constexpr int keys[] = {60, 64, 67, 71};
constexpr int window = 4096;
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
void add(Buffer& buf, int tick, int duration, int pitch) {
  auto& ev = buf.events[buf.count++];
  ev.startTick = tick;
  ev.durationSubticks = duration * PhraseRuntime::kSubticksPerTick;
  ev.note = pitch;
}
double amplitude(const float* pcm, int pitch) {
  double re = 0, im = 0;
  const double hz = 440 * std::exp2((pitch - 69) / 12.);
  for (int i = 0; i < window; ++i) {
    const double phase = 2 * M_PI * hz * i / kSampleRate;
    const double s = pcm[i] * (0.5 - 0.5 * std::cos(2 * M_PI * i / (window - 1)));
    re += s * std::cos(phase);
    im -= s * std::sin(phase);
  }
  return 4 * std::hypot(re, im) / window;
}

struct Rig {
  SceneStorageSdl storage;
  MusicalEventQueue queue;
  MidiTest::Receiver wire{false};
  UsbMidiOutput usb{wire};
  MiniAcid engine{kSampleRate, &storage};
  uint32_t block = 0;
  unsigned targets = 0, drums = 0;
  int16_t pcm[kBlockFrames]{};

  void gate() {
    engine.set303ParameterNormalized(TB303ParamId::Cutoff, 0, 0);   // AY noise
    engine.set303ParameterNormalized(TB303ParamId::EnvAmount, 0, 0); // chorus
    engine.set303ParameterNormalized(TB303ParamId::EnvDecay, 1, 0);  // Gate
  }
  Rig() {
    storage.setCurrentSceneName("default");
    engine.init();
    engine.setSongMode(false);
    engine.setBpm(97);
    engine.setSynthEngine(0, "AY");
    gate();
    engine.setSynthEngine(1, "TB303");
    engine.set303PatternIndex(0, 3);
    auto& scene = engine.sceneManager().currentScene();
    auto& b = scene.synthBBanks[0].patterns[0];
    auto& kit = scene.drumBanks[0].patterns[0];
    b = SynthPattern{};
    kit = DrumPatternSet{};
    for (int i = 0; i < 16; ++i) {
      b.steps[i].note = 45;
      scene.dx.patterns[0].steps[i] = DxStep{74, 92, 18};
      for (int d : {0, 1, 2, 3, 4, 5, 7}) kit.voices[d].steps[i].hit = i % 2 == d % 2;
    }
    engine.set303PatternIndex(1, 0);
    assert(engine.refreshPatternRuntimeEvents(1, 0, 0));
    engine.setDrumPatternIndex(0);
    engine.setDxLocalEnabled(true);
    queue.setPhaseReader([](void* e) { return static_cast<MiniAcid*>(e)->transportPhaseSteps(); }, &engine);
    engine.setPatternEventQueue(&queue);
    GroovePuterMidi::MidiOutputRouteProjection routes{};
    routes.patternSynthA = {true, 7};
    GroovePuterMidi::midiPatternStartupRouteRuntime().publish(routes, {});
    assert(usb.begin());
    usb.pollConnection();
  }
  void panicMask() {
    assert(queue.takePendingAllNotesOffMask() & ScheduledMusicalEventQueue::kSynthAMask);
    usb.handleMusicalEvent({MusicalEventType::AllNotesOff, MusicalEventSource::PatternPlayer,
                            MusicalEventTarget::SynthA});
    wire.silent();
  }
  void silence() {
    if (Lab::bank) assert(!Lab::bank->held());
    for (int i = 0; i < 16; ++i) render();
    for (float x : Lab::dry) assert(x == 0);
    wire.silent();
  }
  void start(const Buffer& buf) {
    assert(SynthSequencerPage::replaceMelodyFor(engine, AudioGuard{}, 0, buf));
    engine.start();
    queue.takePendingAllNotesOffMask();
  }
  double render() {
    using Clock = std::chrono::steady_clock;
    const unsigned before = allocations;
    auto t = Clock::now();
    queue.beginMidiRenderBlock(++block, kBlockFrames, engine.transportPhaseSteps(),
                               engine.bpm(), kSampleRate, engine.isPlaying());
    engine.generateAudioBuffer(pcm, kBlockFrames);
    queue.endMidiRenderBlock();
    assert(allocations == before);
    double us = std::chrono::duration<double, std::micro>(Clock::now() - t).count();
    if (engine.synthEngineSwitchDue()) engine.commitSettledSynthEngineSwitches();
    ScheduledMidiTransportEvent transport{};
    while (queue.transportQueue().tryPop(transport)) {}
    ScheduledMusicalEvent e{};
    while (queue.tryPop(e)) {
      if (e.event.type == MusicalEventType::NoteOn) {
        targets |= 1u << static_cast<unsigned>(e.event.target);
        if (e.event.target == MusicalEventTarget::Drums) drums |= 1u << e.event.channel;
      }
      if (e.event.target != MusicalEventTarget::SynthA) continue;
      assert(e.event.flags & kMusicalEventChord);
      wire.now = static_cast<uint32_t>((uint64_t(block - 1) * kBlockFrames + e.frameOffset)
                                       * 1000000 / kSampleRate);
      usb.handleMusicalEvent(e.event);
    }
    assert(!queue.droppedCount());
    return us;
  }
};

bool spectrum(Rig& r, int width, int voices) {
  Buffer buf{};
  for (int i = 0; i < width; ++i) add(buf, 0, 96, keys[i]);
  unsigned ons = r.wire.ons;
  r.start(buf);
  float pcm[window]{};
  for (int offset = 0; offset < window; offset += kBlockFrames) {
    r.render();
    std::copy_n(Lab::dry, kBlockFrames, pcm + offset);
  }
  assert(r.targets == 15 && r.drums == 0xbf);
  for (float peak : Lab::peak) assert(peak > 1e-4f);
  bool ok = true;
  std::printf("A width=%d local=%d MIDI=%u peaks:", width, voices, r.wire.ons - ons);
  for (int i = 0; i < width; ++i) {
    const double value = amplitude(pcm, keys[i]);
    std::printf(" %d=%.5f", keys[i], value);
    assert(r.wire.held[7][keys[i]]);
    ok &= (value > 0.01) == (i >= width - voices);
  }
  std::puts("");
  std::fflush(stdout);
  assert(r.wire.ons - ons == unsigned(width));
  if (Lab::bank) assert(Lab::bank->held() == std::min(voices, width));
  r.engine.stop();
  r.panicMask();
  r.silence();
  return ok;
}
// 97 BPM: one tick lasts ~142 samples. All checkpoints avoid edge blocks.
void edges(Rig& r, int voices) {
  Buffer buf{};
  for (int key : keys) add(buf, 0, key == 64 ? 48 : 96, key);
  add(buf, 36, 48, 67);  // same note while still held
  add(buf, 40, 32, 74);  // fifth onset, runtime releases oldest (60)
  const auto first = r.wire.trace.size();
  r.start(buf);
  for (int i = 0; i < 12; ++i) r.render();
  auto& packets = r.wire.trace;
  assert(packets.size() - first == 8);
  auto packet = [&](int i, MidiTest::Message type, int key) {
    auto& p = packets[first + i];
    assert(p.type == type && p.first == key && p.channel == 7);
  };
  packet(4, MidiTest::Message::Off, 67);
  packet(5, MidiTest::Message::On, 67);
  assert(packets[first + 4].micros == packets[first + 5].micros);
  packet(6, MidiTest::Message::Off, 60);
  packet(7, MidiTest::Message::On, 74);
  if (Lab::bank) assert(Lab::bank->held() == voices);
  for (int i = 12; i < 16; ++i) r.render();
  packet(8, MidiTest::Message::Off, 64);
  assert(r.wire.held[7][67] && r.wire.held[7][71] && r.wire.held[7][74]);
  if (Lab::bank) assert(Lab::bank->held() == 3);
  for (int i = 16; i < 28; ++i) r.render();
  packet(9, MidiTest::Message::Off, 74);
  packet(10, MidiTest::Message::Off, 67);
  packet(11, MidiTest::Message::Off, 71);
  r.silence();
  r.engine.stop();

  r.engine.start();
  r.queue.takePendingAllNotesOffMask();
  r.render();
  assert(r.wire.held[7][71]);
  r.engine.setSynthEngine(0, "TB303");
  r.panicMask();
  r.render();
  assert(r.engine.currentSynthEngineName(0) == std::string("TB303"));
  assert(!Lab::bank || !Lab::bank->held());
  r.engine.setSynthEngine(0, "AY");
  r.render();
  assert(r.engine.currentSynthEngineName(0) == std::string("AY"));
  for (float x : Lab::dry) assert(x == 0);
  r.gate();
  r.engine.stop();

  SDLDisplay gfx(240, 135, "Polyphony");
  gfx.begin();
  MusicalEventRouter router;
  PerformanceKeyboard keyboard(router);
  MiniAcidDisplay display(gfx, r.engine, keyboard);
  display.dismissSplash();
  r.engine.start();
  r.queue.takePendingAllNotesOffMask();
  r.render();
  assert(r.wire.held[7][71]);
  auto epoch = GlobalPanic::requested.load();
  UIEvent panic{};
  panic.event_type = GROOVEPUTER_KEY_DOWN;
  panic.key = ' ';
  panic.alt = true;
  assert(display.handleEvent(panic) && !r.engine.isPlaying());
  assert(!GlobalPanic::current(epoch));
  r.usb.panicLiveOutputs();  // offline consumer of the new epoch
  r.panicMask();
  r.silence();
  assert(r.wire.ons == r.wire.offs);
  std::printf("PASS edges + overload + AY/TB303/AY + Alt-Space, MIDI on/off=%u/%u\n",
              r.wire.ons, r.wire.offs);
}

void benchmark(Rig& r, int voices) {
  Buffer buf{};
  for (int beat = 0; beat < 4; ++beat)
    for (int key : keys) add(buf, beat * 96, 92, key);
  r.targets = r.drums = 0;
  std::fill_n(Lab::peak, 4, 0.0f);
  r.start(buf);
  // 4 bars warm-up, 12 bars timed, last block before bar 17.
  constexpr int blocks = 1704;
  std::vector<double> us;
  us.reserve(blocks);
  auto on = r.wire.ons, off = r.wire.offs;
  auto start = r.wire.trace.size();
  int clipped = 0;
  for (int i = 0; i < blocks; ++i) {
    const auto elapsed = r.render();
    if (i >= 426) us.push_back(elapsed);
    for (auto x : r.pcm) clipped += x == INT16_MAX || x == INT16_MIN;
  }
  assert(r.targets == 15 && r.drums == 0xbf && r.engine.dxLocalEnabled());
  for (float peak : Lab::peak) assert(peak > 1e-4f);
  assert(!clipped && r.wire.ons - on == 256 && r.wire.offs - off == 256);
  r.wire.silent();
  for (int i = 0; i < 64; ++i) {
    for (int k = 0; k < 4; ++k) {
      const auto& attack = r.wire.trace[start + 8 * i + k];
      const auto& release = r.wire.trace[start + 8 * i + k + 4];
      assert(attack.type == MidiTest::Message::On && attack.first == keys[k]);
      assert(release.type == MidiTest::Message::Off && release.first == keys[k]);
      assert(release.micros > attack.micros);
    }
  }
  r.engine.stop();
  std::sort(us.begin(), us.end());
  std::printf("BENCH n=%d blocks=%zu us p50=%.2f p95=%.2f p99=%.2f max=%.2f "
              "midi=256/256 alloc=0 rails=%d peaks A/B/DX/drums=%.4f/%.4f/%.4f/%.4f\n",
              voices, us.size(), us[us.size()/2], us[us.size()*95/100],
              us[us.size()*99/100], us.back(), clipped, Lab::peak[0], Lab::peak[1],
              Lab::peak[2], Lab::peak[3]);
}
}  // namespace

int main(int argc, char** argv) {
  assert(argc == 2);
  SD.setRoot(std::filesystem::current_path());
  GroovePuterPlatform::clearMaterialPublication("poly", 0);
  PatternPagingService::setProjectName("poly");
  Rig r;
  assert(allocations > 0);  // positive control for the heap probe
  if (std::string(argv[1]) == "--red") {
    if (spectrum(r, 4, 4)) return 0;
    std::fprintf(stderr, "FAIL: requested four simultaneous local fundamentals\n");
    return 1;
  }
  const int voices = std::atoi(argv[1]);
  Lab::AyBank<3> three;
  Lab::AyBank<4> four;
  if (voices == 3) Lab::bank = &three;
  else if (voices == 4) Lab::bank = &four;
  else assert(voices == 1);
  std::printf("Host bytes AY=%zu bank3=%zu bank4=%zu\n", sizeof(AySynthVoice),
              sizeof(three), sizeof(four));
  // Force the existing owner's explicit Retrigger, in addition to the two
  // overlapping attacks in the integrated trace. AY must restart its attack.
  if (Lab::bank) {
    PhraseRuntime::RuntimeSynthPlaybackState state;
    PhraseRuntime::RuntimeSynthEvent e{};
    e.note = 67;
    e.durationSubticks = 1000;
    Lab::bank->apply(state.acceptChordOnset(e, 0).values[0]);
    float peak = 0;
    for (int i = 0; i < 512; ++i) peak = std::max(peak, std::abs(Lab::bank->process()));
    assert(peak > 0.04f);
    Lab::bank->apply(state.acceptRetrigger(e).values[0]);
    assert(Lab::bank->held() == 1 && std::abs(Lab::bank->process()) < peak * 0.1f);
    Lab::bank->apply(state.hardBarrier().values[0]);
    assert(!Lab::bank->held());
    Lab::bank->clear();
  }
  assert(spectrum(r, 4, voices));
  assert(spectrum(r, 3, voices));
  edges(r, voices);
  benchmark(r, voices);
}
