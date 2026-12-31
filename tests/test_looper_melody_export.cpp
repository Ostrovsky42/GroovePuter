// LOOPER > MELODY: the pure converter loopToMelody() (src/input/looper_melody_export.h).
// Pitch and length as played, shadow / held / muted-layer notes skipped, cut at the pass
// end, 1/2/4/8 bars, overflow, sorted and validated. The loop is on ticks (6 to a step),
// the Melody has four ticks per loop tick. Only simultaneous unisons merge.
#include <cstdio>
#include <cstdlib>

#include "src/input/looper_melody_export.h"

using namespace GroovePuterLooper;
using PhraseRuntime::RuntimeSynthEventBuffer;

namespace {
int gChecks = 0;
#define CHECK(cond) do { ++gChecks; if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); std::abort(); } } while (0)

// Writes a closed note: onset step, length in steps (noteOff at onset + length).
void put(LoopLayer& layer, uint16_t tag, uint8_t lane, uint8_t note, uint8_t vel, uint8_t onset,
         uint8_t len, uint8_t pass) {
    CHECK(layer.noteOn(tag, lane, note, vel, onset, pass) != LoopLayer::Write::Full);
    if (len) CHECK(layer.noteOff(tag, onset + len, pass));
}

void testBasic() {
    LoopLayer layer;
    layer.reset();
    put(layer, 1, 0, 60, 100, 8, 2, 16);   // later onset written first: output is sorted
    put(layer, 2, 0, 64, 90, 0, 4, 16);
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 2 && out.lengthTicks == 384);
    CHECK(out.events[0].startTick == 0 && out.events[0].note == 64 && out.events[0].velocity == 90);
    CHECK(out.events[0].durationSubticks == 4u * 24u * 16u);
    CHECK(out.events[1].startTick == 8u * 24u && out.events[1].note == 60);
    CHECK(out.events[1].durationSubticks == 2u * 384u);
    CHECK(out.events[0].probability == 100 && out.events[0].flags == 0);
    CHECK(RuntimePhraseEdit::validate(out));
}

void testSkips() {
    LoopLayer layer;
    layer.reset();
    put(layer, 1, 0, 60, 100, 0, 2, 16);
    put(layer, 2, 0, 62, 100, 4, 0, 16);   // still held: length 0
    put(layer, 3, 1, 67, 100, 8, 2, 16);   // layer 2
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 2);                 // held skipped, both layers merged
    CHECK(loopToMelody(layer, 16, 1, 0x02, out) == MelodyExportResult::Ok);
    CHECK(out.count == 1 && out.events[0].note == 60);   // layer 2 muted
    CHECK(loopToMelody(layer, 16, 1, 0x01, out) == MelodyExportResult::Ok);
    CHECK(out.count == 1 && out.events[0].note == 67);   // layer 1 muted
    CHECK(loopToMelody(layer, 16, 1, 0x03, out) == MelodyExportResult::Empty);
    CHECK(out.count == 0);

    // A SHADOW note (hidden by the last undo unit) is skipped: a CLEAR hides the layer.
    CHECK(layer.clear(0));
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 1 && out.events[0].note == 67);
    CHECK(layer.undo());
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok && out.count == 3);  // CLEAR closed the held note at 1 step

    LoopLayer empty;
    empty.reset();
    CHECK(loopToMelody(empty, 16, 1, 0, out) == MelodyExportResult::Empty);
}

void testPendingPickupExport() {
    LoopLayer layer;
    layer.reset();
    layer.beginUnit();
    put(layer, 1, 0, 60, 100, 2, 1, 16);
    CHECK(layer.noteOn(2, 0, 127, 90, 15.95, 16) == LoopLayer::Write::Stored);
    CHECK(layer.noteOff(2, 15.98, 16));
    CHECK(layer.note(1).pickup() && layer.note(1).note() == 127);
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 1 && out.events[0].note == 60);
    layer.closePass(16, true);
    CHECK(!layer.note(1).pickup() && layer.note(1).note() == 127);
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 2 && out.events[0].note == 127 && out.events[1].note == 60);
}

