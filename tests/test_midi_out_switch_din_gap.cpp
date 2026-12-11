// PROJECT > MIDI OUT, DIN -> USB+DIN while playing, with a USB host that takes
// N packets and then stops reading. The real note owner (UsbMidiOutput) over
// the real tee: how long does DIN stay silent? The owner sends no NoteOff for a
// refused NoteOn, so only a real owner shows how fast USB is demoted.
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <vector>

#include "src/input/musical_event_router.h"
#include "src/midi/tee_midi_transport.h"
#include "src/midi/usb_midi_output.h"

namespace {

constexpr uint32_t kMaxExtraGapMs = 2000;
constexpr uint32_t kDurationMs = 40000;
constexpr uint32_t kUnlimited = std::numeric_limits<uint32_t>::max();

struct NoteMessage {
    uint32_t ms;
    bool on;
    uint8_t channel;
    uint8_t note;
};

class Wire final : public IMidiTransport {
public:
    Wire(const uint32_t& nowMs, uint32_t packets)
        : budget(packets), nowMs_(nowMs) {}
    bool begin() override { return true; }
    bool mounted() const override { return true; }
    MidiTransportLink linkKind() const override {
        return MidiTransportLink::Enumerated;
    }
    bool sendNoteOn(uint8_t c, uint8_t n, uint8_t) override {
        if (!take()) return false;
        notes.push_back({nowMs_, true, c, n});
        return true;
    }
    bool sendNoteOff(uint8_t c, uint8_t n, uint8_t) override {
        if (!take()) return false;
        notes.push_back({nowMs_, false, c, n});
        return true;
    }
    bool sendControlChange(uint8_t, uint8_t, uint8_t) override { return take(); }
    bool sendTimingClock() override { return take(); }
    bool sendStart() override { return take(); }
    bool sendContinue() override { return take(); }
    bool sendStop() override { return take(); }
    bool sendSongPositionPointer(uint16_t) override { return take(); }
    void flush() override {}

