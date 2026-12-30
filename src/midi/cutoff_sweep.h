#pragma once
#ifndef GROOVEPUTER_CUTOFF_SWEEP_H
#define GROOVEPUTER_CUTOFF_SWEEP_H

#include <cmath>
#include <cstdint>

#include "midi_realtime_word.h"
#include "midi_device_capabilities.h"

namespace GroovePuterMidi {

inline constexpr uint32_t kCutoffSendIntervalMs = 20;

// First send is immediately eligible, including after long uptime. Once a
// deadline is active, signed subtraction preserves correctness across millis()
// wrap as long as the bounded interval remains below INT32_MAX.
inline bool cutoffSendDeadlineReached(bool hasAttempted,
                                      uint32_t nowMs,
                                      uint32_t nextAttemptMs) {
    return !hasAttempted ||
           static_cast<int32_t>(nowMs - nextAttemptMs) >= 0;
}

// Zero-based MIDI channels of the two synth performance routes. They must match
// the UsbMidiRouteConfig fields used by the dispatcher (performanceSynthAChannel,
// performanceSynthBChannel); a host test checks that they agree.
inline constexpr uint8_t kSynthAChannel = 7;   // MIDI channel 8, SEQTRAK SYNTH 1
inline constexpr uint8_t kSynthBChannel = 8;   // MIDI channel 9, SEQTRAK SYNTH 2

// Controllers the synth tab may send. Each is a documented Yamaha SEQTRAK synth
// control on channels 1..11. Excluded on purpose: CC5, CC65 and CC26 (portamento
// and receiver mode, owned by the Pattern slide path), CC27..29 (the arpeggiator
// makes its own notes), CC116..119 (DX only, channel 10) and CC102..115 (assigned
// effect parameters on the master channels).
// Order is the PERFORM controller list: the tilt axes use CUTOFF (0) and RESO (3).
// RESO (CC71) is back at the user's request; it was not audible on the SEQTRAK patch
// under test, so check it on the device.
inline constexpr uint8_t kControllerCount = 11;
// The request and published words carry a 4-bit controller index: up to 16 entries.
inline constexpr uint8_t kMaxControllerIndex = 15;
// How a value is read on the wire. Centered controls are offsets around 64 in
// Yamaha's data format (64 = no change); Send and Level are plain amounts.
enum class CutoffKind : uint8_t { Centered, Send, Level };

struct CutoffController {
    uint8_t number;
    const char* name;
    uint8_t minValue;  // Yamaha's usable range; PAN is 1..127
    uint8_t maxValue;  // 127 for every controller on the synth tab
    CutoffKind kind;
    uint8_t neutral;   // what Ctrl+A sets: 64 for offsets, 0 for sends, 127 for EXPRESSION
    bool vendor;       // Yamaha-only control: sent only with the SEQTRAK profile
};
inline constexpr CutoffController kControllers[kControllerCount] = {
    {74, "CUTOFF", 0, 127, CutoffKind::Centered, 64, false},
    {91, "REVERB", 0, 127, CutoffKind::Send, 0, false},
    {94, "DELAY", 0, 127, CutoffKind::Send, 0, false},
    {71, "RESO", 0, 127, CutoffKind::Centered, 64, false},
    {7, "VOLUME", 0, 127, CutoffKind::Level, 64, false},
    {73, "ATTACK", 0, 127, CutoffKind::Centered, 64, false},
    {75, "RELEASE", 0, 127, CutoffKind::Centered, 64, false},
    {10, "PAN", 1, 127, CutoffKind::Centered, 64, false},
    // EXPRESSION (CC11): a performance level, received on every SEQTRAK track; Yamaha's
    // Reset All Controllers returns it to 127, so that is its neutral.
    {11, "EXPR", 0, 127, CutoffKind::Level, 127, false},
    // EQ HIGH / LOW (CC20 / CC21): Yamaha's documented range is 40..88 around 64; they
    // are vendor controls, sent only with the SEQTRAK profile.
    {20, "EQ HI", 40, 88, CutoffKind::Centered, 64, true},
    {21, "EQ LO", 40, 88, CutoffKind::Centered, 64, true},
};

// The neutral value of a Centered controller is 64; the other kinds have none.
inline constexpr uint8_t kCenteredNeutral = 64;
inline constexpr bool hasNeutral(CutoffKind kind) { return kind == CutoffKind::Centered; }

// Sweep lengths the user can choose, in bars. Musically they divide a phrase evenly;
// 16 and 32 bars are for long passes.
inline constexpr uint8_t kDurationCount = 6;
inline constexpr uint8_t kDurations[kDurationCount] = {1, 2, 4, 8, 16, 32};
inline constexpr uint8_t kMaxSweepBars = 32;
inline constexpr uint8_t kDefaultDurationIndex = 2;   // four bars

// The value a controller can carry on the wire: clamped to its usable range. The
// dispatcher and the output both use it, so a delivered check compares like with like.
inline uint8_t clampForController(int index, uint8_t value) {
    if (index < 0) return value;
    const uint8_t minimum = kControllers[index].minValue;
    const uint8_t maximum = kControllers[index].maxValue;
    if (value < minimum) return minimum;
    return value > maximum ? maximum : value;
}

// Index of a controller number in kControllers, or -1 when it is not allowed.
inline int controllerIndex(uint8_t number) {
    for (uint8_t i = 0; i < kControllerCount; ++i) {
        if (kControllers[i].number == number) return i;
    }
    return -1;
}

// Whether controller `index` is offered for `profile`. Vendor-only controls
// (EQ HI/LO) are gated by the profile's vendorSpecificControls capability.
inline constexpr bool controllerOfferedForProfile(int index,
                                                  MidiDeviceProfile profile) {
    return index >= 0 && index < kControllerCount &&
           (!kControllers[index].vendor ||
            midiDeviceCapabilitiesForProfile(profile).vendorSpecificControls);
}

// Single-controller sweep over a fixed musical span. Pure state machine: it takes
// the project's bar position as input and never reads a timer. Two shapes:
// RAMP goes from the held value to the target over the span; RETURN goes there
// over the first half and back to the start over the second half.
class CutoffSweep {
public:
    static constexpr uint8_t kMaxValue = 127;

