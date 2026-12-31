// Host-only. Only generated data are single-key timing probes.
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <filesystem>
#include "platform_sdl/scene_storage_sdl.h"
#include "src/audio/pattern_paging.h"
#include "src/input/internal_synth_output.h"
#include "src/input/looper.h"
#include "src/input/performance_input_fanout.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/project_transport_timeline.h"
#include "src/input/looper_project.h"

SerialMock Serial;
SDMock SD;
using namespace GroovePuterLooper;
using namespace GroovePuterUndo;
using namespace GroovePuterMidi;
static uint32_t now;
static uint32_t clockNow() { return now; }
static auto guard = [](auto apply) { apply(); }; // single-threaded SDL runner

#include "history.h"
using Result = History::Result;

struct Rig {
    MusicalEventRouter router;
    PerformanceKeyboard keys{router};
    Looper loop;
    History history;
    PerformanceInputFanout fanout;
    uint32_t sequence = 0;
    uint32_t tick = 0;
    Rig() {
        now = 0;
        keys.setTarget(MusicalEventTarget::Dx);
        loop.setNowFunction(clockNow);
        fanout.set(&loop, &history);
        keys.setInputObserver(&fanout);
    }
    // Drive the project's actual timeline and pass the same view to both observers.
    void block(bool playing) {
        auto& timeline = projectTransportTimeline();
        timeline.publishBlock(++sequence, 128, (tick % 96) / 6.0f, 97, 44100, playing);
        auto snap = timeline.snapshot();
        assert(snap.valid && !snap.readMissed);
        TransportView view{snap.playing, snap.transportEpoch, snap.blockSequence,
                           snap.absoluteSteps(), snap.bpm()};
        now += LoopClock::sixteenthFor(97) / 6;
        loop.service(now, &view, 97);
        history.service(&view);
        keys.service(now);
    }
    void advanceTo(uint32_t end) {
        while (tick < end) { ++tick; block(true); }
    }
    void start() { tick = 0; block(true); }
    void stop() { block(false); }
};

static void checkProbe(const TakeBuffer& out) {
    assert(out.count == 2 && out.lengthTicks == 768);
    assert(out.events[0].startTick == 0 && out.events[0].durationSubticks == 4 * 64);
    assert(out.events[1].startTick == 380 && out.events[1].durationSubticks == 3 * 64);
    for (int i = 0; i < 2; ++i)
        assert(out.events[i].note == 36 && out.events[i].velocity == 100);
}

