// Offline SDL/DSP regression. Each case starts in a fresh process so shared
// project, RNG, transport and MIDI Learn state cannot leak between renders.
#include "src/audio/audio_config.h"
#include "src/input/live_parameter.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>

SerialMock Serial;
SDMock SD;

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    const std::string name = argv[1];
    const bool tone = name == "tone", live = name == "live-mono";
    const bool motion = name == "automation";
    const bool wet = motion || name == "fx";
    const bool mix = wet || name == "dry";
    const bool drums = mix || name == "drums";
    std::srand(9752);
    MiniAcid engine(kSampleRate, nullptr);
    engine.preallocateConstrainedDelayBuffers();
    engine.init();
    engine.setSongMode(false);
    engine.setBpm(120);
    engine.setVoiceTrackMute(true);
    auto& scene = engine.sceneManager();
    auto& kit = scene.editCurrentDrumPattern();
    kit = DrumPatternSet{};
    for (int v = 0; v < 2; ++v) {
        auto& pattern = scene.editCurrentSynthPattern(v);
        pattern = SynthPattern{};
        const bool active = mix || (v == 0 ? live || name == "synth-a" : name == "synth-b");
        engine.setMute303(v, !active);
        if (active && !live) {
            // Sparse isolated test pitches, an accent and a slide.
            pattern.steps[0].note = 32 + v * 13;
            pattern.steps[0].accent = true;
            pattern.steps[6].note = 43 + v * 11;
            pattern.steps[6].slide = true;
            pattern.steps[7].note = 35 + v * 9;
        }
        engine.set303DelayEnabled(v, wet);
        engine.set303DistortionEnabled(v, wet);
        engine.tempoDelay(v).setBeats(0.125f);
        engine.tempoDelay(v).setMix(0.5f);
        engine.tempoDelay(v).setFeedback(0.6f);
    }
    if (drums) {
        for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
            auto& hit = kit.voices[v].steps[2 * v];
            hit.hit = true;
            hit.accent = v % 2;
        }
        kit.voices[2].steps[4].fx = DRUM_FX_RETRIG;
        kit.voices[2].steps[4].fxParam = 2;
    }
    if (wet) {
        engine.updateDrumReverbMix(0.55f);
        engine.updateDrumReverbDecay(0.7f);
        engine.updateDrumCompression(0.35f);
    }
    if (motion) {
        // Record and replay a cutoff sweep through the normal SDL motion path.
        const uint8_t params[] = {0, 1, 2, 3};
        auto& recorder = KnobMotion::recorder();
        recorder.arm(1, 0, params, 1);
        recorder.advance(0);
        recorder.manual(0, 0, 20, 0);
        recorder.manual(0, 0, 110, 48);
        recorder.advance(96);
        if (recorder.take.count != 2) return 1;
    }
    if (!engine.rebuildPatternRuntimeEventBank()) return 1;
    if (tone) engine.setTestTone(true);
    else if (live) engine.liveNoteOn(0, 44, 103);
    else engine.start();

    std::FILE* out = std::fopen(argv[2], "wb");
    if (!out) return 1;
    std::array<int16_t, kBlockFrames> block{};
    constexpr int blocks = 192;
    int peak = 0, cutoffMin = 127, cutoffMax = 0;
    for (int i = 0; i < blocks; ++i) {
        if (live && i == 24) engine.liveNoteOff(0, 44);
        if (motion) {
            const auto t = engine.transportElapsedTicks();
            GroovePuterMidi::ProjectTransportBlockSnapshot pos{};
            pos.valid = true;
            pos.playing = engine.isPlaying();
            pos.barCounter = t / 384;
            pos.phaseQ16 = uint16_t((t % 384) * 65536u / 384);
            LiveLearn::serviceMotion(engine, pos);
            const int cutoff = LiveLearn::readParameter(engine, 0, 0);
            cutoffMin = std::min(cutoffMin, cutoff);
            cutoffMax = std::max(cutoffMax, cutoff);
        }
        engine.generateAudioBuffer(block.data(), block.size());
        for (auto sample : block) peak = std::max(peak, std::abs(int(sample)));
        if (std::fwrite(block.data(), sizeof(int16_t), block.size(), out) != block.size()) return 1;
    }
    if (std::fclose(out) != 0 || peak < 100 || (motion && cutoffMax - cutoffMin < 60)) return 1;
    std::printf("%s: %u mono s16 samples at %u Hz, peak=%d\n",
                name.c_str(), blocks * kBlockFrames, kSampleRate, peak);
}
