#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include "src/audio/drum_worker.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"

SerialMock Serial;
SDMock SD;

namespace {
using GroovePuterOutput::Mode;
using GroovePuterOutput::Track;

// Both 606 lanes use the same metal bank. Triggering either lane must leave
// the other silent, and playing both must not advance the bank a second time.
void independent606() {
  TR606DrumSynthVoice kit(kSampleRate);
  for (bool oldLane : {true, false}) {
    kit.reset();
    if (oldLane) kit.triggerRim(true, 100);
    else kit.triggerCymbal(true, 100);
    float energy = 0;
    for (int i = 0; i < 1024; ++i) {
      kit.beginSample();
      const float legacy = kit.processRim(), perc = kit.processCymbal();
      assert((oldLane ? perc : legacy) == 0);
      energy += std::abs(oldLane ? legacy : perc);
    }
    assert(energy > 1);
  }
  kit.reset();
  kit.triggerRim(true, 100);
  kit.triggerCymbal(true, 100);
  for (int i = 0; i < 1024; ++i) {
    kit.beginSample();
    assert(kit.processRim() == kit.processCymbal());
  }
}

template<class Voice>
void resetSilencesCymbal() {
  Voice kit(kSampleRate);
  kit.triggerCymbal(true, 100);
  for (int i = 0; i < 64; ++i) {
    kit.beginSample();
    assert(std::isfinite(kit.processPerc2()));
  }
  kit.reset();
  for (int i = 0; i < 64; ++i) {
    kit.beginSample();
    assert(kit.processPerc2() == 0.0f);
  }
}

void patternReplacement() {
  MiniAcid engine(kSampleRate, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setDrumPatternIndex(0);
  auto& drums = engine.sceneManager().currentScene().drumBanks[0].patterns[0];
  drums = {};
  drums.setCymbalMask(0xffff);
  drums.setRimChoiceMask(0xffff);
  engine.toggleDrumStep(HIGH_TOM, 0);
  assert(drums.voices[HIGH_TOM].steps[0].hit && drums.voices[HIGH_TOM].steps[0].isCymbal());
  PatternGenerator::generateRandomDrumPattern(drums);
  assert(!drums.cymbalMask() && !drums.rimChoiceMask());
}

struct Take {
  std::vector<int16_t> pcm;
  std::vector<int> events;
  bool audible() const {
    return std::any_of(pcm.begin(), pcm.end(), [](int v) { return std::abs(v) > 10; });
  }
};

enum class Scenario { Normal, Muted, ZeroGain, EditRoll, HoldMute, Unmute };

Take render(const char* kit, bool cymbal, Mode output = Mode::Layer,
            RenderMode mode = RenderMode::Serial, Scenario scenario = Scenario::Normal) {
#ifdef GROOVEPUTER_DUAL_HOST
  DrumWorker worker;
#endif
  MiniAcid engine(kSampleRate, nullptr);
  engine.init();
#ifdef GROOVEPUTER_DUAL_HOST
  if (mode == RenderMode::Dual) {
    assert(worker.begin());
    engine.attachDrumWorker(worker);
  }
#endif
  assert(engine.setRenderMode(mode));
  engine.setSongMode(false);
  engine.setBpm(120);
  engine.setDrumEngine(kit);
  assert(engine.currentDrumEngineName() == kit);
  engine.setDrumPatternIndex(0);
  constexpr int track = 2 + HIGH_TOM;
  for (int i = 0; i <= 10; ++i) engine.setTrackMuted(i, i != track || scenario == Scenario::Muted);
  engine.setTrackVolume(VoiceId::DrumTomH, scenario == Scenario::ZeroGain ? 0.f : 0.8f);
  auto& drums = engine.sceneManager().currentScene().drumBanks[0].patterns[0];
  drums = {};
  auto& steps = drums.voices[HIGH_TOM].steps;
  const bool testTail = scenario == Scenario::HoldMute || scenario == Scenario::Unmute;
  for (int i = 0; i < (testTail ? 1 : 4); ++i) {
    auto& step = steps[i];
    step.hit = true;
    step.accent = i % 2;
    step.velocity = 91;
    step.fx = i == 0 ? DRUM_FX_ROLL : i == 1 ? DRUM_FX_FLAM :
              i == 2 ? DRUM_FX_RETRIG : DRUM_FX_NONE;
    step.fxParam = i == 0 ? 4 : 2;
    step.setCymbal(cymbal && i != 3);
  }
  assert(GroovePuterOutput::setMode(Track::Drums, output));
  MusicalEventQueue queue;
  queue.setPhaseReader([](void* p) { return static_cast<MiniAcid*>(p)->transportPhaseSteps(); }, &engine);
  engine.setPatternEventQueue(&queue);
  engine.start();
  Take result;
  unsigned sent = 0;
  for (int block = 1; block <= 24; ++block) {
    // Editing the grid after the onset must not retune a pending roll.
    if (scenario == Scenario::EditRoll && block == 2) steps[0].setCymbal(false);
    if (testTail && block == 2) engine.setTrackMuted(track, true);
    if (scenario == Scenario::Unmute && block == 9) engine.setTrackMuted(track, false);
    int16_t samples[512]{};
    queue.beginMidiRenderBlock(block, 512, engine.transportPhaseSteps(), 120, kSampleRate, true, false);
    engine.generateAudioBuffer(samples, 512);
    queue.endMidiRenderBlock();
    result.pcm.insert(result.pcm.end(), samples, samples + 512);
    sent += engine.perfStats.renderParts[DspTiming::ParallelFrames];
    ScheduledMusicalEvent message;
    while (queue.tryPop(message)) {
      const auto& event = message.event;
      if (event.target != MusicalEventTarget::Drums || event.type != MusicalEventType::NoteOn) continue;
      assert(event.channel == HIGH_TOM);
      result.events.push_back((block * 512 + message.frameOffset) * 128 + event.velocity);
    }
  }
  assert((mode == RenderMode::Dual) == (sent > 0));
  assert(!queue.droppedCount());
  engine.pauseTransport();
  engine.setPatternEventQueue(nullptr);
  GroovePuterOutput::restoreLegacyCompatibility(Track::Drums);
  return result;
}
}  // namespace

int main() {
  independent606();
  patternReplacement();
  resetSilencesCymbal<TR808DrumSynthVoice>();
  resetSilencesCymbal<TR909DrumSynthVoice>();
  resetSilencesCymbal<TR606DrumSynthVoice>();
  resetSilencesCymbal<CR78DrumSynthVoice>();
  resetSilencesCymbal<KPR77DrumSynthVoice>();
  resetSilencesCymbal<SP12DrumSynthVoice>();
  for (const char* kit : {"808", "909", "606", "CR78", "KPR77", "SP12"}) {
    const auto tom = render(kit, false), cym = render(kit, true);
    assert(tom.events.size() == 4 + 2 + 3 + 1 && cym.events == tom.events);
    assert(cym.audible() && tom.audible() && cym.pcm != tom.pcm);
    assert(std::any_of(cym.pcm.begin(), cym.pcm.begin() + 512, [](int v) { return std::abs(v) > 10; }));
    const auto detail = render(kit, true, Mode::Layer, RenderMode::Detail);
    assert(detail.events == cym.events && detail.pcm == cym.pcm);
#ifdef GROOVEPUTER_DUAL_HOST
    const auto dual = render(kit, true, Mode::Layer, RenderMode::Dual);
    assert(dual.events == cym.events && dual.pcm == cym.pcm);
#endif
  }
  const auto layered = render("909", true);
  const auto midi = render("909", true, Mode::Midi);
  assert(!midi.audible() && midi.events == layered.events);
  const auto local = render("909", true, Mode::Internal);
  assert(local.pcm == layered.pcm && local.events.empty());
  auto scenario = [](Scenario s) { return render("909", true, Mode::Layer, RenderMode::Serial, s); };
  const auto muted = scenario(Scenario::Muted);
  assert(!muted.audible() && muted.events.empty());
  const auto quiet = scenario(Scenario::ZeroGain);
  assert(!quiet.audible() && quiet.events == layered.events);
  const auto edited = scenario(Scenario::EditRoll);
  assert(edited.pcm == layered.pcm && edited.events == layered.events);
  const auto held = scenario(Scenario::HoldMute), released = scenario(Scenario::Unmute);
  assert(held.events.size() == 1 && held.events == released.events);
  assert(held.pcm == released.pcm);
  std::puts("PERC 2 timbre, kit tails, repeat routing, gain, mute and render modes PASS");
}