    // Manual change: sets the held value and cancels any sweep. Returns the value
    // the caller should send, or false when it is unchanged.
    bool setManual(uint8_t value, uint8_t& send) {
        cancel();
        value = clamp(value);
        if (value == value_ && sentOnce_) return false;
        value_ = value;
        sentOnce_ = true;
        send = value;
        return true;
    }

    // Sets the held value without a sweep (used when another controller is selected).
    void restore(uint8_t value) {
        cancel();
        value_ = clamp(value);
        sentOnce_ = true;
    }

    // Starts a sweep from the held value to `target`. The start value is captured
    // here, so the ramp begins where the user left it.
    void begin(uint8_t target, double startBar, bool returning, uint8_t bars = 4) {
        startValue_ = value_;
        target_ = clamp(target);
        startBar_ = startBar;
        returning_ = returning;
        bars_ = bars == 0 ? 4 : bars;
        active_ = true;
    }

    // Called on stop or on a disconnect. The held value stays where it is.
    void cancel() { active_ = false; }

    bool active() const { return active_; }
    bool returning() const { return returning_; }
    uint8_t value() const { return value_; }
    uint8_t origin() const { return startValue_; }
    uint8_t destination() const { return target_; }
    double startBar() const { return startBar_; }
    uint8_t bars() const { return bars_; }

