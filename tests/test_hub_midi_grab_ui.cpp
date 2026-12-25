// H from MIDI PLAYER -> choose a layer in HUB MIDI -> preview -> save -> edit.
// Only the asynchronous SMF transport is simulated. Use the normal event router,
// note projection, slot publication and display for both themes.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <unistd.h>

#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_ui_screen.h"
#include "src/audio/midi_import_projection.h"
#include "src/audio/pattern_paging.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/midi/smf_player_service.h"
#include "src/midi/smf_structural_inspector.h"
#include "src/midi/smf_track_inspector.h"
#include "src/midi/smf_track_mute.h"
#include "src/midi/smf_track_output_route.h"
#include "src/platform/cardputer_material_publication_session.h"
#include "src/state/generation_shape_state.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/pages/synth_sequencer_page.h"
#include "src/ui/ui_common.h"

SerialMock Serial;
SDMock SD;

namespace {
using namespace GroovePuterMidi;
using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
constexpr uint32_t kBar = 4 * 480;
constexpr uint16_t kLead = 3;

// The first 16 bars establish the file position. The selected four-bar phrase
// contains held notes, short notes and a late onset off the sequencer grid.
struct Note { int step, length, pitch; };
constexpr Note kPhrase[] = {
    {0,3,60}, {4,1,63}, {6,2,67}, {8,3,70}, {12,2,67}, {15,1,65},
    {16,3,63}, {20,2,60}, {22,1,58}, {24,4,60}, {29,2,63},
    {32,3,60}, {36,1,63}, {38,1,67}, {40,2,70}, {43,2,72}, {46,2,70},
    {48,3,67}, {52,2,65}, {54,1,63}, {56,3,60}, {60,4,58}
};

template <typename Visit>
void visitLead(Visit visit) {
    for (const auto& note : kPhrase) {
        SmfEvent event{};
        event.channel = kLead;
        event.tick = 16 * kBar + 120 * note.step + (note.step == 4 ? 25 : 0);
        event.kind = SmfEventKind::NoteOn;
        event.data1 = note.pitch;
        event.data2 = 105;
        visit(event);
        event.kind = SmfEventKind::NoteOff;
        event.tick += note.length * 120 - 12;
        event.data2 = 0;
        visit(event);
    }
}

void loadTracks() {
    auto& tracks = smfTrackInspectorState();
    auto& structure = smfStructuralInspectorState();
    const auto generation = smfBeginSessionOpen();
    constexpr uint8_t programs[] = {0, 38, 4, 81, 89};
    constexpr uint8_t count = sizeof(programs);
    tracks.reset(count);
    smfTrackMuteState().reset(count);
    structure.reset(480, count);
    constexpr uint16_t activity[] = {0xffef, 0xdfbf, 0x3c3c, 0xcf3f, 0x71f3};
    for (unsigned i = 0; i < count; ++i) {
        SmfEvent event{};
        event.channel = i == 0 ? 9 : i;
        event.kind = SmfEventKind::ProgramChange;
        event.data1 = programs[i];
        tracks.observe(i, event);
        for (int bar = 0; bar < 32; ++bar) {
            if (i == kLead && bar >= 30) continue;
            if (i == kLead && bar >= 16 && bar < 20) {
                if (bar == 16) visitLead([&](const SmfEvent& e) { structure.observe(i, e); });
                continue;
            }
            if (!(activity[i] & (1u << (15 - ((bar + 4) % 16))))) continue;
            event.kind = SmfEventKind::NoteOn;
            event.tick = bar * kBar;
            event.data1 = 36 + i * 5;
            event.data2 = 90;
            tracks.observe(i, event);
            structure.observe(i, event);
            event.kind = SmfEventKind::NoteOff;
            event.tick += 480;
            structure.observe(i, event);
        }
    }
    tracks.freeze();
    structure.finalize();
    assert(smfCompleteSessionOpen(generation));
    assert(smfTrackMuteState().selectTrack(kLead));
    // Route the lead to SEQTRAK SYN1. The pad remains unmapped.
    assert(smfTrackOutputRouteState().setDestination(kLead, 7, generation, count));
}

struct Player : ISmfPlayerService {
    SmfPlayerSnapshot transport{};
    SmfGrabResult result{};
    SmfGrabRequest request{};
    Buffer melody{};
    int requests = 0;

