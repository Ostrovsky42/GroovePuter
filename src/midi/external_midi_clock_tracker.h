#pragma once
#ifndef GROOVEPUTER_EXTERNAL_MIDI_CLOCK_TRACKER_H
#define GROOVEPUTER_EXTERNAL_MIDI_CLOCK_TRACKER_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace GroovePuterMidi {

enum class ExternalClockLockState : uint8_t {
    Waiting = 0,
    Locking,
    Locked,
    Hold,
    Lost,
};

struct ExternalClockEstimate {
    ExternalClockLockState state{ExternalClockLockState::Waiting};
    bool transportRunning{false};
    bool validTempo{false};
    // bpmQ16 is the bounded drive tempo applied to the local sequencer. The
    // source value remains separate so UI/diagnostics report SEQTRAK tempo
    // rather than the small PLL correction.
    uint32_t bpmQ16{0};
    uint32_t sourceBpmQ16{0};
    uint32_t filteredPulsePeriodUs{0};
    uint32_t transportEpoch{0};
    uint64_t pulseCount{0};
    double absoluteProjectSteps{0.0};
    double phaseErrorSteps{0.0};
    double phaseCorrectionSteps{0.0};
};

// Tracks USB MIDI Timing Clock without allocating or touching the audio engine.
// MidiDispatchTask timestamps F8 pulses; AudioTask owns this tracker and applies
// its estimate only at render-block boundaries.
class ExternalMidiClockTracker {
public:
    static constexpr uint32_t kMinimumPulsePeriodUs = 8000;
    static constexpr uint32_t kMaximumPulsePeriodUs = 550000;
    static constexpr uint32_t timeoutForPeriodUs(uint32_t period) {
        // Without a measured period, allow even the slowest supported clock.
        return period ? std::max<uint32_t>(4u * period, 250000u) : 2u * kMaximumPulsePeriodUs;
    }
    static constexpr uint32_t kIntervalsToLock = 6;
    static constexpr std::size_t kMedianWindow = 5;
    static constexpr double kProjectStepsPerClockPulse = 1.0 / 6.0;
    // USB delivers F8 on 1 ms frame boundaries, so one pulse interval at
    // 128 BPM (19.5 ms) is only known to about 5%. The tempo is measured
    // across up to two beats of accepted pulses instead: the same 1 ms error
    // spread over ~940 ms is ~0.1%.
    static constexpr std::size_t kBaselineAnchors = 48;
    // A short span that disagrees with the long baseline by more than this
    // is a real tempo change, not USB jitter: restart the baseline from it.
    static constexpr std::size_t kTempoChangeSpanPulses = 6;
    static constexpr double kTempoChangeRatio = 0.04;

    void reset() {
        *this = ExternalMidiClockTracker{};
    }