void testCutAtPassEnd() {
    LoopLayer layer;
    layer.reset();
    // Saturated length (to the pass end) from step 6 of a 1-bar pass; and a length
    // running past the end is cut to the room left.
    LoopLayer l2;
    l2.reset();
    put(layer, 1, 0, 60, 100, 6, 0, 16);
    CHECK(layer.noteOn(2, 0, 62, 100, 12.0, 16) != LoopLayer::Write::Full);
    layer.closePass(16, false);            // the held notes end at the pass end
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 2);
    CHECK(out.events[0].startTick == 6u * 24u && out.events[0].durationSubticks == 10u * 384u);
    CHECK(out.events[1].startTick == 12u * 24u && out.events[1].durationSubticks == 4u * 384u);
    for (uint16_t i = 0; i < out.count; ++i) {
        const uint32_t end = out.events[i].startTick * 16u + out.events[i].durationSubticks;
        CHECK(end <= out.lengthTicks * 16u);
    }
    // Saturated 127 steps on an 8-bar loop from onset 100: cut to 28 steps.
    put(l2, 3, 0, 65, 80, 100, 127, 128);
    CHECK(loopToMelody(l2, 128, 8, 0, out) == MelodyExportResult::Ok);
    CHECK(out.events[0].durationSubticks == 28u * 384u);
}

void testBarLengths() {
    const uint8_t bars[] = {1, 2, 4, 8};
    for (uint8_t b : bars) {
        const uint8_t pass = static_cast<uint8_t>(b * 16);
        LoopLayer layer;
        layer.reset();
        put(layer, 1, 0, 48, 100, 0, 1, pass);
        put(layer, 2, 0, 50, 100, static_cast<uint8_t>(pass - 1), 1, pass);
        RuntimeSynthEventBuffer out;
        CHECK(loopToMelody(layer, pass, b, 0, out) == MelodyExportResult::Ok);
        CHECK(out.lengthTicks == b * 384u);
        CHECK(out.count == 2);
        CHECK(out.events[1].startTick == (pass - 1u) * 24u);
        CHECK(RuntimePhraseEdit::validate(out));
    }
    LoopLayer layer;
    layer.reset();
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 16, 3, 0, out) == MelodyExportResult::BadArgs);
    CHECK(loopToMelody(layer, 32, 1, 0, out) == MelodyExportResult::BadArgs);
}

void testSamePitchAndDuplicates() {
    LoopLayer layer;
    layer.reset();
    put(layer, 1, 0, 60, 100, 0, 8, 16);
    put(layer, 2, 0, 60, 100, 4, 2, 16);   // same pitch restarts at 4: first ends there
    put(layer, 3, 1, 60, 70, 4, 6, 16);    // same step + pitch in layer 2: exported once
    put(layer, 4, 1, 64, 70, 2, 8, 16);    // other pitch overlaps: kept (chord)
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 3);
    CHECK(out.events[0].note == 60 && out.events[0].durationSubticks == 4u * 384u);
    CHECK(out.events[1].note == 64);
    CHECK(out.events[2].note == 60 && out.events[2].startTick == 4u * 24u);
    CHECK(RuntimePhraseEdit::validate(out));
}

void testReversibleQuantization() {
    LoopLayer layer;
    layer.reset();
    // Raw attacks at ticks 2 and 4 move in opposite directions toward 0 and 6.
    for (int tick : {2, 4}) {
        CHECK(layer.noteOn(1, 0, 60, 97, tick / 6.0, 16) == LoopLayer::Write::Stored);
        CHECK(layer.noteOff(1, (tick + 2) / 6.0, 16));
    }
    auto check = [&](unsigned a, unsigned b) {
        RuntimeSynthEventBuffer melody;
        CHECK(loopToMelody(layer, 16, 1, 0, melody) == MelodyExportResult::Ok);
        CHECK(melody.count == 2);
        CHECK(melody.events[0].startTick == a * 4 && melody.events[1].startTick == b * 4);
        CHECK(melody.events[0].durationSubticks == 128 && melody.events[1].durationSubticks == 128);
        LoopPlan plan;
        CHECK(layer.buildPlanTicks(plan, 16, AnswerLength::Full, 0, 0, false, nullptr) == 2);
        CHECK(plan.notes[0].tick == a && plan.notes[1].tick == b);
        CHECK(layer.note(0).onsetTicks() == 2 && layer.note(1).onsetTicks() == 4);
    };
    check(2, 4);
    layer.setQuantizePercent(50);
    check(1, 5);
    layer.setQuantizePercent(100);
    check(0, 6);
    layer.setQuantizePercent(0);
    check(2, 4);
}

