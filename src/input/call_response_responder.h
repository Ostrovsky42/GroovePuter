#pragma once
#ifndef GROOVEPUTER_CALL_RESPONSE_RESPONDER_H
#define GROOVEPUTER_CALL_RESPONSE_RESPONDER_H

#include <cstdint>

#include "call_response_planner.h"
#include "musical_event_router.h"

// CALL/RESPONSE phase 1: plays one ResponsePlan through the existing router.
//
// Ownership: the responder keeps its own fixed 16-note table (not
// PerformanceKeyboard::scheduled_), so cancelling the answer never touches the
// arpeggiator or any other pending PERFORM output, and the keyboard's own
// clearScheduled()/stopGeneratedOutput() can never drop an answer NoteOff.
//
// Output: source Arpeggiator (an existing generated-performance source, no new
// output owner), target Dx by default. Dx is external-only: InternalSynthOutput
// ignores it, UsbMidiOutput sends it on the PERFORM DX MIDI route (USB + DIN via
// the tee transport). Main loop only; no allocation, no locks.
//
// Phase 3: an explicit answer channel (1..16, PARTNER CHAN) sends the notes with
// kMusicalEventWireChannel and channel = wire channel, so UsbMidiOutput plays
// them on its own answer lane on that channel instead of the DX route. The
// channel is latched per answer: every NoteOff (also on cancel) goes to the
// channel of its NoteOn even if the setting changes meanwhile.
namespace GroovePuterCallResponse {

inline uint32_t answerStepDueMicros(uint32_t originMicros, uint32_t sixteenthMicros,
                                    uint32_t step) {
    return originMicros + step * sixteenthMicros;
}

// A due time on a finer grid: unit `unit` of `unitsPerSixteenth` to a sixteenth.
// Computed from the whole sixteenth every time (never from a truncated unit
// length), so the error is below 1 us at any unit and does not add up; a unit
// on a whole step is exactly answerStepDueMicros.
inline uint32_t answerGridDueMicros(uint32_t originMicros, uint32_t sixteenthMicros,
                                    uint32_t unit, uint32_t unitsPerSixteenth) {
    return originMicros + static_cast<uint32_t>(
        static_cast<uint64_t>(unit) * sixteenthMicros / unitsPerSixteenth);
}

class ResponsePlayer {
public:
    void setRouter(MusicalEventRouter* router) { router_ = router; }
    void setTarget(MusicalEventTarget target) {
        if (target == target_) return;
        (void)cancel();
        target_ = target;
    }
    MusicalEventTarget target() const { return target_; }

    // 0 = follow the PERFORM DX route (phase 1/2 output, default), 1..16 = MIDI
    // channel of the answer lane. Takes effect at the next answer.
    static constexpr uint8_t kFollowDx = 0;
    void setWireChannel(uint8_t channel1Based) {
        wireChannel_ = channel1Based > 16 ? 16 : channel1Based;
    }
    uint8_t wireChannel() const { return wireChannel_; }
    uint8_t activeWireChannel() const { return activeWireChannel_; }

    // originMicros = time of answer step 0. Replaces (cancels) a running answer.
    bool start(const ResponsePlan& plan, uint32_t originMicros, uint32_t sixteenthMicros,
               bool loopLane = false) {
        (void)cancel();
        if (plan.count == 0 || sixteenthMicros == 0) return false;
        for (uint8_t i = 0; i < plan.count && i < ResponsePlan::kCapacity; ++i) {
            const ResponseNote& note = plan.notes[i];
            Slot& slot = slots_[i];
            slot.onMicros = answerStepDueMicros(originMicros, sixteenthMicros, note.step);
            slot.offMicros = answerStepDueMicros(originMicros, sixteenthMicros,
                                                 static_cast<uint32_t>(note.step) + note.length);
            slot.note = note.note;
            slot.velocity = note.velocity < 1 ? 1 : note.velocity;
            slot.state = State::Pending;
        }
        count_ = plan.count;
        activeWireChannel_ = wireChannel_;
        activeLoopLane_ = loopLane;
        activeTarget_ = target_;
        playedThisAnswer_ = 0;
        ++answersStarted_;
        return true;
    }

    // The same, for notes on a finer grid (the LOOPER: 6 ticks to a sixteenth).
    // Note is any type with tick, length (both in units), note and velocity.
    // The slots, service() and cancel() are shared with start().
    template <typename Note>
    bool startGrid(const Note* notes, uint8_t count, uint32_t originMicros,
                   uint32_t sixteenthMicros, uint32_t unitsPerSixteenth, bool loopLane = false,
                   uint16_t gridOffset = 0, MusicalEventTarget gridTarget = MusicalEventTarget::Dx) {
        (void)cancel();
        if (!notes || count == 0 || sixteenthMicros == 0 || unitsPerSixteenth == 0) return false;
        if (count > ResponsePlan::kCapacity) count = ResponsePlan::kCapacity;
        for (uint8_t i = 0; i < count; ++i) {
            const Note& note = notes[i];
            Slot& slot = slots_[i];
            slot.onMicros = answerGridDueMicros(originMicros, sixteenthMicros, static_cast<uint32_t>(gridOffset) + note.tick,
                                                unitsPerSixteenth);
            slot.offMicros = answerGridDueMicros(originMicros, sixteenthMicros,
                                                 static_cast<uint32_t>(gridOffset) + note.tick + note.length,
                                                 unitsPerSixteenth);
            slot.note = note.note;
            slot.velocity = note.velocity < 1 ? 1 : note.velocity;
            slot.state = State::Pending;
        }
        count_ = count;
        activeWireChannel_ = wireChannel_;
        activeLoopLane_ = loopLane;
        activeTarget_ = loopLane ? gridTarget : target_;
        playedThisAnswer_ = 0;
        ++answersStarted_;
        return true;
    }