    // observedPulseCount tells the tracker how many actual F8 packets were
    // coalesced into this timestamp/ordinal observation. The ordinal gap still
    // advances musical phase in full, while pulseGaps counts only pulses that
    // were not present in the queue at all.
    bool onClock(uint32_t timestampMicros,
                 uint32_t pulseOrdinal,
                 uint32_t observedPulseCount = 1u) {
        if (observedPulseCount == 0) observedPulseCount = 1u;
        if (!havePhasePulse_) {
            havePhasePulse_ = true;
            haveTimingPulse_ = true;
            lastPhasePulseOrdinal_ = pulseOrdinal;
            lastTimingPulseOrdinal_ = pulseOrdinal;
            lastTimingPulseMicros_ = timestampMicros;
            lastObservedPulseMicros_ = timestampMicros;
            pulseCount_ += observedPulseCount;
            advancePhase(observedPulseCount);
            pushAnchor(timestampMicros, pulseOrdinal);
            if (state_ == ExternalClockLockState::Waiting || state_ == ExternalClockLockState::Lost) {
                state_ = ExternalClockLockState::Locking;
            }
            return false;
        }

        const uint32_t phaseGap = pulseOrdinal - lastPhasePulseOrdinal_;
        if (phaseGap == 0) {
            ++intervalOutliers_;
            return false;
        }
        lastPhasePulseOrdinal_ = pulseOrdinal;
        lastObservedPulseMicros_ = timestampMicros;
        pulseCount_ += phaseGap;
        if (phaseGap > observedPulseCount) {
            pulseGaps_ += phaseGap - observedPulseCount;
        }
        advancePhase(phaseGap);

        if (!haveTimingPulse_) {
            haveTimingPulse_ = true;
            lastTimingPulseOrdinal_ = pulseOrdinal;
            lastTimingPulseMicros_ = timestampMicros;
            return false;
        }

        const uint32_t timingGap = pulseOrdinal - lastTimingPulseOrdinal_;
        const uint32_t elapsedUs = timestampMicros - lastTimingPulseMicros_;
        if (timingGap == 0 || elapsedUs == 0) {
            ++intervalOutliers_;
            return false;
        }

        const uint32_t perPulseUs = static_cast<uint32_t>(
            (static_cast<uint64_t>(elapsedUs) + timingGap / 2u) /
            timingGap);
        if (perPulseUs < kMinimumPulsePeriodUs ||
            perPulseUs > kMaximumPulsePeriodUs) {
            // The F8 pulse remains musically real and has already advanced the
            // phase ordinal, but its timestamp is not allowed to poison the
            // accepted tempo anchor or median window.
            ++intervalOutliers_;
            consecutiveValidIntervals_ = 0;
            anchorCount_ = 0;
            if (state_ != ExternalClockLockState::Lost) {
                state_ = ExternalClockLockState::Locking;
            }
            return false;
        }

        lastTimingPulseOrdinal_ = pulseOrdinal;
        lastTimingPulseMicros_ = timestampMicros;
        intervals_[intervalWriteIndex_] = perPulseUs;
        intervalWriteIndex_ = (intervalWriteIndex_ + 1u) % kMedianWindow;
        if (intervalCount_ < kMedianWindow) ++intervalCount_;
        pushAnchor(timestampMicros, pulseOrdinal);

        uint32_t baseline = 0;
        if (baselinePeriod(baseline)) {
            uint32_t recent = 0;
            if (recentPeriod(recent) &&
                std::fabs(static_cast<double>(recent) - baseline) >
                    kTempoChangeRatio * baseline) {
                keepNewestAnchors(kTempoChangeSpanPulses + 1u);
                baseline = recent;
            }
            filteredPulsePeriodUs_ = baseline;
        } else {
            const uint32_t median = medianInterval();
            if (filteredPulsePeriodUs_ == 0) {
                filteredPulsePeriodUs_ = median;
            } else {
                const int64_t delta = static_cast<int64_t>(median) -
                                      filteredPulsePeriodUs_;
                filteredPulsePeriodUs_ = static_cast<uint32_t>(
                    static_cast<int64_t>(filteredPulsePeriodUs_) + delta / 8);
            }
        }

        if (consecutiveValidIntervals_ < UINT32_MAX) {
            ++consecutiveValidIntervals_;
        }
        state_ = consecutiveValidIntervals_ >= kIntervalsToLock
            ? ExternalClockLockState::Locked
            : ExternalClockLockState::Locking;
        return true;
    }

    // The first F8 after Start is the downbeat itself (MIDI 1.0: the receiver
    // starts on that clock), so it does not advance the position. After
    // Continue the last clock before Stop was already played, so the next one
    // advances normally.
    void onStart(uint32_t timestampMicros) {
        armTransport(timestampMicros);
        ++transportEpoch_;
        transportRunning_ = true;
        downbeatPending_ = true;
        absoluteProjectSteps_ = 0.0;
        ++startCount_;
    }

    void onContinue(uint32_t timestampMicros) {
        armTransport(timestampMicros);
        downbeatPending_ = false;
        transportRunning_ = true;
        ++continueCount_;
    }

    void onStop(uint32_t timestampMicros) {
        (void)timestampMicros;
        transportRunning_ = false;
        downbeatPending_ = false;
        ++stopCount_;
    }

    void onFailure(uint32_t timestampMicros) {
        (void)timestampMicros;
        if (state_ != ExternalClockLockState::Lost) ++lostTransitions_;
        state_ = ExternalClockLockState::Lost;
        transportRunning_ = false;
        downbeatPending_ = false;
        clearAnchors();
    }

