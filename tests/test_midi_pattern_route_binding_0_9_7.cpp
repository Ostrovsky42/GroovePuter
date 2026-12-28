#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>

#include "src/midi/midi_companion_settings.h"
#include "src/midi/midi_pattern_startup_routes.h"
#include "src/midi/usb_midi_output.h"
#include "src/midi/scheduled_musical_event_queue.h"

namespace {

enum class PacketType : uint8_t { NoteOn, NoteOff };

struct Packet {
    PacketType type;
    uint8_t channel;
    uint8_t note;
    uint8_t velocity;
};

class FakeUsbMidiTransport final : public IUsbMidiTransport {
public:
    bool begin() override { return true; }
    bool mounted() const override { return mounted_; }

    bool sendNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) override {
        if (!mounted_) return false;
        packets.push_back({PacketType::NoteOn, channel, note, velocity});
        return true;
    }

    bool sendNoteOff(uint8_t channel, uint8_t note, uint8_t velocity) override {
        if (!mounted_ || refuseRelease) return false;
        packets.push_back({PacketType::NoteOff, channel, note, velocity});
        return true;
    }

    bool sendControlChange(uint8_t channel, uint8_t controller, uint8_t) override {
        if (controller == 123) panics.push_back(channel);
        return mounted_;
    }

    void flush() override {}
    std::vector<uint8_t> panics;
    bool refuseRelease{false};

    bool mounted_{true};
    std::vector<Packet> packets;
};

MusicalEvent patternEvent(MusicalEventType type,
                          MusicalEventTarget target,
                          uint8_t logicalChannel,
                          uint8_t note,
                          uint8_t velocity = 100) {
    return MusicalEvent{
        type,
        MusicalEventSource::PatternPlayer,
        target,
        logicalChannel,
        note,
        velocity,
    };
}

void expectPacket(const Packet& packet,
                  PacketType type,
                  uint8_t channel,
                  uint8_t note) {
    assert(packet.type == type);
    assert(packet.channel == channel);
    assert(packet.note == note);
}

GroovePuterMidi::MidiDeviceProfile parseProfile(const char* value) {
    if (std::strcmp(value, "seqtrak") == 0) {
        return GroovePuterMidi::MidiDeviceProfile::SeqtrakNative;
    }
    if (std::strcmp(value, "gm") == 0) {
        return GroovePuterMidi::MidiDeviceProfile::GeneralMidi;
    }
    if (std::strcmp(value, "generic") == 0) {
        return GroovePuterMidi::MidiDeviceProfile::GenericMidi;
    }
    assert(false && "unknown profile");
    return GroovePuterMidi::MidiDeviceProfile::SeqtrakNative;
}

void testEditorRouteFollowsBoundLane() {
    using namespace GroovePuterMidi;
    auto settings = makeDefaultMidiOutputSettings(MidiDeviceProfile::SeqtrakNative);
    publishMidiPatternStartupRoutes(settings);
    FakeUsbMidiTransport transport;
    UsbMidiOutput output(transport);
    for (auto ch : output.patternRouteView().channel) assert(ch == -1);
    assert(output.begin());
    output.pollConnection();
    constexpr int8_t expected[] = {7,8,0,1,3,4,5,6,5,2};
    auto bound = output.patternRouteView();
    assert(std::memcmp(bound.channel, expected, sizeof expected) == 0);
    publishPatternRouteView(bound);
    settings.synthAChannel = 8;
    settings.synthBChannel = 7;
    settings.drumRoutes[7].enabled = false;
    publishMidiPatternStartupRoutes(settings);
    assert(output.patternRouteView().channel[0] == 7);
    assert(output.patternRouteView().channel[9] == 2);
    assert(output.begin());
    output.pollConnection();
    bound = output.patternRouteView();
    assert(bound.channel[0] == 8 && bound.channel[1] == 7);
    assert(bound.channel[2] == 0 && bound.channel[9] == -1);
    publishPatternRouteView(bound);
    PatternRouteView snapshot;
    assert(readPatternRouteView(snapshot));
    assert(std::memcmp(snapshot.channel, bound.channel, sizeof expected) == 0);
    assert(transport.packets.empty());
    output.handleMusicalEvent(patternEvent(
        MusicalEventType::NoteOn, MusicalEventTarget::SynthA, 0, 64));
    output.handleMusicalEvent(patternEvent(
        MusicalEventType::NoteOn, MusicalEventTarget::Drums, 7, 60));
    assert(transport.packets.size() == 1);
    expectPacket(transport.packets.front(), PacketType::NoteOn, 8, 64);
}