    uint32_t budget;
    std::vector<NoteMessage> notes;

private:
    bool take() {
        if (budget == kUnlimited) return true;
        if (budget == 0) return false;
        --budget;
        return true;
    }
    const uint32_t& nowMs_;
};

MusicalEvent event(MusicalEventType type, MusicalEventTarget target, uint8_t note) {
    const uint8_t velocity = type == MusicalEventType::NoteOn ? 100u : 0u;
    return MusicalEvent{type, MusicalEventSource::PatternPlayer, target, 0, note,
                        velocity, 0};
}

struct Result {
    uint32_t worstExtraGapMs;
    uint32_t dinNoteOns;
    bool dinBalanced;
    bool usbGotFirstNote;
};

// `panicPending`: USB was switched off at runtime just before, so its Stop and
// CC123 are still queued when it comes back on.
Result run(uint32_t packets, uint32_t intervalMs, int voices, bool panicPending,
           uint32_t switchPhaseMs) {
    const uint32_t lengthMs = intervalMs / 2;
    const uint32_t switchMs = 8000 + switchPhaseMs;
    uint32_t now = 0;
    Wire usb(now, kUnlimited);
    Wire din(now, kUnlimited);
    GroovePuterMidi::TeeMidiTransport tee(usb, din);
    tee.setSecondaryEnabled(true);
    if (!panicPending) tee.setPrimaryEnabled(false, false);
    UsbMidiOutput output(tee, UsbMidiRouteConfig{9, 0, 1, true, true});
    assert(output.begin());
    output.pollConnection();
    assert(tee.sendStart());

    const MusicalEventTarget targets[2] = {MusicalEventTarget::SynthA,
                                           MusicalEventTarget::SynthB};
    uint32_t clocks = 0;
    for (; now < kDurationMs; ++now) {
        if (panicPending && now == switchMs - 1) tee.setPrimaryEnabled(false, true);
        if (now == switchMs) {
            usb.notes.clear();
            usb.budget = packets;
            tee.setPrimaryEnabled(true, true);
        }
        output.pollConnection();
        (void)output.servicePendingReleases(now * 1000u);
        // 120 BPM: 48 clocks a second.
        while (clocks * 1000u <= now * 48u) {
            (void)tee.sendTimingClock();
            ++clocks;
        }
        const uint32_t step = now / intervalMs;
        for (int v = 0; v < voices; ++v) {
            const uint8_t note = static_cast<uint8_t>(48 + 12 * v + step % 7);
            if (now % intervalMs == 0) {
                output.handleMusicalEvent(
                    event(MusicalEventType::NoteOn, targets[v], note));
            } else if (now % intervalMs == lengthMs) {
                output.handleMusicalEvent(
                    event(MusicalEventType::NoteOff, targets[v], note));
            }
        }
    }

    Result result{0, 0, true, false};
    for (int v = 0; v < voices; ++v) {
        uint32_t last = 0;
        int sounding = 0;
        for (const NoteMessage& m : din.notes) {
            if (m.channel != v) continue;
            sounding += m.on ? 1 : -1;
            if (sounding < 0 || sounding > 1) result.dinBalanced = false;
            if (!m.on) continue;
            ++result.dinNoteOns;
            const uint32_t gap = m.ms - last;
            if (gap > intervalMs) {
                result.worstExtraGapMs =
                    std::max(result.worstExtraGapMs, gap - intervalMs);
            }
            last = m.ms;
        }
        const uint32_t tail = kDurationMs - last;
        if (tail > intervalMs) {
            result.worstExtraGapMs =
                std::max(result.worstExtraGapMs, tail - intervalMs);
        }
        if (sounding != 0) result.dinBalanced = false;
    }
    const uint32_t firstStepMs =
        (switchMs + intervalMs - 1) / intervalMs * intervalMs;
    for (const NoteMessage& m : usb.notes) {
        if (m.on && m.ms == firstStepMs) result.usbGotFirstNote = true;
    }
    return result;
}

}  // namespace

int main() {
    int failures = 0;
    // Sixteenths, quarters and one note per bar.
    for (const uint32_t intervalMs : {125u, 500u, 2000u}) {
        uint32_t worst = 0;
        for (const int voices : {1, 2}) {
            for (const bool panicPending : {false, true}) {
                for (const uint32_t phase : {0u, 10u, 300u, 1100u}) {
                    for (const uint32_t packets :
                         {0u, 1u, 2u, 16u, 17u, 18u, 19u, 32u, 33u, kUnlimited}) {
                        const Result r =
                            run(packets, intervalMs, voices, panicPending, phase);
                        worst = std::max(worst, r.worstExtraGapMs);
                        bool ok = r.worstExtraGapMs <= kMaxExtraGapMs &&
                                  r.dinBalanced;
                        if (packets == 0u || packets == kUnlimited) {
                            // Never reads, or always reads: no note is lost.
                            ok = ok && r.dinNoteOns ==
                                           kDurationMs / intervalMs *
                                               static_cast<uint32_t>(voices);
                        }
                        if (packets == kUnlimited) ok = ok && r.usbGotFirstNote;
                        if (ok) continue;
                        ++failures;
                        std::printf(
                            "FAIL interval=%u voices=%d panic=%d phase=%u "
                            "packets=%u extraGap=%u dinNotes=%u balanced=%d "
                            "usbFirst=%d\n",
                            intervalMs, voices, panicPending, phase, packets,
                            r.worstExtraGapMs, r.dinNoteOns, r.dinBalanced,
                            r.usbGotFirstNote);
                    }
                }
            }
        }
        std::printf("MIDI OUT switch: interval %u ms, worst extra DIN gap %u ms\n",
                    intervalMs, worst);
    }
    std::fflush(stdout);
    assert(failures == 0);
    return 0;
}