    void update(uint32_t nowMicros) {
        if (!havePhasePulse_ && !transportRunning_) return;
        const uint32_t elapsedUs = age(nowMicros, lastObservedPulseMicros_);
        const uint32_t holdTimeoutUs = std::max<uint32_t>(
            filteredPulsePeriodUs_ * 2u, 100000u);
        if (elapsedUs > lossTimeoutUs()) {
            onFailure(nowMicros);
            return;
        }
        if (elapsedUs > holdTimeoutUs &&
            state_ == ExternalClockLockState::Locked) {
            state_ = ExternalClockLockState::Hold;
            ++holdTransitions_;
        }
    }

    ExternalClockEstimate estimate(uint32_t nowMicros) const {
        ExternalClockEstimate out{};
        out.state = state_;
        out.transportRunning = transportRunning_;
        out.validTempo = filteredPulsePeriodUs_ != 0;
        out.sourceBpmQ16 = bpmQ16();
        out.bpmQ16 = out.sourceBpmQ16;
        out.filteredPulsePeriodUs = filteredPulsePeriodUs_;
        out.transportEpoch = transportEpoch_;
        out.pulseCount = pulseCount_;
        out.absoluteProjectSteps = predictedAbsoluteProjectSteps(nowMicros);
        return out;
    }

    uint32_t filteredPulsePeriodUs() const {
        return filteredPulsePeriodUs_;
    }

    uint32_t bpmQ16() const {
        if (filteredPulsePeriodUs_ == 0) return 0;
        return static_cast<uint32_t>(
            (60000000ull << 16) /
            (static_cast<uint64_t>(filteredPulsePeriodUs_) * 24ull));
    }

    double predictedAbsoluteProjectSteps(uint32_t nowMicros) const {
        if (!transportRunning_ || downbeatPending_ || !havePhasePulse_ ||
            filteredPulsePeriodUs_ == 0 ||
            state_ == ExternalClockLockState::Lost) {
            return absoluteProjectSteps_;
        }
        const uint32_t elapsedUs = age(nowMicros, lastObservedPulseMicros_);
        const double predictedPulses =
            static_cast<double>(elapsedUs) / filteredPulsePeriodUs_;
        return absoluteProjectSteps_ +
               predictedPulses * kProjectStepsPerClockPulse;
    }

    ExternalClockLockState state() const { return state_; }
    bool transportRunning() const { return transportRunning_; }
    // True between Start and the downbeat F8 that follows it.
    bool downbeatPending() const { return downbeatPending_; }
    uint32_t transportEpoch() const { return transportEpoch_; }
    uint32_t pulseGapCount() const { return pulseGaps_; }
    uint32_t intervalOutlierCount() const { return intervalOutliers_; }
    uint32_t holdTransitionCount() const { return holdTransitions_; }
    uint32_t lostTransitionCount() const { return lostTransitions_; }
    uint32_t startCount() const { return startCount_; }
    uint32_t continueCount() const { return continueCount_; }
    uint32_t stopCount() const { return stopCount_; }

private:
    // RX can enqueue an F8 after AudioTask sampled the current block's time.
    static uint32_t age(uint32_t now, uint32_t then) {
        const uint32_t delta = now - then;
        return delta <= INT32_MAX ? delta : 0;
    }

    uint32_t lossTimeoutUs() const {
        return timeoutForPeriodUs(filteredPulsePeriodUs_);
    }

    void clearAnchors() {
        filteredPulsePeriodUs_ = 0;
        havePhasePulse_ = haveTimingPulse_ = false;
        anchorCount_ = intervalCount_ = intervalWriteIndex_ = 0;
        consecutiveValidIntervals_ = 0;
    }

    void armTransport(uint32_t now) {
        // Preserve a live pre-roll. Never measure a tempo across a stopped clock.
        if (!havePhasePulse_ || age(now, lastObservedPulseMicros_) > lossTimeoutUs()) {
            clearAnchors();
            state_ = ExternalClockLockState::Locking;
            lastObservedPulseMicros_ = now;
        }
    }

    void advancePhase(uint32_t pulses) {
        if (!transportRunning_) return;
        if (downbeatPending_ && pulses > 0) {
            downbeatPending_ = false;
            --pulses;
        }
        absoluteProjectSteps_ +=
            static_cast<double>(pulses) * kProjectStepsPerClockPulse;
    }

