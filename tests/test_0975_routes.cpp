#define main runBaselineInputDispatcher
#include "test_c9_midi_input_dispatcher.cpp"
#undef main
#include "src/midi/midi_input_settings.h"

int main() {
    using namespace MidiInputSettings;
    for (const uint32_t word : {0xA7010000u, 0xA7010001u, 0xA70100FFu}) {
        MidiInputRoutingConfig migrated{}, restored{};
        assert(decodeRoutingConfig(word, migrated));
        assert(!migrated.multi && migrated.stepEntry);
        auto record = encodeRoutes(migrated);
        assert(decodeRoutes(record, restored) && migrated == restored);
        assert(encodeRoutingConfig(restored) == word);
    }
    MusicalEventRouter router;
    CaptureSink sink;
    assert(router.addSink(sink));
    auto io = readyUsbInput();
    MidiInputQueue q;
    ExternalNoteQueue ext;
    MidiInputDispatcher d(router, io);
    d.setPerformSink(&ext);
    MidiInputRoutingConfig c{};
    c.enabled = c.multi = true;
    c.example(0);
    c.routes[0][3] = RouteAB;
    c.routes[0][15] = RouteCC;
    c.stepEntry = false;
    MidiInputRoutingConfig loaded{};
    auto record = encodeRoutes(c);
    assert(decodeRoutes(record, loaded) && c == loaded);
    record[5] ^= 1;
    assert(!decodeRoutes(record, loaded) && !loaded.enabled);
    assert(d.setConfig(c));
    auto send = [&](uint8_t ch, InputKind kind, uint8_t key, uint8_t cable = 0, uint8_t value = 100) {
        assert(q.tryPush({{InputSource::Usb, io.usbInputGeneration(), ch, key, cable}, kind, value, 123}));
        assert(d.service(q) == 1);
    };
    send(3, InputKind::NoteOn, 60, 1);
    assert(sink.events.size() == 2);
    assert(inputActivity().mask == RouteAB && inputActivity().channel == 3 && inputActivity().note == 60);
    send(0, InputKind::NoteOn, 60);
    assert(sink.events.size() == 4 && sink.events.back().target == MusicalEventTarget::SynthA);
    send(3, InputKind::NoteOff, 60);
    assert(sink.events.size() == 4);
    send(3, InputKind::NoteOff, 60, 1);
    assert(sink.events.size() == 5 && sink.events.back().target == MusicalEventTarget::SynthB);
    send(1, InputKind::NoteOn, 62);
    c.routes[0][0] = RouteOff;
    assert(d.setConfig(c) && sink.events.size() == 7);
    send(0, InputKind::NoteOff, 60);
    send(1, InputKind::AllNotesOff, 123);
    assert(sink.events.size() == 8);
    send(15, InputKind::NoteOn, 64);
    send(0, InputKind::ControlChange, 74);
    send(15, InputKind::ControlChange, 74);
    ExternalNoteQueue::Event e{};
    assert(ext.pop(e) && e.controlChange && e.input.channel == 15 && !ext.pop(e));
    send(2, InputKind::Sustain, 64, 1);
    assert(ext.pop(e) && e.sustain && e.on);
    send(2, InputKind::AllSoundOff, 120, 0);
    assert(ext.pop(e) && e.allSoundOff && !ext.pop(e));
    c.routes[0][2] = RouteOff;
    assert(d.setConfig(c) && ext.pop(e) && e.sustain && !e.on);
    c.example(0);
    c.routes[0][3] = RouteAB;
    assert(d.setConfig(c));
    for (uint8_t i=0; i<23; ++i) {
        send(2, InputKind::NoteOn, i);
        assert(ext.pop(e) && e.on);
    }
    send(3, InputKind::NoteOn, 60);
    assert(sink.events.size() == 8 && !ext.pop(e));
    send(2, InputKind::NoteOff, 0);
    send(3, InputKind::NoteOn, 60);
    send(3, InputKind::NoteOff, 60);
    assert(sink.events.size() == 12);
    assert(inputActivity().mask == RoutePerform);
    io.usbDetached();
    d.service(q);
    assert(!inputActivity().mask);
}
