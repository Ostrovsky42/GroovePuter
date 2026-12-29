#include <cassert>

#include "src/midi/smf_player_service.h"
#include "src/midi/project_transport_timeline.h"
#include "src/midi/transport_clock_source.h"

using namespace GroovePuterMidi;

int main() {
    // NEXT BAR is armed against the first master's playing epoch. The player
    // may first notice Stop, or find the next master already playing.
    ProjectTransportTimeline timeline;
    timeline.publishBlock(1, 512, 14.0f, 120.0f, 22050.0f, true);
    const auto usb = timeline.snapshot();
    timeline.publishBlock(2, 512, 14.0f, 120.0f, 22050.0f, false);
    const auto stopped = timeline.snapshot();
    timeline.publishBlock(3, 512, 0.0f, 90.0f, 22050.0f, true);
    const auto din = timeline.snapshot();
    assert(usb.transportEpoch != din.transportEpoch);
    ProjectTransportBlockSnapshot missed{};
    missed.readMissed = true;
    using Change = SmfExternalPlanChange;
    for (const auto source : {TransportClockSource::UsbExternal, TransportClockSource::DinExternal}) {
        for (const auto& next : {stopped, din}) {
            assert(smfExternalPlanChange(SmfPlayerState::Armed, true, source,
                                         next, usb.transportEpoch) == Change::Replan);
            assert(smfExternalPlanChange(SmfPlayerState::Playing, true, source,
                                         next, usb.transportEpoch) == Change::Relaunch);
            assert(smfExternalPlanChange(SmfPlayerState::Armed, false, source,
                                         next, usb.transportEpoch) == Change::None);
        }
        assert(smfExternalPlanChange(SmfPlayerState::Armed, true, source,
                                     din, din.transportEpoch) == Change::None);
        assert(smfExternalPlanChange(SmfPlayerState::Armed, true, source,
                                     missed, usb.transportEpoch) == Change::None);
        assert(smfExternalPlanChange(SmfPlayerState::Paused, true, source,
                                     stopped, usb.transportEpoch) == Change::None);
    }
    assert(smfExternalPlanChange(SmfPlayerState::Armed, true,
        TransportClockSource::GroovePuterInternal, stopped, usb.transportEpoch) == Change::None);

    assert(smfExternalRelaunchMode(false, true) ==
           SmfExternalRelaunchMode::Normal);
    assert(smfExternalRelaunchMode(false, false) ==
           SmfExternalRelaunchMode::Normal);

    // Initial FA / F8 uses the project tempo. The next F8 yields the real
    // tempo during the three-block prefill. Only the step estimate moves.
    const uint32_t launchBlock = 6;
    for (float bpm : {90.f, 91.f, 89.f}) {
        timeline.publishBlock(4, 512, 0.25f, bpm, 22050.f, true);
        const auto live = timeline.snapshot();
        const auto step = smfExternalLaunchStep(live, launchBlock, 0);
        ProjectScheduledPosition scheduled{};
        assert(scheduleProjectStepAtBpm(live.absoluteSteps(), live.blockSequence, 0, step,
            live.bpm(), live.sampleRate, live.blockFrames, scheduled));
        assert(scheduled.blockSequence == launchBlock && scheduled.frameOffset == 0);
    }
    timeline.publishBlock(6, 512, 0.53f, 92.f, 22050.f, true);
    const auto due = timeline.snapshot();
    assert(smfExternalLaunchStep(due, launchBlock, 0) == due.absoluteSteps());

    const auto seqtrakStart = smfExternalRelaunchMode(true, true);
    assert(seqtrakStart == SmfExternalRelaunchMode::Restart);
    assert(smfExternalRelaunchUsesBoundedPrefill(seqtrakStart));

    const auto midiContinue = smfExternalRelaunchMode(true, false);
    assert(midiContinue == SmfExternalRelaunchMode::Continue);
    assert(smfExternalRelaunchUsesBoundedPrefill(midiContinue));

    assert(!smfExternalRelaunchUsesBoundedPrefill(
        SmfExternalRelaunchMode::Normal));
    return 0;
}