void testProfile(GroovePuterMidi::MidiDeviceProfile profile) {
    const auto settings = GroovePuterMidi::makeDefaultMidiOutputSettings(profile);
    GroovePuterMidi::publishMidiPatternStartupRoutes(settings);

    FakeUsbMidiTransport transport;
    UsbMidiOutput output(transport);
    assert(output.begin());
    output.pollConnection();

    const bool generic = profile == GroovePuterMidi::MidiDeviceProfile::GenericMidi;
    const bool gm = profile == GroovePuterMidi::MidiDeviceProfile::GeneralMidi;

    const uint8_t expectedSynthA = gm || generic ? 0 : 7;
    const uint8_t expectedSynthB = gm || generic ? 1 : 8;
    assert(output.channelFor(MusicalEventSource::PatternPlayer,
                             MusicalEventTarget::SynthA) == expectedSynthA);
    assert(output.channelFor(MusicalEventSource::PatternPlayer,
                             MusicalEventTarget::SynthB) == expectedSynthB);

    output.handleMusicalEvent(patternEvent(
        MusicalEventType::NoteOn, MusicalEventTarget::SynthA, 0, 64));
    assert(transport.packets.size() == 1);
    expectPacket(transport.packets.back(), PacketType::NoteOn, expectedSynthA, 64);
    output.handleMusicalEvent(patternEvent(
        MusicalEventType::NoteOff, MusicalEventTarget::SynthA, 0, 64, 0));
    assert(transport.packets.size() == 2);
    expectPacket(transport.packets.back(), PacketType::NoteOff, expectedSynthA, 64);

    transport.packets.clear();

    constexpr uint8_t kSeqtrakChannels[8] = {0, 1, 3, 4, 5, 6, 5, 2};
    constexpr uint8_t kGmNotes[8] = {36, 38, 42, 46, 43, 47, 37, 39};

    for (uint8_t voice = 0; voice < 8; ++voice) {
        output.handleMusicalEvent(patternEvent(
            MusicalEventType::NoteOn,
            MusicalEventTarget::Drums,
            voice,
            60,
            static_cast<uint8_t>(90 + voice)));

        if (generic) {
            assert(transport.packets.empty());
            continue;
        }

        assert(transport.packets.size() == 1);
        const uint8_t expectedChannel = gm ? 9 : kSeqtrakChannels[voice];
        const uint8_t expectedNote = gm ? kGmNotes[voice] : 60;
        expectPacket(transport.packets.back(),
                     PacketType::NoteOn,
                     expectedChannel,
                     expectedNote);
        assert(output.wireOwnerCount(expectedChannel, expectedNote) == 1);

        // Producer-side NoteOff still carries the historical logical N60. R5
        // must release the physical profile note captured at startup.
        output.handleMusicalEvent(patternEvent(
            MusicalEventType::NoteOff,
            MusicalEventTarget::Drums,
            voice,
            60,
            0));
        assert(transport.packets.size() == 2);
        expectPacket(transport.packets.back(),
                     PacketType::NoteOff,
                     expectedChannel,
                     expectedNote);
        assert(output.wireOwnerCount(expectedChannel, expectedNote) == 0);
        transport.packets.clear();
    }

    if (!gm) return;

    // A shared SMF owner on GM CH10/N36 must survive scoped Pattern cleanup.
    assert(output.handleSmfNoteOn(9, 36, 70));
    output.handleMusicalEvent(patternEvent(
        MusicalEventType::NoteOn,
        MusicalEventTarget::Drums,
        0,
        60,
        100));
    assert(output.wireOwnerCount(9, 36) == 2);

    const std::size_t beforePatternOff = transport.packets.size();
    output.handleMusicalEvent(patternEvent(
        MusicalEventType::NoteOff,
        MusicalEventTarget::Drums,
        0,
        60,
        0));
    assert(transport.packets.size() == beforePatternOff);
    assert(output.wireOwnerCount(9, 36) == 1);

    assert(output.handleSmfNoteOff(9, 36));
    assert(output.wireOwnerCount(9, 36) == 0);
}

