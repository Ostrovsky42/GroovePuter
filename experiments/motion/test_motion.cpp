// Native engine, original SDL project writer/reader. Run in a disposable directory.
#include "src/audio/audio_config.h"
#include "src/audio/pattern_paging.h"
#include "session.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>

SerialMock Serial;
SDMock SD;
using namespace Motion;

static GroovePuterMidi::ProjectTransportBlockSnapshot at(unsigned t) {
    GroovePuterMidi::ProjectTransportBlockSnapshot s{};
    s.valid = s.playing = true;
    s.barCounter = t / 96;
    s.phaseQ16 = ((t % 96) * 65536u + 95) / 96;
    return s;
}

static void checkGrid(const KnobMotion::Take& t, bool edited) {
    assert(t.count == 32);
    for (int tick = 0; tick < 96; ++tick) {
        const int step = tick / 6;
        assert(valueAt(t, 0, tick) == (edited && step == 5 ? 117 : 20 + 4 * step));
        assert(valueAt(t, 1, tick) == 98 - 3 * step);
    }
}

int main(int argc, char** argv) {
    assert(argc == 2);
    std::srand(31);
    Storage storage;
    MiniAcid e(kSampleRate, &storage);
    e.preallocateConstrainedDelayBuffers();
    e.init();
    e.setSongMode(false);
    Session locks(e, storage);
    auto& r = KnobMotion::recorder();
    const std::string mode = argv[1];
    if (mode == "reload") {
        assert(locks.open("locked"));
        checkGrid(r.take, true);
        assert(!r.canUndo && !r.play && e.is303DelayEnabled(0));
        locks.withTick(at(30), [&] {
            assert(LiveLearn::readParameter(e, 0, 0) == 117);
            assert(LiveLearn::readParameter(e, 0, 12) == 83);
        });
        // This fixture is disposable. Corrupt the slot ID of a second copy.
        std::string json;
        assert(storage.readScene(json));
        const auto start = json.find(storage.payload);
        assert(start != std::string::npos && storage.payload.size() == 280);
        json.replace(start + 4, 8, "00000000");
        std::ofstream("damaged.json") << json;
        assert(!locks.open("damaged"));
        assert(e.currentSceneName() == "locked");
        checkGrid(r.take, true);
        assert(locks.open("clean"));
        assert(!r.take.count && !r.canUndo);
        const float base = e.synthParameter(0, 0).value();
        locks.withTick(at(30), [&] { assert(e.synthParameter(0, 0).value() == base); });
        assert(!locks.undo());
        e.set303DelayEnabled(1, true);
        e.set303BankIndex(1, 0);
        e.set303PatternIndex(1, 0);
        e.sceneManager().currentScene().materialSlots[1][0].id = PatternPagingService::allocateMaterialId();
        assert(locks.begin(1, at(192)));
        assert(locks.move(1, 0, 96, at(195)) && locks.move(1, 12, 84, at(197)));
        assert(locks.finish(at(288)));
        locks.withTick(at(0), [&] {
            assert(e.synthParameter(0, 0).value() == base);
            assert(LiveLearn::readParameter(e, 1, 0) == 96);
            assert(LiveLearn::readParameter(e, 1, 12) == 84);
        });
        assert(locks.undo() && !r.take.count);
        std::puts("fresh process Save/Load, malformed payload, project isolation, voice B PASS");
        return 0;
    }
    assert(PatternPagingService::setProjectName(storage.getCurrentSceneName()));
    e.setBpm(120);
    e.set303BankIndex(0, 0);
    e.set303PatternIndex(0, 0);
    e.set303DelayEnabled(0, true);
    e.tempoDelay(0).setBeats(.125f);
    e.tempoDelay(0).setFeedback(.4f);
    e.tempoDelay(0).setMix(.215f);
    e.set303ParameterNormalized(TB303ParamId::Cutoff, .337f, 0);
    e.setMute303(0, false);
    e.setMute303(1, true);
    e.setVoiceTrackMute(true);
    auto& m = e.sceneManager();
    m.editCurrentDrumPattern() = DrumPatternSet{};
    m.editCurrentSynthPattern(0) = SynthPattern{};
    m.editCurrentSynthPattern(0).steps[0].note = 44;
    assert(e.rebuildPatternRuntimeEventBank());
    auto& id = m.currentScene().materialSlots[0][0].id;
    id = PatternPagingService::allocateMaterialId();
    assert(id.valid());
    if (mode == "test") assert(e.saveSceneAs("clean"));
    const float cutoff = e.synthParameter(0, 0).value(), mix = e.tempoDelay(0).mixValue();
    const float bCutoff = e.synthParameter(1, 0).value(), bMix = e.tempoDelay(1).mixValue();
    auto base = [&] {
        assert(e.synthParameter(0, 0).value() == cutoff && e.tempoDelay(0).mixValue() == mix);
        assert(e.synthParameter(1, 0).value() == bCutoff && e.tempoDelay(1).mixValue() == bMix);
    };
    assert(!locks.begin(2, at(0)) && !locks.begin(0, at(1)));
    assert(locks.begin(0, at(0)));
    assert(!locks.move(0, 4, 85, at(0)) && !locks.move(1, 0, 4, at(0)));
    assert(!locks.move(0, 0, 128, at(0)));
    for (int step = 0; step < 16; ++step) {
        assert(locks.move(0, 0, 0, at(6 * step)));
        assert(locks.move(0, 0, 20 + 4 * step, at(6 * step + 1)));
        assert(locks.move(0, 12, 98 - 3 * step, at(6 * step + 5)));
    }
    assert(locks.finish(at(96)));
    checkGrid(r.take, false);
    assert(!locks.edit(2, 0, 55) && !locks.edit(0, 16, 55) && !locks.edit(0, 5, -1));
    assert(locks.edit(0, 5, 117));
    checkGrid(r.take, true);
    assert(locks.undo());
    checkGrid(r.take, false);
    assert(locks.edit(0, 5, 117));
    locks.withTick(at(30), [&] {
        assert(LiveLearn::readParameter(e, 0, 0) == 117);
        assert(LiveLearn::readParameter(e, 0, 12) == 83);
        assert(e.synthParameter(1, 0).value() == bCutoff && e.tempoDelay(1).mixValue() == bMix);
    });
    base();
    if (mode != "test") {
        if (mode == "clear" || mode == "undo") assert(locks.clear());
        if (mode == "undo") assert(locks.undo());
        if (mode == "cutoff" || mode == "delay") {
            for (int step = 0; step < 16; ++step)
                assert(locks.erase(mode == "cutoff" ? 1 : 0, step));
        }
        e.start();
        std::array<int16_t, kBlockFrames> pcm{};
        auto* file = std::fopen((mode + ".pcm").c_str(), "wb");
        assert(file);
        int peak = 0;
        for (int i = 0; i < 180; ++i) {
            auto render = [&] { e.generateAudioBuffer(pcm.data(), pcm.size()); };
            if (mode == "base") render();
            else locks.withTick(at(e.transportElapsedTicks() / 4), render);
            for (auto sample : pcm) peak = std::max(peak, std::abs(int(sample)));
            assert(std::fwrite(pcm.data(), sizeof(int16_t), pcm.size(), file) == pcm.size());
            base();
        }
        assert(!std::fclose(file) && peak > 100);
        std::printf("%s PCM peak=%d\n", argv[1], peak);
        return 0;
    }
    assert(locks.erase(0, 5));
    locks.withTick(at(30), [&] {
        assert(e.synthParameter(0, 0).value() == cutoff);
        assert(LiveLearn::readParameter(e, 0, 12) == 83);
    });
    assert(locks.undo());
    assert(locks.clear());
    for (int i = 0; i < 96; ++i) locks.withTick(at(i), base);
    assert(locks.undo() && !locks.undo());
    checkGrid(r.take, true);
    e.set303PatternIndex(0, 1);
    locks.withTick(at(30), base);
    assert(!locks.edit(0, 0, 12));
    e.set303PatternIndex(0, 0);
    const auto orig = id;
    ++id.value;
    locks.withTick(at(30), base);
    assert(!locks.clear());
    id = orig;
    assert(e.setSoundMode(0, SoundMode::Lock));
    locks.withTick(at(30), base);
    assert(!locks.edit(0, 0, 12));
    assert(e.setSoundMode(0, SoundMode::Follow));
    assert(locks.begin(0, at(96)));
    assert(locks.move(0, 0, 38, at(96)));
    auto stop = at(98);
    stop.playing = false;
    assert(!locks.finish(stop));
    checkGrid(r.take, true);
    assert(!r.recording() && !KnobMotion::capturing);
    assert(locks.begin(0, at(192)));
    assert(locks.move(0, 0, 53, at(192)));
    KnobMotion::overflow = true;
    assert(!locks.finish(at(288)) && !r.recording());
    checkGrid(r.take, true);
    assert(locks.begin(0, at(288)));
    auto restart = at(384);
    ++restart.transportEpoch;
    assert(!locks.finish(restart) && !r.recording());
    checkGrid(r.take, true);
    e.setLiveMixMode(true);
    locks.withTick(at(30), base);
    assert(!locks.clear());
    e.setLiveMixMode(false);
    assert(locks.save("locked"));
    base();
    std::printf("Session=%zu B Recorder(existing)=%zu B storage delta=%zu B payload=%zu B\n",
                sizeof(locks), sizeof(r), sizeof(Storage) - sizeof(SceneStorageSdl), storage.payload.size());
    volatile int sum = 0;
    for (int enabled = 0; enabled < 2; ++enabled) {
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 100000; ++i) {
            auto read = [&] { sum += LiveLearn::readParameter(e, 0, 0); };
            if (enabled) locks.withTick(at(i), read);
            else read();
        }
        const auto elapsed = std::chrono::steady_clock::now() - start;
        std::printf("host control %s %.1f ns/call\n", enabled ? "locked" : "base",
                    std::chrono::duration<double, std::nano>(elapsed).count() / 100000);
    }
    std::puts("cycle, edit, erase, clear, undo, locks, ownership, stop PASS");
}