    // Called with the current bar position. Returns true and sets `send` when the
    // rounded value changed since the last value. Finishing sends the end value
    // once, then the sweep is inactive and never sends again.
    bool poll(double nowBar, uint8_t& send) {
        if (!active_) return false;
        double elapsed = nowBar - startBar_;
        if (elapsed < 0.0) elapsed = 0.0;
        const double span = static_cast<double>(bars_);
        const double from = static_cast<double>(startValue_);
        const double to = static_cast<double>(target_);
        uint8_t next = value_;
        if (elapsed >= span) {
            next = returning_ ? startValue_ : target_;
            active_ = false;
        } else if (returning_) {
            const double half = span / 2.0;
            if (elapsed < half) {
                next = ramp(from, to, elapsed / half);
            } else {
                next = ramp(to, from, (elapsed - half) / half);
            }
        } else {
            next = ramp(from, to, elapsed / span);
        }
        if (next == value_ && sentOnce_) return false;
        value_ = next;
        sentOnce_ = true;
        send = next;
        return true;
    }

private:
    static uint8_t clamp(uint8_t v) { return v > kMaxValue ? kMaxValue : v; }

    // Linear step from a to b at ratio r, rounded toward a so the far end is only
    // reached when the leg completes, never a fraction of a bar early.
    static uint8_t ramp(double a, double b, double r) {
        const double raw = a + (b - a) * r;
        const double rounded = b >= a ? std::floor(raw) : std::ceil(raw);
        return clamp(static_cast<uint8_t>(rounded < 0.0 ? 0.0 : rounded));
    }

    uint8_t value_{64};
    uint8_t startValue_{64};
    uint8_t target_{110};
    double startBar_{0.0};
    bool active_{false};
    bool returning_{false};
    bool sentOnce_{false};
    uint8_t bars_{4};
};

// Transport facts the automation needs, copied from the project timeline snapshot.
struct CutoffTransportView {
    bool valid{false};
    bool playing{false};
    uint32_t epoch{0};   // changes on every Start, restart or Continue
    double bar{0.0};    // absolute bar position of the project
};

// Drives a CutoffSweep from musical time for the selected controller. Stop cancels
// the sweep and keeps the held value; a new epoch (Start or Continue) cancels it
// too, so nothing resumes or restarts by itself.
class CutoffAutomation {
public:
    // Manual edit: cancels any sweep and makes the value known. The value is
    // delivered by the dispatcher's level check, not by this return value.
    bool manual(uint8_t value, uint8_t& send) {
        known_ = true;
        return sweep_.setManual(value, send);
    }

    // Selects a controller's held value without sending it. `known` is that
    // controller's own knowledge; an unknown controller stays silent until set.
    void restore(uint8_t value, bool known) {
        sweep_.restore(value);
        known_ = known;
    }

    // The receiver's value is known only after the user has set one: a fresh
    // device never gets an unsolicited CC.
    bool known() const { return known_; }

    // Starts a sweep from the held value. Only while the transport plays and the
    // value is known; a sweep is never armed for a later Start.
    bool startSweep(uint8_t target, const CutoffTransportView& t, bool returning,
                    uint8_t bars = 4) {
        if (!known_ || !t.valid || !t.playing) return false;
        // The sweep runs on its own bar axis: it starts at zero and advances only by
        // the bars the transport really passes (see tick). The project's bar counter
        // may reset (a loop, an epoch bump) and must not move the sweep backwards.
        sweep_.begin(target, 0.0, returning, bars);
        lastBar_ = t.bar;
        elapsed_ = 0.0;
        return true;
    }

    void cancelSweep() { sweep_.cancel(); }

    // Returns true and sets `send` when the held value changed on this pass. STOP
    // cancels; an epoch change during play does not, because the bar counter can
    // reset without the transport stopping.
    bool tick(const CutoffTransportView& t, uint8_t& send) {
        if (!t.valid || !t.playing) {
            sweep_.cancel();
            return false;
        }
        if (sweep_.active()) {
            // Count forward progress only. A backwards jump is a reset of the bar
            // counter, not time passing, so it is skipped. A forward jump is counted up
            // to the sweep's own maximum (kMaxSweepBars); anything more is a gap, not music.
            const double delta = t.bar - lastBar_;
            if (delta > 0.0 && delta < static_cast<double>(kMaxSweepBars)) elapsed_ += delta;
            lastBar_ = t.bar;
        }
        return sweep_.poll(elapsed_, send);
    }