    void pushAnchor(uint32_t timestampMicros, uint32_t pulseOrdinal) {
        anchorMicros_[anchorWriteIndex_] = timestampMicros;
        anchorOrdinals_[anchorWriteIndex_] = pulseOrdinal;
        anchorWriteIndex_ = (anchorWriteIndex_ + 1u) % kBaselineAnchors;
        if (anchorCount_ < kBaselineAnchors) ++anchorCount_;
    }

    // Index of the anchor `back` positions before the newest one.
    std::size_t anchorIndex(std::size_t back) const {
        return (anchorWriteIndex_ + kBaselineAnchors - 1u - back) %
               kBaselineAnchors;
    }

    bool spanPeriod(std::size_t back, uint32_t& periodUs) const {
        if (back == 0 || back >= anchorCount_) return false;
        const std::size_t newest = anchorIndex(0);
        const std::size_t oldest = anchorIndex(back);
        const uint32_t pulses =
            anchorOrdinals_[newest] - anchorOrdinals_[oldest];
        const uint32_t elapsedUs =
            anchorMicros_[newest] - anchorMicros_[oldest];
        if (pulses == 0 || elapsedUs == 0) return false;
        periodUs = static_cast<uint32_t>(
            (static_cast<uint64_t>(elapsedUs) + pulses / 2u) / pulses);
        return true;
    }

    bool baselinePeriod(uint32_t& periodUs) const {
        if (anchorCount_ < kTempoChangeSpanPulses + 1u) return false;
        return spanPeriod(anchorCount_ - 1u, periodUs);
    }

    bool recentPeriod(uint32_t& periodUs) const {
        if (anchorCount_ <= kTempoChangeSpanPulses + 1u) return false;
        return spanPeriod(kTempoChangeSpanPulses, periodUs);
    }

    void keepNewestAnchors(std::size_t count) {
        if (anchorCount_ > count) anchorCount_ = count;
    }

    uint32_t medianInterval() const {
        std::array<uint32_t, kMedianWindow> sorted{};
        for (std::size_t i = 0; i < intervalCount_; ++i) {
            sorted[i] = intervals_[i];
        }
        std::sort(sorted.begin(), sorted.begin() + intervalCount_);
        return sorted[intervalCount_ / 2u];
    }

    ExternalClockLockState state_{ExternalClockLockState::Waiting};
    std::array<uint32_t, kMedianWindow> intervals_{};
    std::size_t intervalWriteIndex_{0};
    std::size_t intervalCount_{0};
    uint32_t filteredPulsePeriodUs_{0};
    uint32_t consecutiveValidIntervals_{0};
    uint32_t lastTimingPulseMicros_{0};
    uint32_t lastObservedPulseMicros_{0};
    uint32_t lastTimingPulseOrdinal_{0};
    uint32_t lastPhasePulseOrdinal_{0};
    uint32_t transportEpoch_{0};
    uint64_t pulseCount_{0};
    double absoluteProjectSteps_{0.0};
    std::array<uint32_t, kBaselineAnchors> anchorMicros_{};
    std::array<uint32_t, kBaselineAnchors> anchorOrdinals_{};
    std::size_t anchorWriteIndex_{0};
    std::size_t anchorCount_{0};
    bool haveTimingPulse_{false};
    bool havePhasePulse_{false};
    bool transportRunning_{false};
    bool downbeatPending_{false};
    uint32_t pulseGaps_{0};
    uint32_t intervalOutliers_{0};
    uint32_t holdTransitions_{0};
    uint32_t lostTransitions_{0};
    uint32_t startCount_{0};
    uint32_t continueCount_{0};
    uint32_t stopCount_{0};
};

inline constexpr const char* externalClockLockStateName(
        ExternalClockLockState state) {
    switch (state) {
        case ExternalClockLockState::Waiting: return "WAIT";
        case ExternalClockLockState::Locking: return "LOCKING";
        case ExternalClockLockState::Locked: return "LOCKED";
        case ExternalClockLockState::Hold: return "HOLD";
        case ExternalClockLockState::Lost: return "LOST";
    }
    return "WAIT";
}

}  // namespace GroovePuterMidi

#endif  // GROOVEPUTER_EXTERNAL_MIDI_CLOCK_TRACKER_H
