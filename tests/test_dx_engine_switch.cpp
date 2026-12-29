#include <cassert>
#include <cmath>
#include <cstdio>
#include "src/audio/audio_config.h"
#include "src/dsp/miniacid_engine.h"
#include "src/input/musical_event_queue.h"

SerialMock Serial;
SDMock SD;

int main() {
  MusicalEventQueue queue;
  MiniAcid engine(kSampleRate, nullptr);
  engine.init();
  engine.setSongMode(false);
  engine.setBpm(97);
  const auto types = engine.getAvailableSynthEngines();
  // A name alone is insufficient. Check that every engine can sound on its
  // own, with no drums or other parts masking a missing oscillator.
  for (const auto& type : types) {
    SwappableSynthVoice voice(kSampleRate, SynthEngineType::TB303);
    voice.setEngineName(type);
    for (unsigned i = 0; i < kBlockFrames; ++i) voice.process();
    voice.commitSwitch();
    assert(type == voice.getEngineName());
    voice.startNote(220.0f, false, false, 105);
    bool audible = false;
    for (int i = 0; i < 2048; ++i) {
      const float sample = voice.process();
      assert(std::isfinite(sample));
      audible |= std::fabs(sample) > 0.001f;
    }
    assert(audible);
  }

  auto& scene = engine.sceneManager().currentScene();
  for (int part = 0; part < 2; ++part) {
    auto& pattern = (part ? scene.synthBBanks : scene.synthABanks)[0].patterns[0];
    pattern = SynthPattern{};
    for (int i = 0; i < 16; ++i) pattern.steps[i].note = 40 + part * 12 + i % 3;
    engine.set303PatternIndex(part, 0);
    assert(engine.refreshPatternRuntimeEvents(part, 0, 0));
  }
  auto& kit = scene.drumBanks[0].patterns[0];
  kit = DrumPatternSet{};
  for (int i = 0; i < 16; ++i) {
    kit.voices[0].steps[i].hit = (i % 4) == 0;
    kit.voices[2].steps[i].hit = true;
    scene.dx.patterns[0].steps[i] = DxStep{67, 92, 18};
  }
  engine.setDrumPatternIndex(0);
  engine.setDxLocalEnabled(true);
  queue.setPhaseReader([](void* context) {
    return static_cast<MiniAcid*>(context)->transportPhaseSteps();
  }, &engine);
  engine.setPatternEventQueue(&queue);
  engine.start();

  uint32_t block = 0;
  int16_t pcm[kBlockFrames];
  auto render = [&] {
    queue.beginMidiRenderBlock(++block, kBlockFrames, engine.transportPhaseSteps(),
                               engine.bpm(), kSampleRate, true);
    engine.generateAudioBuffer(pcm, kBlockFrames);
    queue.endMidiRenderBlock();
    if (engine.synthEngineSwitchDue()) engine.commitSettledSynthEngineSwitches();
    assert(!engine.synthEngineSwitchDue());
    ScheduledMidiTransportEvent transport{};
    while (queue.transportQueue().tryPop(transport)) {}
    unsigned attacks = 0;
    ScheduledMusicalEvent note{};
    while (queue.tryPop(note)) {
      if (note.event.type == MusicalEventType::NoteOn)
        attacks |= 1u << static_cast<unsigned>(note.event.target);
    }
    return attacks;
  };

  // Exercise both directions of every switch while the other three parts
  // keep playing. Eight blocks at 97 BPM span at least one sixteenth note.
  int switches = 0;
  for (int part = 0; part < 2; ++part) {
    for (const auto& from : types) {
      for (const auto& to : types) {
        if (from == to) continue;
        engine.setSynthEngine(part, from);
        render();
        assert(engine.currentSynthEngineName(part) == from);
        engine.setSynthEngine(part, to);
        unsigned attacks = 0;
        for (int i = 0; i < 8; ++i) attacks |= render();
        assert(engine.currentSynthEngineName(part) == to);
        assert(engine.isPlaying() && engine.dxLocalEnabled());
        assert(attacks == 0x0f);
        ++switches;
      }
    }
  }
  assert(queue.droppedCount() == 0);
  std::printf("%zu engines audible, %d directed A/B switches with DX + drums at 97 BPM passed\n",
              types.size(), switches);
}