    // Immutable endpoints and shape of the running sweep, plus its musical phase.
    uint32_t curve() const {
        if (!sweep_.active()) return 0;
        const auto phase = static_cast<uint32_t>(elapsed_ * 128 / sweep_.bars());
        return sweep_.origin() | (sweep_.destination() << 7) |
               (sweep_.returning() ? 1u << 14 : 0u) | (sweep_.bars() << 15) | (phase << 21);
    }
    bool sweepActive() const { return sweep_.active(); }
    bool returning() const { return sweep_.returning(); }
    uint8_t value() const { return sweep_.value(); }

    // Whole bars of the sweep that have passed at `nowBar`, 0..its length. Read
    // only: zero when no sweep is running.
    uint8_t barsElapsed(double nowBar) const {
        (void)nowBar;  // progress comes from the sweep's own axis, not the bar counter
        if (!sweep_.active()) return 0;
        if (elapsed_ >= static_cast<double>(sweep_.bars())) return sweep_.bars();
        return static_cast<uint8_t>(elapsed_);
    }

private:
    CutoffSweep sweep_;
    double lastBar_{0.0};
    double elapsed_{0.0};
    bool known_{false};
};

// Controller state of one synth voice. Every controller keeps its own held value and
// known flag. One CutoffAutomation runs at a time, on the controller it was started
// for (the owner). The user edits the selected controller, which may differ from the
// owner: then the sweep keeps running on the owner while the selected one is changed.
// A new sweep or a manual edit of a controller that is not the owner takes ownership.
class CutoffVoice {
public:
    struct Level {
        uint8_t index;
        uint8_t value;
    };

    // Chooses the controller the user edits. A running sweep keeps running.
    void select(uint8_t next) {
        if (next < kControllerCount) selected_ = next;
    }
    uint8_t selected() const { return selected_; }
    uint8_t owner() const { return owner_; }
    uint32_t curve() const { return automation_.curve(); }
    bool sweeping() const { return automation_.sweepActive(); }

    // A default for a controller that has no value yet (TILT gives REVERB and DELAY 0,
    // VOLUME 100 while it is on). It keeps a value that is already set, and it does not
    // select, claim or move a running sweep.
    void setDefault(uint8_t index, uint8_t value) {
        if (index >= kControllerCount) return;
        if (index == owner_) {
            if (!automation_.known()) automation_.restore(clampForController(index, value), true);
            return;
        }
        if (!known_[index]) {
            held_[index] = clampForController(index, value);
            known_[index] = true;
        }
    }

    // Manual edit of the selected controller. A sweep on another controller keeps going.
    void manual(uint8_t value) {
        const uint8_t v = clampForController(selected_, value);
        if (sweeping() && selected_ != owner_) {
            held_[selected_] = v;
            known_[selected_] = true;
            return;
        }
        claim();
        uint8_t send = 0;
        (void)automation_.manual(v, send);
    }

    // Starts a sweep on the selected controller. A sweep on another controller stops.
    bool startSweep(uint8_t target, const CutoffTransportView& t, bool returning, uint8_t bars) {
        claim();
        return automation_.startSweep(target, t, returning, bars);
    }

    void cancelSweep() { automation_.cancelSweep(); }

    // Advances the owner's sweep. Returns true when its level changed.
    bool tick(const CutoffTransportView& t) {
        uint8_t send = 0;
        return automation_.tick(t, send);
    }

    // The selected controller's value and whether the user has set it.
    uint8_t value() const { return heldValue(selected_); }
    bool known() const { return heldKnown(selected_); }
    uint8_t barsElapsed(double nowBar) const { return automation_.barsElapsed(nowBar); }

    // Levels the wire must hold now: the owner's (a running sweep, or its last value
    // once the sweep has finished, so its final step is still delivered), and the
    // selected controller's when it is not the owner. Returns how many were written.
    uint8_t levels(Level out[2]) const {
        uint8_t n = 0;
        if (automation_.known()) {
            out[n++] = {owner_, clampForController(owner_, automation_.value())};
        }
        if (selected_ != owner_ && heldKnown(selected_)) {
            out[n++] = {selected_, clampForController(selected_, held_[selected_])};
        }
        return n;
    }