void testDenseReverseOrder() {
    LoopLayer layer;
    layer.reset();
    // 128 distinct attacks, plus a unison in a second layer at each fourth
    // onset. Equal starts must retain slot order and the first velocity.
    for (int i = 63; i >= 0; --i) {
        const uint8_t onset = 2 * i;
        put(layer, 1, 0, 71, 94, onset, 4, 128);
        put(layer, 2, 0, 60, 96, onset, 1, 128);
        if (i % 4 == 0) put(layer, 3, 1, 71, 40, onset, 1, 128);
    }
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 128, 8, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 128);
    for (int i = 0; i < 64; ++i) {
        const auto& a = out.events[2 * i];
        const auto& b = out.events[2 * i + 1];
        CHECK(a.note == 71 && a.velocity == 94 && a.startTick == 48 * i);
        CHECK(b.note == 60 && b.velocity == 96 && b.startTick == a.startTick);
        CHECK(a.durationSubticks == 2 * 384 && b.durationSubticks == 384);
    }
    CHECK(loopToMelody(layer, 128, 8, 0, out, 127) == MelodyExportResult::Overflow);
    CHECK(out.count == 0);
}

void testOverflow() {
    LoopLayer layer;
    layer.reset();
    for (uint8_t i = 0; i < 6; ++i) put(layer, static_cast<uint16_t>(i + 1), 0, static_cast<uint8_t>(40 + i), 100, i, 1, 16);
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 16, 1, 0, out, 6) == MelodyExportResult::Ok);
    CHECK(loopToMelody(layer, 16, 1, 0, out, 5) == MelodyExportResult::Overflow);
    CHECK(out.count == 0);
    // The loop can exceed the Melody's 128-event limit; reject atomically.
    LoopLayer full;
    full.reset();
    for (uint16_t i = 0; i < PhraseRuntime::kMaxSynthEvents; ++i)
        put(full, static_cast<uint16_t>(i + 1), 0, static_cast<uint8_t>(i), 100, i, 1, 128);
    CHECK(loopToMelody(full, 128, 8, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == PhraseRuntime::kMaxSynthEvents);
    CHECK(RuntimePhraseEdit::validate(out));
    put(full, 200, 0, 127, 100, 0, 1, 128);
    CHECK(loopToMelody(full, 128, 8, 0, out) == MelodyExportResult::Overflow);
    CHECK(out.count == 0);
}