void testPatternDxRoutes() {
    using namespace GroovePuterMidi;
    const auto dx = MusicalEventTarget::Dx;
    const auto on = patternEvent(MusicalEventType::NoteOn, dx, 0, 67);
    const auto off = patternEvent(MusicalEventType::NoteOff, dx, 0, 67, 0);
    const auto stop = patternEvent(MusicalEventType::AllNotesOff, dx, 0, 0, 0);
    FakeUsbMidiTransport transport;
    UsbMidiOutput output(transport);
    // An unpublished startup profile must never infer DX from the PERFORM lane.
    assert(output.begin());
    output.handleMusicalEvent(on);
    assert(transport.packets.empty());

    for (auto profile : {MidiDeviceProfile::SeqtrakNative, MidiDeviceProfile::Reaper,
                         MidiDeviceProfile::GeneralMidi, MidiDeviceProfile::Custom,
                         MidiDeviceProfile::GenericMidi, MidiDeviceProfile::Fm1,
                         MidiDeviceProfile::RolandS1, MidiDeviceProfile::RolandP6,
                         MidiDeviceProfile::CircuitTracks}) {
        auto settings = makeDefaultMidiOutputSettings(profile);
        settings.liveEnabled = false;
        settings.patternSynthAEnabled = false;
        settings.patternSynthBEnabled = false;
        publishMidiPatternStartupRoutes(settings);
        assert(output.begin());
        transport.packets.clear();
        transport.panics.clear();
        output.handleMusicalEvent(on);
        const int channel = profile == MidiDeviceProfile::SeqtrakNative ? 9
                          : profile == MidiDeviceProfile::Reaper ? 2 : -1;
        assert(output.patternRouteView().dxChannel == channel);
        if (channel < 0) {
            output.handleMusicalEvent(stop);
            assert(transport.packets.empty() && transport.panics.empty());
            continue;
        }
        assert(transport.packets.size() == 1);
        expectPacket(transport.packets[0], PacketType::NoteOn, channel, 67);

        // A settings edit cannot redirect an existing note's release.
        settings.enabled = false;
        publishMidiPatternStartupRoutes(settings);
        output.handleMusicalEvent(off);
        assert(transport.packets.size() == 2);
        expectPacket(transport.packets[1], PacketType::NoteOff, channel, 67);
        assert(output.begin());
        output.handleMusicalEvent(on);
        output.handleMusicalEvent(stop);
        assert(transport.packets.size() == 2 && transport.panics.empty());
    }

    publishMidiPatternStartupRoutes(makeDefaultMidiOutputSettings(MidiDeviceProfile::Reaper));
    assert(output.begin());
    transport.packets.clear();
    auto live = on;
    live.source = MusicalEventSource::PerformanceKeyboard;
    auto loop = on;
    loop.source = MusicalEventSource::Arpeggiator;
    loop.flags = kMusicalEventLoopLane | kMusicalEventAnswerFollowDx;
    output.handleMusicalEvent(live);
    output.handleMusicalEvent(loop);
    output.handleMusicalEvent(on);
    assert(output.wireOwnerCount(2, 67) == 3);
    // Neither an arp ratchet nor a loop retrigger may cut the sequenced key.
    output.handleMusicalEvent(live);
    output.handleMusicalEvent(loop);
    assert(transport.packets.size() == 1);
    output.handleMusicalEvent(stop);
    assert(output.wireOwnerCount(2, 67) == 2);
    live.type = MusicalEventType::NoteOff;
    output.handleMusicalEvent(live);
    assert(transport.packets.size() == 1 && transport.panics.empty());
    loop.type = MusicalEventType::NoteOff;
    output.handleMusicalEvent(loop);
    assert(transport.packets.size() == 1);
    output.handleMusicalEvent(loop);
    assert(transport.packets.size() == 2);
    expectPacket(transport.packets.back(), PacketType::NoteOff, 2, 67);
    assert(output.wireOwnerCount(2, 67) == 0);

    output.handleMusicalEvent(on);
    transport.refuseRelease = true;
    output.handleMusicalEvent(stop);
    assert(output.wireOwnerCount(2, 67) == 1);
    transport.refuseRelease = false;
    assert(output.servicePendingReleases(50000));
    assert(output.wireOwnerCount(2, 67) == 0);

    output.handleMusicalEvent(on);
    transport.panics.clear();
    transport.mounted_ = false;
    output.pollConnection();
    assert(output.wireOwnerCount(2, 67) == 0);
    transport.mounted_ = true;
    output.pollConnection();
    assert(transport.panics == std::vector<uint8_t>{2});

    // Live DX may still be routed in other profiles. Pattern events must
    // never inherit the answer/loop escape hatch into a different channel.
    publishMidiPatternStartupRoutes(makeDefaultMidiOutputSettings(MidiDeviceProfile::GeneralMidi));
    assert(output.begin());
    transport.packets.clear();
    auto wrongFlags = on;
    wrongFlags.flags = kMusicalEventWireChannel | kMusicalEventLoopLane;
    output.handleMusicalEvent(wrongFlags);
    assert(transport.packets.empty());
}

