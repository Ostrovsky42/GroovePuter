// The same keyboard, observer, router, projection and render calls as PERFORM.
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <algorithm>
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/input/internal_synth_output.h"
#include "src/input/looper.h"
#include "src/input/performance_keyboard.h"
#include "src/output/output_ownership.h"
#include "src/dsp/miniacid_engine.h"

SerialMock Serial;
SDMock SD;
static uint32_t now;
static uint32_t clockNow() { return now; }

static int peak(MiniAcid& engine) {
  int16_t buffer[512]{};
  int result = 0;
  for (int i = 0; i < 5; ++i) {
    engine.generateAudioBuffer(buffer, 512);
    for (int x : buffer) result = std::max(result, std::abs(x));
  }
  return result;
}

int main() {
  using namespace GroovePuterLooper;
  using namespace GroovePuterOutput;
  SD.setRoot(std::filesystem::current_path());
  PatternPagingService::setProjectName("loop_pcm");
  for (auto target : {MusicalEventTarget::Dx, MusicalEventTarget::SynthA,
                      MusicalEventTarget::SynthB, MusicalEventTarget::Drums}) {
    SceneStorageSdl storage;
    storage.setCurrentSceneName("default");
    MiniAcid engine(44100.0f, &storage);
    engine.init();
    engine.setSongMode(false);
    AudioMutationGate gate;
    InternalSynthOutput sink(engine, gate);
    MusicalEventRouter router;
    assert(router.addSink(sink));
    PerformanceKeyboard keys(router);
    keys.setTarget(target);
    Track track{};
    if (trackForTarget(target, track)) setMode(track, Mode::Internal);
    else engine.setDxLocalEnabled(true);
    ResponsePlayer player;
    player.setRouter(&router);
    Looper loop;
    loop.setNowFunction(clockNow);
    loop.setPlayer(&player);
    keys.setInputObserver(&loop);
    assert(loop.setTarget(target));
    loop.setBars(1);
    now = 0;
    loop.service(now, nullptr, 120);
    loop.recDub();
    assert(keys.keyDown('a'));
    const auto live = peak(engine);
    std::fprintf(stderr, "target %d live peak %d\n", int(target), live);
    assert(live > 20);
    assert(loop.noteCount() == 1);
    now = 250000;
    assert(keys.keyUp('a'));
    for (int i = 0; i < 33; ++i) peak(engine);
    assert(loop.service(now = 2000000, nullptr, 120));
    const auto heard = peak(engine);
    std::fprintf(stderr, "target %d replay peak %d\n", int(target), heard);
    assert(heard > 20 && loop.state() == Looper::State::Play);
    loop.recDub();
    now += 375000;
    assert(keys.keyDown('s'));
    now += 125000;
    assert(keys.keyUp('s'));
    loop.recDub();
    assert(loop.noteCount() == 2);
    assert(loop.undo() == Looper::Result::Done && loop.noteCount() == 1);
    loop.panicStop();
    assert(!player.active());
  }
}
