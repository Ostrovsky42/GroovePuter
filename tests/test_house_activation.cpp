#include "legacy_generation_fixture.h"
#include "src/audio/pattern_paging.h"
#include <algorithm>
#include <fstream>
#include "src/state/slot_content_token.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>
#include "src/dsp/miniacid_engine.h"
#include "platform_sdl/scene_storage_sdl.h"
#include "src/generation/migration/quantized_generation_commit.h"
SerialMock Serial;
SDMock SD;
using namespace GroovePuterRhythm;
using Clock = std::chrono::steady_clock;
void assertRuntimeMatches(MiniAcid& engine, int voice) {
  const auto beforeRefresh = engine.activePatternRuntimeEvents(voice);
  const auto& scene = engine.sceneManager().currentScene();
  const auto bank = engine.current303BankIndex(voice);
  const auto slot = engine.current303PatternIndex(voice);
  const auto& pattern = voice == 0 ? scene.synthABanks[bank].patterns[slot]
                                   : scene.synthBBanks[bank].patterns[slot];
  PhraseRuntime::PatternProjectionSettings settings{};
  settings.synthIndex = voice;
  settings.gateLengthRatio = engine.genreManager().getGrooveRecipe().gateLengthRatio;
  settings.swingPercent = std::clamp(static_cast<int>(scene.feel.swingPct), 50, 75);
  const auto id = voice == 0 ? VoiceId::SynthA : VoiceId::SynthB;
  settings.swingEnabled = (scene.feel.swingMask & (1u << static_cast<int>(id))) != 0;
  PhraseRuntime::RuntimePatternEventBank expected{};
  assert(expected.refresh(voice, bank, slot, pattern, settings) ==
         PhraseRuntime::PatternBankRefreshStatus::Ready);
  const auto& afterRefresh = expected.select(voice, bank, slot);
  assert(beforeRefresh.count == afterRefresh.count);
  assert(beforeRefresh.onsetMask == afterRefresh.onsetMask);
  for (unsigned i = 0; i < beforeRefresh.count; ++i) {
    const auto& a = beforeRefresh.events[i];
    const auto& b = afterRefresh.events[i];
    assert(a.startTick == b.startTick && a.durationSubticks == b.durationSubticks);
    assert(a.note == b.note && a.velocity == b.velocity);
    assert(a.probability == b.probability && a.flags == b.flags);
    assert(a.fx == b.fx && a.fxParam == b.fxParam);
  }
}

int main(int argc, char** argv) {
  const bool electro = argc > 1 && !strcmp(argv[1], "electro");
  const int next = electro ? 2 : 1;
  const bool playing = argc == next;
  assert(playing || (argc == next + 1 && !strcmp(argv[next], "stop")));
  const auto mode = electro ? GenerativeMode::Electro : GenerativeMode::House;
  std::ofstream out(electro ? (playing ? "electro-play.events" : "electro-stop.events")
                            : (playing ? "play.events" : "stop.events"));
  assert(out.good());
  SceneStorageSdl storage;
  MiniAcid e(44100, &storage);
  assert(PatternPagingService::setProjectName(electro ? "electro-play" : "house-play"));
  assert(PatternPagingService::clearProjectPages());
  e.init();
  e.setSongMode(false);
  e.setBpm(128);
  e.modeManager().setGenerationSeed(123456);
  auto& scene = e.sceneManager().currentScene();
  scene.feel.patternBars = 1;
  scene.generatorParams.scale = MINOR;
  scene.genre = {};
  scene.genre.generativeMode = static_cast<uint8_t>(mode);
  scene.genre.rhythmSelectionMode = static_cast<uint8_t>(RhythmSelectionMode::Auto);
  e.genreManager().setGenerativeMode(mode);
  e.genreManager().setRecipe(0);
  scene.genre.recipe = 0;
  assert(regenerateWithQuantizedCommit(e, scene.genre, e.grooveboxMode(), false, 128) ==
         QuantizedGenerationResult::CommittedNow);
  for (int v : {0,1}) assertRuntimeMatches(e,v);
  int16_t block[64]{};
  std::vector<double> micros;
  if (playing) e.start();
  for (int i = 0; i < 100; ++i) {
    int remaining = 1500;
    while (playing && e.transportPhaseSteps() < 8) {
      assert(--remaining > 0);
      e.generateAudioBuffer(block,64);
    }
    auto request = scene.genre;
    request.recipe = i % 2 ? (electro ? 26 : 22) : 0;
    request.harmonicAuto = false;
    request.harmonicStrategy = (i / 2) % 2;
    GroovePuterState::setGenerationLevel((i / 4) % 2 ?
        RealizationLevel::P3Transformation : RealizationLevel::P2Variation);
    const auto a = e.activePatternRuntimeEvents(0);
    const auto b = e.activePatternRuntimeEvents(1);
    const auto start = Clock::now();
    const auto result = regenerateWithQuantizedCommit(e, request, e.grooveboxMode(), false, 128);
    micros.push_back(std::chrono::duration<double,std::micro>(Clock::now()-start).count());
    assert(result == (playing ? QuantizedGenerationResult::PendingNextBar :
                                QuantizedGenerationResult::CommittedNow));
    while (quantizedGenerationStatus() == QuantizedGenerationStatus::PendingNextBar) {
      assert(--remaining > 0);
      assert(!memcmp(&a,&e.activePatternRuntimeEvents(0),sizeof a));
      assert(!memcmp(&b,&e.activePatternRuntimeEvents(1),sizeof b));
      e.generateAudioBuffer(block,64);
    }
    if (playing) assert(quantizedGenerationStatus() == QuantizedGenerationStatus::Activated);
    assert(e.transportPhaseSteps() < 0.06f);
    assert(scene.genre.generativeMode == static_cast<uint8_t>(mode));
    assert(scene.genre.recipe == request.recipe);
    out << i << ' ' << GroovePuterMaterial::slotContentToken(scene,0);
    for (int v : {0,1}) {
      assertRuntimeMatches(e,v);
      const auto& part = e.activePatternRuntimeEvents(v);
      out << ' ' << +part.count;
      for (unsigned j=0; j<part.count; ++j) {
        const auto& ev = part.events[j];
        out << ' ' << ev.startTick << ' ' << ev.durationSubticks << ' ' << +ev.note
            << ' ' << +ev.velocity << ' ' << +ev.flags << ' ' << +ev.probability
            << ' ' << +ev.fx << ' ' << +ev.fxParam;
      }
    }
    out << '\n';
  }
  out.close();
  assert(out.good());
  if (playing) e.stop();
  std::sort(micros.begin(),micros.end());
  printf("100 %s activations, preparation us p50 %.1f p95 %.1f max %.1f\n",
         playing ? "PLAY" : "STOP", micros[49], micros[94], micros.back());
}