    // Release due notes first, before starting any new notes in this pass.
    void service(uint32_t nowMicros) {
        if (count_ == 0) return;
        bool anyLeft = false;
        for (uint8_t i = 0; i < count_; ++i) {
            Slot& slot = slots_[i];
            if (slot.state == State::Sounding && due(nowMicros, slot.offMicros)) {
                emit(MusicalEventType::NoteOff, slot.note, 0);
                slot.state = State::Done;
            }
        }
        for (uint8_t i = 0; i < count_; ++i) {
            Slot& slot = slots_[i];
            if (slot.state == State::Pending && due(nowMicros, slot.onMicros)) {
                if (due(nowMicros, slot.offMicros)) {
                    slot.state = State::Done;  // too late to have any length: skip
                    ++staleDrops_;
                } else {
                    // A later instance of the same pitch replaces the old one.
                    // Retire its slot so its scheduled release cannot cut the
                    // new note short, including when layers overlap.
                    for (uint8_t j = 0; j < count_; ++j) {
                        Slot& previous = slots_[j];
                        if (previous.state == State::Sounding && previous.note == slot.note) {
                            emit(MusicalEventType::NoteOff, previous.note, 0);
                            previous.state = State::Done;
                        }
                    }
                    emit(MusicalEventType::NoteOn, slot.note, slot.velocity);
                    slot.state = State::Sounding;
                    ++playedThisAnswer_;
                }
            }
            if (slot.state != State::Done) anyLeft = true;
        }
        if (!anyLeft) count_ = 0;
    }

    // Drops pending NoteOns and releases sounding notes now. Returns the number
    // of NoteOffs sent. Idempotent.
    uint8_t cancel() {
        if (count_ == 0) return 0;
        uint8_t released = 0;
        bool hadPending = false;
        for (uint8_t i = 0; i < count_; ++i) {
            Slot& slot = slots_[i];
            if (slot.state == State::Sounding) {
                emit(MusicalEventType::NoteOff, slot.note, 0);
                ++released;
            } else if (slot.state == State::Pending) {
                hadPending = true;
            }
            slot.state = State::Done;
        }
        count_ = 0;
        if (hadPending || released > 0) {
            ++answersCancelled_;
            lastCancelPlayed_ = playedThisAnswer_;
        }
        return released;
    }

    bool active() const { return count_ != 0; }
    uint8_t soundingCount() const {
        uint8_t n = 0;
        for (uint8_t i = 0; i < count_; ++i) if (slots_[i].state == State::Sounding) ++n;
        return n;
    }
    uint32_t answersStarted() const { return answersStarted_; }
    uint32_t answersCancelled() const { return answersCancelled_; }
    uint8_t lastCancelPlayed() const { return lastCancelPlayed_; }
    uint32_t staleDrops() const { return staleDrops_; }

private:
    enum class State : uint8_t { Done = 0, Pending, Sounding };
    struct Slot {
        uint32_t onMicros{0};
        uint32_t offMicros{0};
        uint8_t note{0};
        uint8_t velocity{0};
        State state{State::Done};
    };

    static bool due(uint32_t now, uint32_t at) {
        return static_cast<int32_t>(now - at) >= 0;
    }

    void emit(MusicalEventType type, uint8_t note, uint8_t velocity) {
        if (!router_) return;
        const bool lane = activeWireChannel_ != kFollowDx;
        if (activeLoopLane_ && activeTarget_ != MusicalEventTarget::Dx) {
            // On a percussion take the pool stores the lane as its pitch so
            // simultaneous pads keep independent gates. Restore the live map.
            const bool drums = activeTarget_ == MusicalEventTarget::Drums;
            router_->route(MusicalEvent{type, MusicalEventSource::Arpeggiator, activeTarget_,
                static_cast<uint8_t>(drums ? note : 0), static_cast<uint8_t>(drums ? 60 : note),
                velocity, kMusicalEventLoopLane});
            return;
        }
        router_->route(MusicalEvent{type, MusicalEventSource::Arpeggiator, activeTarget_,
                                    static_cast<uint8_t>(lane ? activeWireChannel_ - 1u : 0u),
                                    note, velocity,
                                    static_cast<uint8_t>((lane ? kMusicalEventWireChannel : kMusicalEventAnswerFollowDx) |
                                                         (activeLoopLane_ ? kMusicalEventLoopLane : 0u))});
    }

    MusicalEventRouter* router_{nullptr};
    Slot slots_[ResponsePlan::kCapacity]{};
    uint32_t answersStarted_{0};
    uint32_t answersCancelled_{0};
    uint32_t staleDrops_{0};
    uint8_t count_{0};
    uint8_t playedThisAnswer_{0};
    uint8_t lastCancelPlayed_{0};
    uint8_t wireChannel_{kFollowDx};
    uint8_t activeWireChannel_{kFollowDx};
    bool activeLoopLane_{false};
    // Non-zero default: the owning singleton is in .dram0.data instead of .bss
    // (same DRAM, a few hundred bytes of flash for the initial image).
    MusicalEventTarget target_{MusicalEventTarget::Dx};
    MusicalEventTarget activeTarget_{MusicalEventTarget::Dx};
};

}  // namespace GroovePuterCallResponse

#endif  // GROOVEPUTER_CALL_RESPONSE_RESPONDER_H