static void saveAndReload(MiniAcid& engine) {
    Rig r;
    AudioMutationGate gate;
    InternalSynthOutput sink(engine, gate);
    assert(r.router.addSink(sink));
    engine.setDxLocalEnabled(true);
    // An existing take (and its layer Undo) must survive a retrospective capture.
    assert(r.loop.recDub() == Looper::Result::Done);
    assert(r.keys.keyDown('a'));
    now += 125000;
    assert(r.keys.keyUp('a'));
    r.loop.panicStop();
    assert(r.loop.noteCount() == 1);
    const auto keep = r.loop.layer();
    const auto wasUndoable = r.loop.canUndo();
    r.start();
    r.advanceTo(2);
    assert(r.keys.keyDown('a'));
    r.advanceTo(5);
    assert(r.keys.keyUp('a')); // old
    r.advanceTo(94);
    assert(r.keys.keyDown('a')); // crosses left cut at tick 96
    int peak = 0;
    int16_t pcm[512]{};
    for (int i = 0; i < 5; ++i) {
        engine.generateAudioBuffer(pcm, 512);
        for (int sample : pcm) peak = std::max(peak, std::abs(sample));
    }
    std::printf("live DX PCM peak=%d\n", peak);
    assert(peak > 20);
    r.advanceTo(100);
    assert(r.keys.keyUp('a'));
    r.advanceTo(191);
    assert(r.keys.keyDown('a'));
    r.advanceTo(194);
    assert(r.keys.keyUp('a'));
    r.advanceTo(288);
    r.stop();
    TakeBuffer preview;
    assert(r.history.preview(preview) == Result::Ready);
    checkProbe(preview);
    auto& scene = engine.sceneManager().currentScene();
    assert(scene.dx.selected == 0 && !scene.dxMelodies.slots[1]);
    scene.dx.patterns[1].steps[10].note = 51;
    scene.dx.patterns[2].steps[12].gate = 7; // muted but deliberately edited
    scene.songs[1].positions[127].dx = 4;
    scene.dxMelodies.slots[4] = std::make_shared<TakeBuffer>(preview); // disabled
    scene.dxMelodies.enabled |= 1u << 5;
    assert(r.history.freeSlot(engine) == 6);
    scene.dx.patterns[6].steps[0].note = 50; // occupied after preview
    assert(r.history.save(engine, 6, guard) != Result::Saved);
    assert(!scene.dxMelodies.slots[6] && scene.dx.selected == 0);
    assert(r.history.freeSlot(engine) == 7);
    undoOwner().clear();
    assert(r.history.save(engine, 7, guard) == Result::Saved);
    assert(scene.dx.selected == 7 && scene.dxMelodyActive());
    checkProbe(*scene.dxMelodies.active(7));
    assert(scene.dx.patterns[6].steps[0].note == 50 && scene.dx.patterns[1].steps[10].note == 51);
    assert(RuntimePhraseEdit::same(*scene.dxMelodies.slots[4], preview));
    assert(std::memcmp(&keep, &r.loop.layer(), sizeof keep) == 0 && wasUndoable == r.loop.canUndo());
    assert(undoOwner().undoDepth() == 1);
    assert(toggleDxMelodyUndo(scene, guard) == UndoResult::Restored);
    assert(!scene.dxMelodyActive() && !scene.dxMelodies.slots[7]);
    assert(toggleDxMelodyUndo(scene, guard) == UndoResult::Restored);
    checkProbe(*scene.dxMelodies.active(7));
    for (int i = 8; i < 16; ++i) scene.dx.patterns[i].steps[0].velocity = 80;
    // The old selection is free only if it carries no material.
    scene.dx.patterns[0].steps[0].note = 53;
    assert(r.history.freeSlot(engine) == -1);
    assert(r.history.save(engine, 7, guard) != Result::Saved);
    assert(undoOwner().undoDepth() == 1);
    scene.dxMelodies.enabled &= ~(1u << 5); // remove intentionally inconsistent fixture
    assert(engine.saveSceneAs("retro"));
    assert(engine.loadSceneByName("retro"));
    assert(r.history.preview(preview) != Result::Ready); // same-name reload
    assert(scene.dxMelodies.active(7));
    checkProbe(*scene.dxMelodies.active(7));
    assert(scene.dx.patterns[1].steps[10].note == 51);
    std::puts("PASS timing, observation, occupied slots, persistent DX Undo/Redo, Save/Load");
}

