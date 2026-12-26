#include <cassert>
#include "../src/platform/cardputer_ble_probe.h"
using namespace GroovePuterBleProbe;
int main() {
    // A chord source with separate timestamps, including Note On with velocity zero.
    const uint8_t frames[] = {0x80,0x80,0x90,60,100,0x81,0xb1,74,65,0x82,0x90,60,0};
    Counts n{};
    assert(decode(frames,sizeof frames,n));
    assert(n.on == 1 && n.off == 1 && n.cc == 1 && n.lastCc == 74 && n.lastValue == 65);
    const uint8_t invalid[] = {0x80,0x80,0xb0,7,128};
    assert(!decode(invalid,sizeof invalid,n));
    assert(!decode(frames,sizeof frames - 1,n));
    assert(!decode(frames,1,n));
    assert(!decode(frames+2,3,n));
    const uint8_t unsupported[] = {0x80,0x80,0xe0,0,64};
    assert(!decode(unsupported,sizeof unsupported,n));
    assert(n.cc == 1 && n.on == 1);
    const uint8_t release[] = {0xbf,0xff,0x8f,127,0};
    assert(decode(release,sizeof release,n) && n.off == 2);
    // GrooveFM performance-midi.tsv simulator payloads with synthetic BLE timestamps.
    const uint8_t knobs[][2] = {{74,94},{71,46},{73,18},{72,81},{20,83},{21,68},
                                {22,105},{23,91},{24,81},{25,32},{26,99},{27,58}};
    for (const auto& k : knobs) {
        const uint8_t event[] = {0x80, 0x90, 0xb0, k[0], k[1]};
        assert(decode(event,sizeof event,n));
        assert(n.lastCc == k[0] && n.lastValue == k[1]);
    }
    assert(n.cc == 13);
}