// Distinct triplets remain distinct even when the pitch repeats.
void testTripletLoop() {
    LoopLayer layer;
    layer.reset();
    for (int k = 0; k < 24; ++k) {
        CHECK(layer.noteOn(1, 0, 60, 100, k * 2.0 / 3.0, 16) == LoopLayer::Write::Stored);
        CHECK(layer.noteOff(1, k * 2.0 / 3.0 + 1.0 / 3.0, 16));
    }
    RuntimeSynthEventBuffer out;
    CHECK(loopToMelody(layer, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 24 && RuntimePhraseEdit::validate(out));
    for (uint16_t i = 0; i < out.count; ++i) {
        CHECK(out.events[i].startTick == i * 16u && out.events[i].note == 60);
        CHECK(out.events[i].durationSubticks == 128u);
    }
    // Different pitches must not be displaced into chords either.
    LoopLayer arp;
    arp.reset();
    for (int k = 0; k < 24; ++k) {
        const uint8_t pitch = static_cast<uint8_t>(60 + (k % 4) * 3);
        const uint16_t tag = static_cast<uint16_t>(0x4000u | pitch);
        CHECK(arp.noteOn(tag, 0, pitch, 90, k * 2.0 / 3.0, 16) == LoopLayer::Write::Stored);
        CHECK(arp.noteOff(tag, k * 2.0 / 3.0 + 1.0 / 3.0, 16));
    }
    CHECK(loopToMelody(arp, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 24 && RuntimePhraseEdit::validate(out));
    for (uint16_t i = 0; i < out.count; ++i) {
        CHECK(out.events[i].startTick == i * 16u);
        CHECK(out.events[i].durationSubticks == 128u);
        CHECK(out.events[i].startTick * 16u + out.events[i].durationSubticks <= 384u * 16u);
        if (i > 0) CHECK(out.events[i - 1u].startTick <= out.events[i].startTick);
    }
    // Last fractional step stays inside the bar.
    LoopLayer tail;
    tail.reset();
    CHECK(tail.noteOn(1, 0, 70, 100, 15.0 + 2.0 / 3.0, 16) == LoopLayer::Write::Stored);
    CHECK(tail.noteOff(1, 16.0, 16));
    CHECK(tail.note(0).onsetTicks() == 94);
    CHECK(loopToMelody(tail, 16, 1, 0, out) == MelodyExportResult::Ok);
    CHECK(out.count == 1 && out.events[0].startTick == 376u && out.events[0].durationSubticks == 128u);
    // A nine-tick gate and the shortest possible gate.
    LoopLayer lengths;
    lengths.reset();
    CHECK(lengths.noteOn(1, 0, 50, 100, 2.0 / 6.0, 16) == LoopLayer::Write::Stored);
    CHECK(lengths.noteOff(1, 11.0 / 6.0, 16));
    CHECK(lengths.noteOn(2, 0, 52, 100, 4.0, 16) == LoopLayer::Write::Stored);
    CHECK(lengths.noteOff(2, 4.0 + 1.0 / 6.0, 16));  // one loop tick
    CHECK(loopToMelody(lengths, 16, 1, 0, out) == MelodyExportResult::Ok && out.count == 2);
    CHECK(out.events[0].startTick == 8u && out.events[0].durationSubticks == 576u);
    CHECK(out.events[1].startTick == 4u * 24u && out.events[1].durationSubticks == 64u);
    // 8 bars of 1/16T = 192 notes: over the Melody's 128 events when the
    // pitches differ or repeat. Refuse atomically in both cases.
    LoopLayer full;
    full.reset();
    for (int k = 0; k < 192; ++k) {
        const uint8_t pitch = static_cast<uint8_t>(40 + k % 7);
        const uint16_t tag = static_cast<uint16_t>(0x4000u | pitch);
        CHECK(full.noteOn(tag, 0, pitch, 90, k * 2.0 / 3.0, 128) == LoopLayer::Write::Stored);
        CHECK(full.noteOff(tag, k * 2.0 / 3.0 + 1.0 / 3.0, 128));
    }
    CHECK(loopToMelody(full, 128, 8, 0, out) == MelodyExportResult::Overflow && out.count == 0);
    full.reset();
    for (int k = 0; k < 192; ++k) {
        CHECK(full.noteOn(1, 0, 60, 90, k * 2.0 / 3.0, 128) == LoopLayer::Write::Stored);
        CHECK(full.noteOff(1, k * 2.0 / 3.0 + 1.0 / 3.0, 128));
    }
    CHECK(loopToMelody(full, 128, 8, 0, out) == MelodyExportResult::Overflow && out.count == 0);
}
}  // namespace

int main() {
    testBasic();
    testSkips();
    testPendingPickupExport();
    testCutAtPassEnd();
    testBarLengths();
    testSamePitchAndDuplicates();
    testReversibleQuantization();
    testDenseReverseOrder();
    testOverflow();
    testTripletLoop();
    std::printf("looper melody export: PASS (%d checks)\n", gChecks);
    return 0;
}