static void limits(MiniAcid& engine) {
    Rig r;
    TakeBuffer out{};
    assert(engine.createNewSceneWithName("limits"));
    auto& scene = engine.sceneManager().currentScene();
    r.start();
    for (int i = 0; i < 65; ++i) {
        r.advanceTo(i * 2);
        assert(r.keys.keyDown('a'));
        r.advanceTo(i * 2 + 1);
        assert(r.keys.keyUp('a'));
    }
    assert(r.history.preview(out) == Result::Busy);
    r.stop();
    assert(r.history.preview(out) == Result::Overflow && !out.count);
    assert(r.history.save(engine, 1, guard) == Result::Overflow);
    assert(!scene.dxMelodies.slots[1] && !undoOwner().hasUndo());
    // Twenty minutes at 97 BPM must not fill a permanent session log.
    r.start();
    for (unsigned i = 0; i < 480; ++i) {
        r.advanceTo(i * 96 + 13);
        assert(r.keys.keyDown('a'));
        r.advanceTo(i * 96 + 20);
        assert(r.keys.keyUp('a'));
    }
    r.advanceTo(480 * 96);
    r.stop();
    assert(r.history.preview(out) == Result::Ready && out.count == 2);
    assert(out.events[0].startTick == 52 && out.events[1].startTick == 436);
    assert(out.events[0].durationSubticks == 448 && out.events[1].durationSubticks == 448);
    // A tap shorter than one source tick survives at the minimum looper gate.
    r.start();
    assert(r.keys.keyDown('a'));
    assert(r.keys.keyUp('a'));
    r.stop();
    assert(r.history.preview(out) == Result::Ready && out.count == 1);
    assert(out.events[0].startTick == 0 && out.events[0].durationSubticks == 64);
    r.start();
    r.history.service(nullptr);
    assert(r.keys.keyDown('a'));
    r.advanceTo(6);
    assert(r.keys.keyUp('a'));
    r.stop();
    assert(r.history.preview(out) != Result::Ready && out.count == 0);
    // Early stop with a held key ends the copy only. No input event is emitted.
    r.start();
    r.advanceTo(3);
    assert(r.keys.keyDown('a'));
    r.advanceTo(5);
    r.stop();
    assert(r.history.preview(out) == Result::Ready && out.count == 1);
    assert(out.events[0].startTick == 12 && out.events[0].durationSubticks == 128);
    assert(r.keys.keyUp('a'));
    assert(engine.saveSceneAs("renamed"));
    assert(r.history.preview(out) == Result::Stale);
    assert(r.history.save(engine, 1, guard) != Result::Saved);
    r.start();
    assert(r.keys.keyDown('a'));
    r.advanceTo(7);
    r.keys.panic();
    r.advanceTo(15);
    r.stop();
    assert(r.history.preview(out) == Result::Ready && out.count == 1);
    assert(out.events[0].durationSubticks == 448);
    // Occupation at the last possible moment, inside the guard.
    const auto dest = r.history.freeSlot(engine);
    assert(dest > 0);
    assert(r.history.save(engine, dest, [&](auto apply) {
        scene.songs[0].positions[0].dx = dest + 1;
        apply();
    }) != Result::Saved);
    assert(!scene.dxMelodies.slots[dest] && !undoOwner().hasUndo());
    scene.songs[0].positions[0].dx = 0;
    assert(r.history.save(engine, dest, [&](auto apply) {
        r.start(); // PLAY after preparation invalidates the stopped snapshot
        apply();
    }) != Result::Saved);
    assert(!scene.dxMelodies.slots[dest] && !undoOwner().hasUndo());
    assert(r.keys.keyDown('a'));
    r.advanceTo(5);
    assert(r.keys.keyUp('a'));
    r.stop();
    assert(r.history.preview(out) == Result::Ready);
    assert(engine.createNewSceneWithName("cutoff"));
    assert(r.history.preview(out) == Result::Stale && !out.count);
    assert(r.history.save(engine, dest, guard) != Result::Saved);
    assert(!scene.dxMelodies.slots[dest]);
    r.start();
    r.keys.setTarget(MusicalEventTarget::SynthA);
    assert(r.keys.keyDown('a'));
    r.advanceTo(5);
    assert(r.keys.keyUp('a'));
    r.stop();
    assert(r.history.preview(out) == Result::Empty);
    r.start();
    r.keys.setTarget(MusicalEventTarget::Dx);
    r.keys.setVoiceMode(PerformanceVoiceMode::Poly);
    assert(r.keys.keyDown('a'));
    r.advanceTo(5);
    assert(r.keys.keyUp('a'));
    r.stop();
    assert(r.history.preview(out) == Result::Unsupported);
    std::puts("PASS overflow, 480 bars, held note, Panic, changed slot, new project, Save As, routes");
}

