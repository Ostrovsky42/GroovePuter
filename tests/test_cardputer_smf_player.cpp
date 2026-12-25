// Runs the real CardputerSmfPlayerService on SMF files, with the player task's
// queue drained by the test.
#include <array>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <vector>
#include "Arduino.h"
#include "freertos/FreeRTOS.h"
#define private public
#include "src/platform/cardputer_smf_player.h"
#undef private
#include "src/platform/cardputer_usb_midi_service.h"

SerialMock Serial;
SDMock SD;
bool snapshotCardputerUsbMidiBlockAnchor(uint32_t&, uint32_t&) { return false; }

using namespace GroovePuterMidi;

namespace {
void vlq(std::vector<uint8_t>& out, uint32_t v) {
    uint8_t b[4];
    int n = 0;
    do { b[n++] = v & 0x7fu; v >>= 7; } while (v);
    while (n--) out.push_back(static_cast<uint8_t>(b[n] | (n ? 0x80u : 0u)));
}

// One note a quarter long on every quarter, `quarters` in all.
void writeFile(const char* name, uint8_t numerator, unsigned quarters) {
    std::vector<uint8_t> t{0, 0xff, 0x58, 4, numerator, 2, 24, 8};
    for (unsigned q = 0; q < quarters; ++q) {
        const uint8_t pitch = static_cast<uint8_t>(48 + q % 24);
        t.insert(t.end(), {0, 0x90, pitch, 100});
        vlq(t, 96);
        t.insert(t.end(), {0x80, pitch, 0});
    }
    t.insert(t.end(), {0, 0xff, 0x2f, 0});
    std::vector<uint8_t> f{'M','T','h','d',0,0,0,6,0,0,0,1,0,96,'M','T','r','k'};
    for (int s = 24; s >= 0; s -= 8) f.push_back(static_cast<uint8_t>(t.size() >> s));
    f.insert(f.end(), t.begin(), t.end());
    std::ofstream(name, std::ios::binary).write(reinterpret_cast<const char*>(f.data()),
                                                static_cast<std::streamsize>(f.size()));
}
}  // namespace

int main() {
    writeFile("two_four.mid", 2, 80);   // 40 bars of 2/4
    writeFile("four_four.mid", 4, 160); // 40 bars of 4/4
    CardputerSmfPlayerService player;
    assert(player.begin());
    auto drain = [&] {
        CardputerSmfPlayerService::Command c{};
        while (xQueueReceive(player.commandQueue_, &c, 0) == pdTRUE) player.handleCommand(c);
    };
    auto load = [&](const char* name) {
        assert(player.requestLoad(name));
        drain();
        assert(player.snapshot().state == SmfPlayerState::Stopped);
    };
    auto pauseAt = [&](uint32_t bar) {
        player.pausedTick_ = player.timing_.tickForBar(bar);
        player.publishSnapshot(SmfPlayerState::Paused);
        player.updatePlaybackSnapshot();
        assert(player.snapshot().bar == bar);
    };
    auto loop = [&](uint32_t first, uint32_t last) {
        pauseAt(first);
        assert(player.markLoopStart());
        drain();
        pauseAt(last);
        assert(player.markLoopEnd());
        drain();
        const auto s = player.snapshot();
        assert(s.loopMode == SmfLoopMode::Section);
        assert(s.loopStartBar == first && s.loopEndBar == last);
    };

    // Eight Melody bars are 32 quarters whatever the file calls a bar.
    load("two_four.mid");
    loop(17, 32);
    assert(player.snapshot().loopFitsMelody);
    SmfGrabRequest request{};
    request.generation = smfSessionGeneration();
    request.trackIndex = 0;
    request.channelMask = 1;
    request.startBar = 17;
    request.endBar = 32;
    assert(player.requestGrab(request));
    drain();
    assert(player.grabResult().state == SmfGrabState::Ready);
    assert(player.grabResult().bars == 8 && player.grabResult().notes == 32);
    assert(player.previewGrabbedMelody()->lengthTicks == 8 * PhraseRuntime::kTicksPerBar);
    assert(player.snapshot().bar == 32);
    player.acknowledgeGrab();
    loop(17, 33);
    assert(!player.snapshot().loopFitsMelody);
    request.endBar = 33;
    assert(player.requestGrab(request));
    drain();
    assert(player.grabResult().state == SmfGrabState::Failed);
    player.acknowledgeGrab();

    // A new file stands at its music start, not at the old file's bar.
    pauseAt(30);
    load("four_four.mid");
    const auto s = player.snapshot();
    assert(!s.loopFitsMelody && s.loopMode == SmfLoopMode::Off);
    std::printf("bar after load: %u\n", static_cast<unsigned>(s.bar));
    std::fflush(stdout);
    assert(s.bar == 1 && s.currentTick == 0);
    loop(1, 8);
    assert(player.snapshot().loopFitsMelody);
    loop(1, 9);
    assert(!player.snapshot().loopFitsMelody);
    std::puts("Cardputer SMF player: PASS");
}