void testPatternDxOverflow() {
    const auto dx = MusicalEventTarget::Dx;
    const auto on = patternEvent(MusicalEventType::NoteOn, dx, 0, 64);
    ScheduledMusicalEventQueue queue;
    for (size_t i = 0; i < queue.kCapacity; ++i) assert(queue.tryPush(on, 1, 0));
    assert(!queue.tryPush(patternEvent(MusicalEventType::NoteOff, dx, 0, 64), 1, 1));
    assert(queue.takePendingAllNotesOffMask() == queue.kDxMask);
    assert(queue.takePendingAllNotesOffMask() == 0);
    for (const auto target : {MusicalEventTarget::SynthA, MusicalEventTarget::SynthB,
                              MusicalEventTarget::Drums})
        assert(queue.generationFor(target) == 0);
    ScheduledMusicalEvent item;
    while (queue.tryPop(item))
        assert(!scheduledMusicalEventGenerationIsCurrent(item, queue.generationFor(dx)));
    assert(queue.tryPush(on, 2, 0));
    assert(queue.tryPop(item));
    assert(scheduledMusicalEventGenerationIsCurrent(item, queue.generationFor(dx)));
    assert(queue.tryPush(patternEvent(MusicalEventType::AllNotesOff, dx, 0, 0), 2, 1));
    assert(!scheduledMusicalEventGenerationIsCurrent(item, queue.generationFor(dx)));
    queue.discardPending();
    assert(queue.takePendingAllNotesOffMask() == 0);
}

}  // namespace

int main(int argc, char** argv) {
    assert(argc == 2);
    testPatternDxRoutes();
    testPatternDxOverflow();
    testEditorRouteFollowsBoundLane();
    testProfile(parseProfile(argv[1]));
    return 0;
}