    // The level of any controller the user has set (known), whether or not it is the
    // owner or the selected one. Read only. Used to lay an offset over a controller
    // the voice is not currently serving (tilt); false for an unknown controller.
    bool levelFor(uint8_t index, Level& out) const {
        if (index >= kControllerCount || !heldKnown(index)) return false;
        out = {index, clampForController(index, heldValue(index))};
        return true;
    }

private:
    uint8_t heldValue(uint8_t index) const {
        return index == owner_ ? automation_.value() : held_[index];
    }
    bool heldKnown(uint8_t index) const {
        return index == owner_ ? automation_.known() : known_[index];
    }

    // Makes the automation serve the selected controller. A sweep on the old owner
    // stops and keeps its value in that owner's slot.
    void claim() {
        if (owner_ == selected_) return;
        held_[owner_] = automation_.value();
        known_[owner_] = automation_.known();
        automation_.cancelSweep();
        owner_ = selected_;
        automation_.restore(held_[owner_], known_[owner_]);
    }

    CutoffAutomation automation_;
    uint8_t held_[kControllerCount]{};
    bool known_[kControllerCount]{};
    uint8_t selected_{0};
    uint8_t owner_{0};
};

// UI-to-dispatcher request word. Only the UI writes requests; only the dispatcher
// reads them. Layout: bits 0..6 value, bits 7..9 op, bits 10..13 controller index
// (up to 16 controllers), bits 14..31 sequence (non-zero, so repeated requests are distinct).
struct CutoffRequest {
    enum Op : uint8_t {
        kNone = 0,
        kManual = 1,
        kStartSweep = 2,
        kCancelSweep = 3,
        kSelectController = 4,
        kSetShape = 5,     // value 0 = RAMP, 1 = RETURN
        kSetDuration = 6,  // value = index into kDurations
    };

    static uint32_t encode(Op op, uint8_t value, uint32_t sequence, uint8_t controller = 0) {
        const uint32_t seq = (sequence & 0x3FFFFu) == 0u ? 1u : (sequence & 0x3FFFFu);
        return (seq << 14u) | ((static_cast<uint32_t>(controller) & 0xFu) << 10u) |
               ((static_cast<uint32_t>(op) & 0x7u) << 7u) | (value & 0x7Fu);
    }
    static Op op(uint32_t word) { return static_cast<Op>((word >> 7u) & 0x7u); }
    static uint8_t value(uint32_t word) { return static_cast<uint8_t>(word & 0x7Fu); }
    static uint8_t controller(uint32_t word) { return static_cast<uint8_t>((word >> 10u) & 0xFu); }
    static uint32_t sequence(uint32_t word) { return word >> 14u; }
};

// Shared, portable channel between the UI and the MIDI dispatcher for one synth.
// The UI is the only writer of requests; the dispatcher is the only writer of the
// published state. The same words on the device and in SDL.
class CutoffControlChannel {
public:
    // UI task only.
    void request(CutoffRequest::Op op, uint8_t value, uint8_t controller = 0) {
        ++sequence_;
        request_.storeRelease(CutoffRequest::encode(op, value, sequence_, controller));
    }

    // Dispatcher only.
    uint32_t loadRequest() const { return request_.loadAcquire(); }

    // Layout: bits 0..6 value, bit 7 sweeping, bits 8..13 bars elapsed (0..32),
    // bit 14 known, bits 15..18 selected controller index (up to 16), bit 19 RETURN
    // shape, bits 20..22 duration index, bits 23..26 sweep owner index. value and known
    // belong to the selected controller; sweeping and bars elapsed belong to the
    // owner, which may be another controller.
    void publish(uint8_t value, bool sweeping, uint8_t barsElapsed, bool known,
                 uint8_t controller, bool returning, uint8_t durationIndex = kDefaultDurationIndex,
                 uint8_t owner = 0xFFu) {
        if (owner == 0xFFu) owner = controller;
        published_.storeRelease(static_cast<uint32_t>(value & 0x7Fu) |
                                (sweeping ? 0x80u : 0u) |
                                (static_cast<uint32_t>(barsElapsed & 0x3Fu) << 8u) |
                                (known ? 0x4000u : 0u) |
                                (static_cast<uint32_t>(controller & 0xFu) << 15u) |
                                (returning ? 0x80000u : 0u) |
                                (static_cast<uint32_t>(durationIndex & 0x7u) << 20u) |
                                (static_cast<uint32_t>(owner & 0xFu) << 23u));
    }