// This host-only probe counts scalar C++ allocations (including the standard
// nothrow form) in the timed window, never in firmware.
namespace allocation {
    bool enabled = false;
    size_t calls = 0, bytes = 0, failAt = 0;
    void begin(size_t fail = 0) { calls = bytes = 0; failAt = fail; enabled = true; }
    void end() { enabled = false; }
}
void* operator new(std::size_t size) {
    if (allocation::enabled) {
        allocation::bytes += size;
        if (++allocation::calls == allocation::failAt) throw std::bad_alloc();
    }
    if (auto* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using Clock = std::chrono::steady_clock;
static double elapsedNs(Clock::time_point start, int passes) {
    return std::chrono::duration<double, std::nano>(Clock::now() - start).count() / passes;
}

static void measure(MiniAcid& engine) {
    Rig r;
    constexpr unsigned passes = 300000;
    auto run = [&](bool enabled) {
        r.fanout.set(&r.loop, enabled ? &r.history : nullptr);
        TransportView view{true, 1, 1, 0, 97.0};
        MusicalEvent edge{MusicalEventType::NoteOn, MusicalEventSource::PerformanceKeyboard,
                          MusicalEventTarget::Dx, 0, 36, 100};
        const auto start = Clock::now();
        allocation::begin();
        for (unsigned i = 0; i < passes; ++i) {
            view.blockSequence++;
            view.steps = i / 3.0;
            now += 51546;
            r.loop.service(now, &view, 97);
            if (enabled) r.history.service(&view);
            edge.type = i % 2 ? MusicalEventType::NoteOff : MusicalEventType::NoteOn;
            r.fanout.onPerformanceOutput(edge);
        }
        allocation::end();
        const auto ns = elapsedNs(start, passes);
        assert(!allocation::calls);
        view.playing = false;
        r.loop.service(now, &view, 97);
        if (enabled) r.history.service(&view);
        return ns;
    };
    const auto before = run(false);
    const auto after = run(true);
    TakeBuffer out;
    const auto begin = Clock::now();
    allocation::begin();
    for (int i = 0; i < 5000; ++i) {
        assert(r.history.preview(out) == Result::Ready && out.count == 48);
    }
    allocation::end();
    assert(!allocation::calls);
    const auto previewNs = elapsedNs(begin, 5000);
    auto& scene = engine.sceneManager().currentScene();
    const auto old = scene.dx.selected;
    const int dest = r.history.freeSlot(engine);
    assert(dest >= 0);
    for (int fail : {1, 2, 3}) {
        allocation::begin(fail);
        const auto status = r.history.save(engine, dest, guard);
        allocation::end();
        assert(status != Result::Saved && !scene.dxMelodies.slots[dest]);
        assert(old == scene.dx.selected && !undoOwner().hasUndo());
    }
    const auto startSave = Clock::now();
    allocation::begin();
    const auto status = r.history.save(engine, dest, guard);
    allocation::end();
    const auto saveNs = elapsedNs(startSave, 1);
    assert(status == Result::Saved && scene.dxMelodies.active(dest)->count == 48);
    std::printf("host bytes: Looper=%zu History=%zu fanout=%zu LoopLayer=%zu TakeBuffer=%zu receipt=%zu\n",
                sizeof(Looper), sizeof(History), sizeof(PerformanceInputFanout), sizeof(LoopLayer),
                sizeof(TakeBuffer), sizeof(DxMelodyUndoPayload));
    std::printf("service+edge n=%u: baseline=%.1f ns with_history=%.1f ns; 48-note preview n=5000: %.1f ns; new=0\n",
                passes, before, after, previewNs);
    std::printf("save to RAM n=1: %.1f ns; scalar new calls=%zu bytes=%zu; three allocation faults: PASS\n",
                saveNs, allocation::calls, allocation::bytes);
}

int main(int argc, char** argv) {
    SD.setRoot(std::filesystem::current_path());
    SceneStorageSdl storage;
    if (argc == 1) assert(storage.setCurrentSceneName("retro"));
    MiniAcid engine(44100.0f, &storage);
    engine.init();
    engine.setSongMode(false);
    if (argc == 2 && std::strcmp(argv[1], "--reload") == 0) {
        assert(engine.loadSceneByName("retro"));
        const auto& scene = engine.sceneManager().currentScene();
        assert(scene.dx.selected == 7 && scene.dxMelodies.active(7));
        checkProbe(*scene.dxMelodies.active(7));
        assert(scene.dx.patterns[1].steps[10].note == 51);
        assert(!undoOwner().hasUndo());
        engine.setDxLocalEnabled(true);
        engine.start();
        int peak = 0;
        int16_t pcm[512]{};
        for (int i = 0; i < 5; ++i) {
            engine.generateAudioBuffer(pcm, 512);
            for (int sample : pcm) peak = std::max(peak, std::abs(sample));
        }
        engine.stop();
        assert(peak > 20);
        std::printf("PASS new process, DX slot 8, replay PCM peak=%d\n", peak);
        return 0;
    }
    saveAndReload(engine);
    limits(engine);
    measure(engine);
}
