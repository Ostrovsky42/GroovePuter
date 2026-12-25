#!/usr/bin/env python3
from pathlib import Path

ROOT = Path.cwd()


def require(condition: bool, message: str) -> None:
    if not condition:
        raise AssertionError(message)


def main() -> None:
    page = (ROOT / "src/ui/pages/sequencer_hub_page_midi.cpp").read_text(
        encoding="utf-8"
    )
    header = (ROOT / "src/ui/pages/sequencer_hub_page.h").read_text(
        encoding="utf-8"
    )
    structural = (ROOT / "src/midi/smf_structural_inspector.h").read_text(
        encoding="utf-8"
    )
    mute_state = (ROOT / "src/midi/smf_track_mute.h").read_text(
        encoding="utf-8"
    )
    route_state = (ROOT / "src/midi/smf_track_output_route.h").read_text(
        encoding="utf-8"
    )
    scheduled_event = (ROOT / "src/midi/scheduled_smf_midi_event.h").read_text(
        encoding="utf-8"
    )
    scheduled_queue = (
        ROOT / "src/midi/scheduled_smf_midi_event_queue.h"
    ).read_text(encoding="utf-8")
    routing = (ROOT / "src/midi/smf_routing.h").read_text(encoding="utf-8")
    player_header = (ROOT / "src/platform/cardputer_smf_player.h").read_text(
        encoding="utf-8"
    )
    display = (ROOT / "src/ui/miniacid_display.h").read_text(
        encoding="utf-8"
    )
    cardputer_display = (ROOT / "cardputer_display.cpp").read_text(
        encoding="utf-8"
    )
    makefile = (ROOT / "platform_sdl/Makefile").read_text(encoding="utf-8")

    require(
        "class SequencerHubPage final : public SequencerHubPageBase" in header,
        "HUB MIDI must remain a thin projection over the existing Hub page",
    )
    require(
        "bool midiOverview_{false};" in header
        and "bool midiReturnToPlayer_{false};" in header
        and "bool midiRouteEdit_{false};" in header
        and "int8_t midiRouteDraft_{-1};" in header
        and "uint8_t midiSelected_{0};" in header
        and "uint8_t midiScroll_{0};" in header
        and "uint32_t midiGeneration_{0};" in header,
        "HUB MIDI state must remain page-local and bounded",
    )
    for forbidden in (
        "std::vector",
        "std::array",
        "SmfPlayerSnapshot player_",
        "static Smf",
    ):
        require(
            forbidden not in header,
            f"HUB MIDI header must not retain runtime snapshot/cache state: {forbidden}",
        )

    require(
        "GROOVEPUTER_SEQUENCER_HUB_WRAPPER_CONSUMER" in display,
        "MiniAcidDisplay must instantiate the public HUB MIDI wrapper",
    )
    require(
        makefile.count("../src/ui/pages/sequencer_hub_page.cpp") == 1
        and makefile.count("../src/ui/pages/sequencer_hub_page_midi.cpp") == 1,
        "SDL must compile both the existing Hub implementation and MIDI projection once",
    )

    for snapshot_call in (
        "smfStructuralInspectorState().snapshot()",
        "smfTrackInspectorState().snapshot()",
        "smfTrackMuteState().snapshot()",
        "smfTrackOutputRouteState().snapshot(",
        "service->snapshot()",
    ):
        require(
            snapshot_call in page,
            f"HUB MIDI must project existing snapshots: {snapshot_call}",
        )

    require(
        "smfSessionGeneration()" in page
        and "smfSnapshotGenerationsMatch(" in page
        and "routes.generation == generation" in page
        and "SYNCING" in page,
        "HUB MIDI must reject stale snapshots and expose an explicit SYNCING state",
    )
    require(
        "state.toggleTrack(track, projection.generation)" in page,
        "HUB MIDI mute must use the generation-aware physical-track mute path",
    )
    require(
        "smfTrackMuteState().clear(projection.generation)" in page,
        "HUB MIDI All On must use the generation-aware existing mute state",
    )
    require(
        "smfTrackMuteState().selectTrack(" in page
        and "projection.generation" in page,
        "HUB MIDI row selection must follow the existing generation-aware physical track",
    )

    shortcut_pos = page.index("const bool hubShortcut")
    back_pos = page.index(
        "if (event.scancode == GROOVEPUTER_ESCAPE || UIInput::isBack(event))",
        shortcut_pos,
    )
    modifier_pos = page.index("if (event.meta", back_pos)
    require(
        shortcut_pos < back_pos < modifier_pos
        and "event.key == 'h'" in page[shortcut_pos:back_pos]
        and "returnFromMidiOverview();" in page[shortcut_pos:modifier_pos]
        and "ROUTE CANCELLED" not in page[back_pos:modifier_pos]
        and "GROOVEPUTER_ESCAPE" in page[back_pos:modifier_pos],
        "H and physical Escape must exit directly; live routing has no cancelable draft",
    )

    require(
        "constexpr uint8_t kVisibleMidiRows = 5u;" in page
        and "drawArrangementRow(" in page
        and "kWindowBars = 16" in page
        and "layerHasNotesInBar(index, static_cast<uint16_t>(bar - 1u))" in page
        and "drawBarRuler(" in page,
        "HUB MIDI must render five rows, each with a per-bar strip and a ruler",
    )
    require(
        "kSmfStructuralFormSegments = 16" in structural
        and "kSmfStructuralBarLimit = 256" in structural
        and "barActivity[(kSmfStructuralBarLimit + 1u) / 2u]" in structural
        and "buildNormalizedForm(" in structural
        and "bar) * kSmfStructuralFormSegments" in structural
        and "layer.noteCount" in structural,
        "load-time structural analysis must publish a bounded normalized sixteen-segment form",
    )
    require(
        "UI::publishPanel(UI::Panel::MidiHub)" in page
        and "UI::publishPanel(UI::Panel::MidiGrab)" in page
        and "Layout::FOOTER.y - Layout::CONTENT.y" in page
        and "windowFirstBar(range.first, player.totalBars)" in page
        and "player.bar - first < kWindowBars" in page
        and "bar > kSmfStructuralBarLimit" in page,
        "MIDI selection must share the shell and show the file position within bounded analysis",
    )
    require(
        page.count("const GrabRange range = grabRange(player)") == 2
        and "request.startBar = range.first" in page
        and "request.endBar = range.last" in page
        and "request.generation = projection.generation" in page
        and "midiGrabGeneration_ != smfSessionGeneration()" in page,
        "the bracket and GRAB must use the same range and protect against file changes",
    )
    require(
        "drawGrabRoll(gfx, *melody" in page
        and "note.startTick" in page and "note.durationSubticks" in page
        and "service->previewGrabbedMelody()" in page
        and "new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer" not in page
        and "takeGrabbedMelody(" not in page,
        "GRAB must render the player-owned melody directly, without a second buffer",
    )
    require(
        "midiGrabPresented_" in page
        and "event.repeat" in page
        and "kGrabConfirmMs" not in page
        and "service->cancelGrab()" in page
        and "grabIntoFreeSlot(" not in page.split("void SequencerHubPage::saveGrab()")[0]
        and "PlayerHubNavigation::kOpenGrabbedMelodyContext" in page,
        "a fresh confirmation after preview must be the only path to saving in the editor",
    )
    require(
        "dirty_tiles_.scan(frame_.data(), w_" in cardputer_display
        and "pushRegion_(region)" in cardputer_display,
        "Cardputer output must continue through the existing dirty-region display foundation",
    )

    require(
        "G%s SW%u" not in page
        and "N%u.%u A%u%%" not in page
        and "P Player U Mixer I Chans" not in page
        and "event.key == 'u'" not in page
        and "event.key == 'i'" not in page,
        "HUB MIDI must not expose raw inspector metrics or duplicate U/I panel navigation",
    )
    require(
        "formatTrackChannel(" in page
        and "formatRouteDestination(" in page
        and "formatEffectiveSmfRoute(route, destination" in page
        and "smfTrackLevelState().levelFor(track)" in page
        and "S SOLO" in page and "S UNSOLO" in page
        and "A/E LOOP" in page and "Y GRAB" in page,
        "the selected layer must show its output, level and the solo, loop and grab actions",
    )

    solo_start = page.index("if (event.key == 's' || event.key == 'S')")
    solo_end = page.index("int routeMove = 0;", solo_start)
    solo_block = page[solo_start:solo_end]
    require(
        "replaceMutedMask(" in solo_block
        and "allSmfTracksMask(" in solo_block
        and "MIDI SOLO TRK %02u" in solo_block
        and "MIDI SOLO OFF" in solo_block,
        "S must solo the selected physical track and restore the previous mute mask",
    )
    require(
        "togglePlayPause" not in solo_block
        and "toggleHubMidiTransport" not in solo_block
        and "->pause(" not in solo_block
        and "->stop(" not in solo_block,
        "Solo must never stop, pause, or otherwise own the MIDI transport",
    )
    require(
        "bool replaceMutedMask(uint64_t desiredMask, uint32_t generation)" in mute_state
        and "SmfSessionMutationGuard guard(generation)" in mute_state
        and "const uint64_t newlyMuted = desiredMask & ~previousMask;" in mute_state
        and "pendingReleaseLow_.fetch_and(desiredLow" in mute_state
        and "pendingReleaseLow_.fetch_or(newlyMutedLow" in mute_state,
        "Solo mask replacement must stay generation-safe and preserve NoteOff cleanup",
    )
    require(
        "restoreHubMidiSoloBeforeManualMute(projection.generation)" in page
        and "clearHubMidiSoloTracking();" in page,
        "legacy mute/All On actions must leave Solo state deterministically",
    )

    route_start = page.index("int routeMove = 0;", solo_end)
    c_alias_pos = page.index("if (event.key == 'c' || event.key == 'C')", route_start)
    route_block = page[route_start:c_alias_pos]
    require(
        "GROOVEPUTER_LEFT" in route_block
        and "GROOVEPUTER_RIGHT" in route_block
        and "projection.routes.destinationFor(selectedTrack), routeMove" in route_block
        and "smfTrackOutputRouteState().setDestination(" in route_block
        and "persistTrackOutputRoutes(projection.generation)" in route_block
        and "projection.generation" in route_block
        and "projection.mute.trackCount" in route_block,
        "Left/Right must apply and persist one generation-aware physical-track route immediately",
    )
    require(
        "routeCanBeEdited(" not in page
        and "PAUSE MIDI FIRST" not in page
        and "midiRouteEdit_ = true;" not in page
        and "SEQTRAK ROUTING REQUIRED" in route_block,
        "live route changes must not depend on pause or an Enter-to-commit edit mode",
    )
    require(
        "cycleRouteDestination(" in page
        and "choice = static_cast<int>(current) + 1;" in page
        and "return static_cast<int8_t>(choice - 1);" in page,
        "route cycling must retain AUTO/CH1..CH10 ordering so Right hits drums and Left hits DX first",
    )
    require(
        "event.key == 'c' || event.key == 'C'" in page
        and "ROUTE: USE LEFT / RIGHT" in page,
        "legacy C must only explain direct arrow routing",
    )

    enter_pos = page.index("if (event.key == '\\n' || event.key == '\\r')")
    enter_block = page[enter_pos : page.index("return true;", enter_pos) + len("return true;")]
    require(
        "toggleMidiLayer(midiSelected_)" in enter_block
        and "setDestination(" not in enter_block
        and "persistTrackOutputRoutes(" not in enter_block,
        "Enter must remain the selected-layer mute toggle and must not commit routing",
    )

    require(
        "kSmfTrackOutputRouteCapacity = 32u" in route_state
        and "kSmfSeqtrakOutputChannelCount = 10u" in route_state
        and "kSmfTrackOutputRouteRevisionCleanup = 0x0Fu" in route_state
        and "packedRoutes_[kPackedRouteWords]" in route_state
        and "std::atomic<uint32_t> pendingReleaseMask_" in route_state
        and "std::atomic<uint32_t> producerRouteStamp_" in route_state
        and "destinationForProducer(" in route_state
        and "takePendingReleaseTrack(" in route_state
        and "SmfSessionMutationGuard guard(generation)" in route_state,
        "live route state must stay bounded, atomic, generation-aware and cleanup-capable",
    )
    for forbidden in ("std::vector", "new ", "malloc", "free("):
        require(
            forbidden not in route_state,
            f"route state must not allocate dynamically: {forbidden}",
        )

    require(
        "kScheduledSmfQueueGenerationMask = 0x0FFFFFFFu" in scheduled_event
        and "scheduledSmfMidiEventRouteRevisionTag(" in scheduled_event
        and "kSmfTrackOutputRouteRevisionCleanup" in scheduled_event
        and "scheduledSmfMidiEventRouteRevisionIsCurrent(" in scheduled_event
        and "sizeof(ScheduledSmfMidiEvent) == 16" in scheduled_event,
        "route revisions must remain packed into the existing 16-byte realtime event",
    )
    require(
        "smfTrackOutputRouteState()" in scheduled_queue
        and ".takePendingReleaseTrack(requestedTrack)" in scheduled_queue
        and ".consumeProducerRevisionTag(event.trackIndex)" in scheduled_queue
        and "kSmfTrackOutputRouteRevisionCleanup" in scheduled_queue,
        "SMF queue must perform scoped route cleanup and tag producer events",
    )

    require(
        "routeSmfNoteToSeqtrakDestination(" in routing
        and "routeSmfTrackNote(" in routing
        and "channel <= 6u" in routing
        and "mode == SmfRoutingMode::Seqtrak && destinationOverride >= 0" in routing,
        "explicit CH1-7 routes must use fixed note 60 while CH8-10 preserve pitch",
    )
    require(
        "SmfRoutedNote routeSmfNote(" in player_header
        and "pendingEvent_.trackIndex" in player_header
        and "fileIndex_.trackCount" in player_header
        and "smfTrackOutputRouteState().destinationForProducer(" in player_header
        and "GroovePuterMidi::routeSmfTrackNote(" in player_header,
        "Cardputer player must atomically capture route destination/revision at scheduling",
    )

    require(
        "if (UIInput::isUp(event)) move = -1;" in page
        and "else if (UIInput::isDown(event)) move = 1;" in page
        and "move = -kVisibleMidiRows" not in page
        and "move = kVisibleMidiRows" not in page,
        "Up/Down must own layer selection after Left/Right is reassigned to routing",
    )
    require(
        "bool toggleHubMidiTransport(MiniAcid& miniAcid)" in page
        and "service->togglePlayPause()" in page
        and "transportClockRuntime().snapshot()" in page
        and "G START FIRST / THEN SPACE" in page
        and "return toggleHubMidiTransport(mini_acid_);" in page
        and "MIDI TRANSPORT: PLAYER" not in page,
        "Space in HUB MIDI must use the existing player service transport contract",
    )
    require(
        "void SequencerHubPage::onEnter(int context)" in page
        and "PlayerHubNavigation::kOpenMidiFromPlayerContext" in page
        and "requestPageTransition(PlayerHubNavigation::kPlayerPage)" in page,
        "HUB MIDI must support the bounded Player round-trip without taking scheduler ownership",
    )

    for forbidden in (
        "SD.",
        "SmfFileIndexer",
        "SmfScheduler",
        "loadFile(",
        "loadSelected(",
        "seek(",
        "restart(",
        "->play(",
        "->pause(",
        "->stop(",
        "tud_midi",
        "TinyUSB",
        "USBMIDI",
    ):
        require(
            forbidden not in page,
            f"HUB MIDI must not acquire file, scheduler or USB ownership: {forbidden}",
        )

    require(
        "mode_" not in page and "handleGridEdit" not in page,
        "MIDI projection replaces the Hub overview; the Hub has no second editor",
    )
    require(
        "SequencerHubPageBase::draw(gfx)" in page
        and "SequencerHubPageBase::handleEvent(event)" in page,
        "Internal Hub behavior must remain delegated to the existing implementation",
    )

    print("HUB MIDI live-route navigation/source regressions: OK")


if __name__ == "__main__":
    main()