    // Dispatcher publishes held CC levels in groups of four. Zero means unknown.
    void publishKnobs(const CutoffVoice& voice) {
        for (int base = 0; base < kControllerCount; base += 4) {
            uint32_t word = 0;
            for (int i = 0; i < 4 && base + i < kControllerCount; ++i) {
                CutoffVoice::Level level{};
                if (voice.levelFor(base + i, level))
                    word |= (uint32_t(level.value) + 1u) << (8 * i);
            }
            auto& slot = knobs_[base / 4];
            if (slot.loadRelaxed() != word) slot.storeRelease(word);
        }
        const auto curve = voice.curve();
        if (curve_.loadRelaxed() != curve) curve_.storeRelease(curve);
    }
    int knobValue(unsigned i) const {
        if (i >= kControllerCount) return -1;
        return int((knobs_[i / 4].loadAcquire() >> (8 * (i % 4))) & 255u) - 1;
    }
    uint32_t curve() const { return curve_.loadAcquire(); }

    // Any task.
    uint8_t value() const { return static_cast<uint8_t>(published_.loadAcquire() & 0x7Fu); }
    bool sweeping() const { return (published_.loadAcquire() & 0x80u) != 0u; }
    uint8_t barsElapsed() const { return static_cast<uint8_t>((published_.loadAcquire() >> 8u) & 0x3Fu); }
    bool known() const { return (published_.loadAcquire() & 0x4000u) != 0u; }
    uint8_t controller() const { return static_cast<uint8_t>((published_.loadAcquire() >> 15u) & 0xFu); }
    bool returning() const { return (published_.loadAcquire() & 0x80000u) != 0u; }
    uint8_t durationIndex() const { return static_cast<uint8_t>((published_.loadAcquire() >> 20u) & 0x7u); }
    uint8_t owner() const { return static_cast<uint8_t>((published_.loadAcquire() >> 23u) & 0xFu); }

private:
    MidiRealtimeWord request_;
    MidiRealtimeWord published_;
    MidiRealtimeWord knobs_[(kControllerCount + 3) / 4], curve_;
    uint32_t sequence_{0};
};

// Dispatcher-owned state for one synth. A manual move and its controller
// travel in one word, even when the cursor moved since the previous pass.
struct CutoffVoiceControl {
    CutoffVoice control;
    bool returning{false};
    uint8_t durationIndex{kDefaultDurationIndex};

    void apply(uint32_t request, const CutoffTransportView& view) {
        using Request = CutoffRequest;
        const uint8_t wanted = Request::controller(request);
        const uint8_t value = Request::value(request);
        switch (Request::op(request)) {
            case Request::kSelectController:
                control.select(wanted);
                break;
            case Request::kManual:
            case Request::kStartSweep:
                if (wanted >= kControllerCount) break;
                control.select(wanted);
                if (Request::op(request) == Request::kManual) control.manual(value);
                else (void)control.startSweep(value, view, returning, kDurations[durationIndex]);
                break;
            case Request::kCancelSweep:
                control.cancelSweep();
                break;
            case Request::kSetShape:
                returning = value != 0;
                break;
            case Request::kSetDuration:
                if (value < kDurationCount) durationIndex = value;
                break;
            case Request::kNone:
                break;
        }
    }
};

// UI slots 0 and 1 are Synth A/B. Slot 2 controls the sequenced DX route.
inline constexpr uint8_t kDxControlVoice = 2;
inline constexpr uint8_t kCutoffVoiceCount = kDxControlVoice + 1;
inline CutoffControlChannel gCutoffControl[kCutoffVoiceCount];

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_CUTOFF_SWEEP_H