    Player() {
        std::strcpy(transport.filename, "Night Shift.mid");
        transport.state = SmfPlayerState::Playing;
        transport.rawRouting = false;
        transport.bar = 19;
        transport.beat = 3;
        transport.totalBars = 32;
        transport.currentTick = 18 * kBar + 960;
        transport.endTick = 32 * kBar;
        transport.originalBpmX10 = transport.bpmX10 = 1280;
    }
    bool markLoopStart() override { return mark(true); }
    bool markLoopEnd() override { return mark(false); }
    bool mark(bool start) {
        SmfLoopRegion loop{transport.loopMode, transport.loopStartBar, transport.loopEndBar};
        if (start) markSmfLoopStart(loop, transport.bar, transport.totalBars);
        else markSmfLoopEnd(loop, transport.bar, transport.totalBars);
        transport.loopStartBar = loop.startBar;
        transport.loopEndBar = loop.endBar;
        transport.loopMode = loop.mode;
        return true;
    }
    bool requestGrab(const SmfGrabRequest& r) override {
        assert(transport.state == SmfPlayerState::Paused || transport.state == SmfPlayerState::Stopped);
        assert(result.state == SmfGrabState::Idle);
        assert(r.generation == smfSessionGeneration());
        assert(r.trackIndex == kLead && r.channelMask == (1u << kLead));
        if (transport.loopMode == SmfLoopMode::Section) {
            assert(r.startBar == 17 && r.endBar == transport.loopEndBar);
        } else {
            assert(r.startBar == 31 && r.endBar == 32);
        }
        request = r;
        ++requests;
        result.state = SmfGrabState::Working;
        return true;
    }
    void complete() {
        assert(result.state == SmfGrabState::Working);
        MidiImport::GrabWindow window{};
        window.division = 480;
        window.channelMask = request.channelMask;
        window.startTick = (request.startBar - 1) * kBar;
        window.endTick = request.endBar * kBar;
        MidiImport::MelodyGrabBuilder builder;
        assert(builder.begin(window, melody) == MidiImport::GrabStatus::Ok);
        visitLead([&](const SmfEvent& e) { builder.feed(e); });
        const auto status = builder.finish();
        if (status == MidiImport::GrabStatus::Empty) {
            result.state = SmfGrabState::Failed;
            std::snprintf(result.message, sizeof(result.message), "%s", MidiImport::grabStatusText(status));
            return;
        }
        assert(status == MidiImport::GrabStatus::Ok);
        result.notes = builder.report().notes;
        result.bars = builder.report().bars;
        result.cutAtEnd = builder.report().cutAtEnd;
        result.filledPermille = MidiImport::grabFilledPermille(window, result.bars);
        assert(result.filledPermille == (request.endBar == 19 ? 750 : 1000));
        result.startedBefore = builder.report().startedBefore;
        assert(result.notes == (request.endBar == 19 ? 17 : 22) && result.bars == 4);
        result.state = SmfGrabState::Ready;
    }
    SmfGrabResult grabResult() const override { return result; }
    const Buffer* previewGrabbedMelody() const override {
        return result.state == SmfGrabState::Ready ? &melody : nullptr;
    }
    void acknowledgeGrab() override { result = {}; }
    void cancelGrab() override { result = {}; }
    SmfPlayerSnapshot snapshot() const override { return transport; }
    SmfChannelInspectorSnapshot channelInspector() const override { return {}; }
    bool togglePlayPause() override {
        transport.state = transport.state == SmfPlayerState::Playing
                        ? SmfPlayerState::Paused : SmfPlayerState::Playing;
        return true;
    }
    bool requestLoad(const char*) override { return false; }
    bool pause() override { return false; }
    bool restart(SmfPlayerRestartOrigin) override { return false; }
    bool stop() override { return false; }
    bool panic() override { return false; }
    bool seekBars(int) override { return false; }
    bool toggleRouting() override { return false; }
    bool toggleTempoMode() override { return false; }
    bool adjustTempoBpm(int) override { return false; }
    bool resetTempo() override { return false; }
    bool cycleVelocityBoost() override { return false; }
};

int slot(MiniAcid& engine, int voice) {
    return engine.current303BankIndex(voice) * Bank<SynthPattern>::kPatterns +
           engine.display303LocalPatternIndex(voice);
}

void exercise(Screen& screen, VisualStyle style, const char* theme, const std::filesystem::path& out) {
    const std::string name = std::string("grab_") + theme;
    GroovePuterPlatform::clearMaterialPublication(name, 0);
    assert(PatternPagingService::setProjectName(name));
    SceneStorageSdl storage;
    storage.setCurrentSceneName(name);
    MiniAcid engine(SAMPLE_RATE, &storage);
    engine.init();
    engine.setBpm(128);
    engine.setSongMode(false);
    Player player;
    registerSmfPlayerService(&player);
    loadTracks();
    MusicalEventRouter router;
    PerformanceKeyboard keyboard(router);
    MiniAcidDisplay ui(screen, engine, keyboard);
    AudioGuard guard{[](void*) {}, [](void*) {}, &engine};
    ui.setAudioGuard(guard);
    ui.dismissSplash();
    UI::currentStyle = style;
    auto key = [&](char ch, KeyScanCode scan = GROOVEPUTER_NO_SCANCODE, bool repeat = false) {
        UIEvent event{};
        event.event_type = GROOVEPUTER_KEY_DOWN;
        event.key = ch;
        event.scancode = scan;
        event.repeat = repeat;
        assert(ui.handleEvent(event));
    };
    auto frame = [&](const char* tag) {
        screen.text.clear();
        screen.boxes.clear();
        screen.fills.clear();
        screen.outlines.clear();
        UI::showToast("", 0);
        ui.update();
        if (!out.empty()) screen.capture(out / (std::string(theme) + "-" + tag + ".bmp"));
    };
    auto expect = [&](const char* text) {
        if (screen.text.find(text) == std::string::npos) {
            std::fprintf(stderr, "Expected %s, got\n%s\n", text, screen.text.c_str());
            std::abort();
        }
    };
    auto expectRoll = [&]() {
        unsigned marks = 0;
        for (const auto& rect : screen.fills) {
            if (rect.y < 44 || rect.y > 84 || rect.h != 3) continue;
            assert(rect.x >= 4 && rect.x + rect.w <= 236);
            ++marks;
        }
        assert(marks == player.result.notes);
    };
    const int beforeA = slot(engine, 0);
    const int beforeB = slot(engine, 1);
    ui.goToPage(WorkflowPages::kPlayer);
    key('h');
    key(0, GROOVEPUTER_UP);
    assert(smfTrackMuteState().snapshot().selectedTrack == kLead - 1);
    key(0, GROOVEPUTER_DOWN);
    assert(smfTrackMuteState().snapshot().selectedTrack == kLead);
    const auto beforeSolo = smfTrackMuteState().snapshot().mutedMask;
    key('s');
    frame("solo");
    expect("S UNSOLO");
    const auto soloMask = smfTrackMuteState().snapshot().mutedMask;
    assert(soloMask && !(soloMask & (1u << kLead)));
    player.transport.bar = 17;
    key('a');
    assert(player.transport.loopStartBar == 17 && player.transport.loopMode == SmfLoopMode::Off);
    player.transport.bar = 20;
    key('e');
    assert(player.transport.loopEndBar == 20 && player.transport.loopMode == SmfLoopMode::Section);
    player.transport.bar = 19;
    key('s');
    assert(smfTrackMuteState().snapshot().mutedMask == beforeSolo);
    frame("playing");
    assert(ui.currentPageIndex() == WorkflowPages::kPattern);
    expect("HUB MIDI");
    expect("SYN1 V100");
    expect("04 SAW LEAD");
    expect("05 WARM PAD");
    expect("!");
    expect("SPACE PAUSE");
    key('y');
    assert(player.requests == 0 && player.transport.state == SmfPlayerState::Playing);
    key(' ');
    frame("hub");
    assert(player.transport.state == SmfPlayerState::Paused);
    expect("17-20");
    expect("Y GRAB");
    key('o');
    frame("outputs");
    expect("SYN1");
    key('y');
    assert(player.requests == 0);
    key(27, GROOVEPUTER_ESCAPE);
    frame("outputs-back");
    expect("HUB MIDI");
    player.transport.loopEndBar = 25;
    frame("too-long");
    expect("MAX 8 BARS");
    key('y');
    assert(player.requests == 0);
    // Sixteen 2/4 bars are eight Melody bars: the player says they fit.
    player.transport.loopEndBar = 32;
    player.transport.loopFitsMelody = true;
    frame("two-four");
    expect("16 BARS");
    expect("Y GRAB");
    key('y');
    assert(player.requests == 1 && player.request.startBar == 17 && player.request.endBar == 32);
    key(27, GROOVEPUTER_ESCAPE);
    player.requests = 0;
    player.transport.loopFitsMelody = false;
    player.transport.loopEndBar = 20;

    // Escape while the player is reading must let the next request through.
    key('y');
    frame("working");
    assert(player.result.state == SmfGrabState::Working);
    key(27, GROOVEPUTER_ESCAPE);
    assert(player.result.state == SmfGrabState::Idle);
    assert(ui.currentPageIndex() == WorkflowPages::kPattern);

    key('y');
    player.complete();
    // A repeated key arriving before the first preview frame must never save.
    key('y');
    assert(player.result.state == SmfGrabState::Ready);
    frame("preview-a");
    expect("GRAB");
    expect("22 NOTES");
    expect("SYNTH A");
    expect("Y SAVE");
    expectRoll();
    key('y', GROOVEPUTER_NO_SCANCODE, true);
    assert(player.result.state == SmfGrabState::Ready);
    assert(slot(engine, 0) == beforeA && slot(engine, 1) == beforeB);
    key('\t', GROOVEPUTER_TAB);
    frame("preview-b");
    expect("SYNTH B");
    expectRoll();
    assert(player.requests == 2 && player.result.state == SmfGrabState::Ready);
    assert(GroovePuterState::melodyTargetVoice() == 0);
    assert(slot(engine, 0) == beforeA && slot(engine, 1) == beforeB);
    key(27, GROOVEPUTER_ESCAPE);
    frame("cancel");
    expect("HUB MIDI");
    assert(player.result.state == SmfGrabState::Idle);
    assert(slot(engine, 0) == beforeA && slot(engine, 1) == beforeB);
    assert(!engine.hasUnsavedWorkingMelody(0) && !engine.hasUnsavedWorkingMelody(1));

    // A new SMF session invalidates the old preview even with identical tracks.
    key('y');
    player.complete();
    frame("before-reload");
    loadTracks();
    frame("reloaded");
    assert(player.result.state == SmfGrabState::Idle);
    assert(slot(engine, 0) == beforeA && slot(engine, 1) == beforeB);

    key('y');
    ui.goToPage(WorkflowPages::kPlayer);
    assert(player.result.state == SmfGrabState::Idle);
    key('h');
    frame("returned");
    expect("HUB MIDI");

    // A four-bar grab from bar 31 of 32 clips to the file. This track has
    // no notes in those final bars, so the player reports an empty window.
    const auto loop = player.transport;
    assert(GroovePuterState::requestedPhraseBars() == 4);
    player.transport.loopMode = SmfLoopMode::Off;
    player.transport.loopStartBar = player.transport.loopEndBar = 0;
    player.transport.bar = 31;
    player.transport.currentTick = 30 * kBar;
    player.transport.beat = 1;
    frame("tail");
    expect("BAR 31-32");
    expect("2 BARS");
    key('y');
    player.complete();
    assert(player.result.state == SmfGrabState::Failed);
    frame("empty");
    expect("NO NOTES IN RANGE");
    assert(player.result.state == SmfGrabState::Idle);
    assert(slot(engine, 0) == beforeA && slot(engine, 1) == beforeB);
    player.transport = loop;

    // Three source bars occupy a four-bar melody. Show the padding before
    // committing, then invalidate it if the external transport restarts.
    player.transport.state = SmfPlayerState::Stopped;
    player.transport.loopEndBar = 19;
    key('y');
    player.complete();
    frame("padded");
    expect("17-19");
    expect("> 4 BARS");
    expect("REST");
    expectRoll();
    player.transport.state = SmfPlayerState::Playing;
    key('y');
    assert(player.result.state == SmfGrabState::Idle);
    assert(slot(engine, 0) == beforeA && slot(engine, 1) == beforeB);
    player.transport = loop;

    // Keep a real unsaved edit on A and save the captured notes to B instead.
    Buffer draft{};
    draft.count = 1;
    draft.events[0].note = 76;
    draft.events[0].durationSubticks = 96 * PhraseRuntime::kSubticksPerTick;
    assert(SynthSequencerPage::replaceMelodyFor(engine, guard, 0, draft));
    assert(engine.hasUnsavedWorkingMelody(0));
    key('y');
    player.complete();
    frame("unsaved");
    expect("SYNTH A");
    expect("UNSAVED");
    key('y');
    assert(slot(engine, 0) == beforeA && player.result.state == SmfGrabState::Ready);
    assert(engine.currentPhraseBuffer(0).events[0].note == 76);
    key('\t', GROOVEPUTER_TAB);
    frame("save-b");
    expect("SYNTH B");
    const Buffer expected = player.melody;
    const int freeSlot = SynthSequencerPage::freeGrabSlot(engine);
    assert(freeSlot >= 0 && freeSlot != beforeB);
    key('y');
    frame("editor");
    assert(ui.currentPageIndex() == WorkflowPages::kSynthB);
    expect("GP S-B MEL");
    assert(player.result.state == SmfGrabState::Idle && player.requests == 7);
    assert(slot(engine, 0) == beforeA && slot(engine, 1) == freeSlot);
    assert(engine.hasUnsavedWorkingMelody(0) && engine.currentPhraseBuffer(0).events[0].note == 76);
    assert(!engine.hasUnsavedWorkingMelody(1));
    assert(engine.currentSequencedSource(1) == MiniAcid::SequencedSource::Phrase);
    Buffer saved{};
    assert(engine.loadCurrentSlotMelody(1, saved));
    assert(saved.count == expected.count && saved.lengthTicks == expected.lengthTicks);
    for (unsigned i = 0; i < saved.count; ++i) {
        const auto& a = saved.events[i];
        const auto& b = expected.events[i];
        assert(a.note == b.note && a.startTick == b.startTick);
        assert(a.velocity == b.velocity && a.durationSubticks == b.durationSubticks);
    }
    registerSmfPlayerService(nullptr);
    std::printf("%s HUB MIDI capture, cancel, retarget, save and roll PASS\n", theme);
}
} // namespace

int main() {
    using namespace std::filesystem;
    const char* capture = std::getenv("HUB_GRAB_CAPTURE_DIR");
    const path out = capture ? absolute(capture) : path{};
    if (!out.empty()) create_directories(out);
    Screen screen;
    screen.begin();
    auto tmp = (temp_directory_path() / "gp-grab-ui-XXXXXX").string();
    const auto* root = mkdtemp(tmp.data());
    assert(root);
    const auto previous = current_path();
    current_path(root);
    SD.setRoot(root);
    exercise(screen, VisualStyle::MINIMAL, "black", out);
    exercise(screen, VisualStyle::RETRO_CLASSIC, "cyber", out);
    current_path(previous);
    remove_all(root);
}
