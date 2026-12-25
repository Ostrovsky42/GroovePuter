// Renders the real pages in CLEAN and CYBER and saves raw 240x135 frames.
// Run through tests/run_theme_frames.sh. This is a viewing aid, not a gate.
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#include "platform_sdl/scene_storage_sdl.h"
#include "seqtrak_ui_screen.h"
#include "src/audio/pattern_paging.h"
#include "src/audio/song_page_manager.h"
#include "src/input/musical_event_router.h"
#include "src/input/performance_keyboard.h"
#include "src/ui/miniacid_display.h"
#include "src/ui/ui_common.h"
#include "src/ui/pages/synth_sequencer_page.h"

SerialMock Serial;
SDMock SD;

namespace {

struct Bench {
    Screen& screen;
    std::filesystem::path out;
    std::string theme;
    SceneStorageSdl storage;
    MiniAcid engine;
    MusicalEventRouter router;
    PerformanceKeyboard keyboard;
    MiniAcidDisplay ui;

    Bench(Screen& s, std::filesystem::path dir, const char* name)
        : screen(s), out(std::move(dir)), theme(name), engine(SAMPLE_RATE, prepare(storage, name)),
          keyboard(router), ui(s, engine, keyboard) {
        ui.setAudioGuard(AudioGuard{[](void*) {}, [](void*) {}, &engine});
        ui.dismissSplash();
    }
    static SceneStorage* prepare(SceneStorageSdl& storage, const char* name) {
        const std::string scene = std::string("frames_") + name;
        assert(PatternPagingService::setProjectName(scene));
        storage.setCurrentSceneName(scene);
        return &storage;
    }
    void key(char ch, KeyScanCode scan = GROOVEPUTER_NO_SCANCODE, bool alt = false,
             bool ctrl = false, bool meta = false) {
        UIEvent e{};
        e.event_type = GROOVEPUTER_KEY_DOWN;
        e.key = ch;
        e.scancode = scan;
        e.alt = alt;
        e.ctrl = ctrl;
        e.meta = meta;
        if (!ui.handleEvent(e))
            std::fprintf(stderr, "%s: key %d/%d not handled on page %d\n", theme.c_str(), ch, scan,
                         ui.currentPageIndex());
    }
    void esc() { key(27, GROOVEPUTER_ESCAPE); }
    void run(int buffers) {
        std::vector<int16_t> pcm(AUDIO_BUFFER_SAMPLES);
        for (int i = 0; i < buffers; ++i) engine.generateAudioBuffer(pcm.data(), pcm.size());
    }
    void shot(const char* name) {
        UI::showToast("", 0);
        ui.update();
        ui.update();
        screen.capture(out / (theme + "-" + name + ".bmp"));
    }
    // The synth page ignores a second Tab within 250 ms.
    void tab(bool alt = false) {
        std::this_thread::sleep_for(std::chrono::milliseconds(260));
        key('\t', GROOVEPUTER_TAB, alt);
    }
    void page(int index, const char* name) { ui.goToPage(index); shot(name); }
};

void render(Screen& screen, const std::filesystem::path& out, VisualStyle style, const char* name) {
    Bench b(screen, out, name);
    MiniAcid& e = b.engine;
    e.init();
    e.setBpm(124);
    e.setSongMode(false);
    UI::currentStyle = style;
    std::srand(7);
    // Fixed material: both voices, all lanes, accents, slides, quiet and loud hits.
    for (int v = 0; v < 2; ++v) {
        auto& p = e.sceneManager().editCurrentSynthPattern(v);
        constexpr int notes[] = {40, 43, -1, 47, -1, 40, 52, -1, 38, -1, 40, 45, -1, 47, -1, 35};
        for (int i = 0; i < 16; ++i) {
            p.steps[i].note = notes[(i + 3 * v) % 16];
            p.steps[i].accent = i % 6 == 1;
            p.steps[i].slide = i % 7 == 3;
            p.steps[i].timing = i == 6 ? 4 : 0;
        }
    }
    auto& d = e.sceneManager().editCurrentDrumPattern();
    constexpr uint16_t masks[] = {0x1111, 0x1010, 0xffff, 0x4444, 0x0820, 0x2002, 0x0888, 0x9010};
    for (int v = 0; v < 8; ++v)
        for (int i = 0; i < 16; ++i) {
            auto& s = d.voices[v].steps[i];
            s.hit = masks[v] >> i & 1;
            s.velocity = i % 4 ? 70 : 110;
            s.accent = s.hit && i % 8 == 4;
            s.timing = s.hit && i % 5 == 1 ? 3 : 0;
        }

    b.page(WorkflowPages::kPattern, "overview-stop");
    b.page(WorkflowPages::kDrums, "drums-stop");
    b.key(0, GROOVEPUTER_DOWN);
    b.key('e', GROOVEPUTER_E, true);
    b.shot("drums-step");
    b.esc();
    b.key('r', GROOVEPUTER_R, true);
    b.shot("rhythms");
    b.esc();
    b.page(WorkflowPages::kDrums, "drums-back");
    b.tab();
    b.shot("drums-sound");
    b.page(1, "synth-a-stop");
    b.key('e', GROOVEPUTER_E, true);
    b.shot("synth-step");
    b.esc();
    b.tab();
    b.shot("knobs-a");
    b.tab();
    b.shot("more-a");
    b.tab(true);
    b.shot("synth-midi");
    b.tab(true);
    b.tab();
    b.tab();
    b.page(2, "synth-b-stop");

    e.start();
    b.run(180);
    b.page(WorkflowPages::kPattern, "overview-play");
    b.page(WorkflowPages::kDrums, "drums-play");
    b.page(2, "synth-b-play");
    b.page(12, "perform-play");
    e.toggleMute303(1);
    e.toggleMuteHat();
    b.page(1, "synth-a-mute-play");
    e.toggleMute303(1);
    e.toggleMuteHat();
    e.stop();

    for (int i = 0; i < 8; ++i) {
        e.setSongPattern(i, SongTrack::SynthA, i % 4);
        e.setSongPattern(i, SongTrack::SynthB, i / 2);
        e.setSongPattern(i, SongTrack::Drums, i % 3);
    }
    e.setSongMode(true);
    b.page(WorkflowPages::kArrange, "song-stop");
    {   // PAGES with a few pages in use
        const AudioGuard free{};
        for (const int target : {1, 2, 4, 6, 10})
            if (const char* error = SongPages::copyPage(b.engine, free, 0, target))
                std::fprintf(stderr, "copy to %d: %s\n", target + 1, error);
        auto& song = b.engine.sceneManager().currentScene().songs[0];
        const Song kept = song;
        song.positions[1].patterns[0] = 16;
        song.positions[1].patterns[2] = 17;
        song.positions[3].patterns[1] = 34;
        song.positions[6].patterns[0] = 8 * 16 + 2;
        b.key('i', GROOVEPUTER_I, true);
        for (int i = 0; i < 20; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(45));
            b.ui.update();
        }
        b.shot("pages-link");
        b.key('\t');
        b.key(0, GROOVEPUTER_RIGHT);
        b.shot("pages");
        b.key('c');
        b.shot("pages-copy");
        b.key('`', GROOVEPUTER_ESCAPE);
        b.key('x');
        b.shot("pages-clear");
        b.key('`', GROOVEPUTER_ESCAPE);
        b.key('i', GROOVEPUTER_I, true);
        song = kept;
        const Song other = b.engine.sceneManager().currentScene().songs[1];
        b.engine.sceneManager().currentScene().songs[1] = Song{};
        b.engine.sceneManager().currentScene().songMarks[0] = 0;
        b.engine.sceneManager().currentScene().songMarks[1] = 4;
        b.shot("song-one");
        b.engine.sceneManager().currentScene().songs[1] = other;
        for (auto& mark : b.engine.sceneManager().currentScene().songMarks) mark = -1;
    }
    b.key(0, GROOVEPUTER_RIGHT);
    b.shot("song-b");
    e.start();
    b.run(400);
    b.shot("song-play");
    e.stop();
    b.key('f');
    b.shot("form");
    b.esc();
    b.key(0, GROOVEPUTER_DOWN);
    b.key(0, GROOVEPUTER_DOWN);
    b.key('k');
    b.run(60);
    b.shot("join");
    b.key('k');
    e.stop();
    e.setSongMode(false);

    b.page(WorkflowPages::kGenre, "genre");
    b.key('\t', GROOVEPUTER_TAB);
    b.shot("gen");
    for (int i = 0; i < 4; ++i) b.key(0, GROOVEPUTER_LEFT);
    for (int i = 0; i < 3; ++i) b.key(0, GROOVEPUTER_RIGHT);  // STEPS, MELODY A, B, TAKE
    b.key('g');
    b.shot("take");
    b.key(0, GROOVEPUTER_DOWN);
    b.key(0, GROOVEPUTER_RIGHT);
    b.key('\n');
    e.start();
    b.run(150);
    b.shot("take-play");
    e.stop();
    b.page(8, "feel");
    b.page(WorkflowPages::kPhrase, "material");
    b.page(12, "perform");
    b.key('\t', GROOVEPUTER_TAB);
    b.shot("perform-tools");
    b.page(10, "project");
    b.key('\t', GROOVEPUTER_TAB);
    b.shot("project-device");
    b.page(WorkflowPages::kPlayer, "player");
    b.ui.goToPage(1);
    b.key('m', GROOVEPUTER_M, false, false, true);
    b.shot("launcher");
    b.esc();
    b.key('h', GROOVEPUTER_H, true);
    b.shot("help");
    b.esc();
    b.key('y', GROOVEPUTER_Y, true);
    b.shot("tempo");
    b.esc();

    // Melody last: it replaces the step pattern of both voices.
    PhraseRuntime::RuntimeSynthEventBuffer melody{};
    melody.lengthTicks = 768;
    constexpr int tune[] = {60, 63, 67, 70, 72, 67, 65, 63, 58, 60};
    melody.count = 10;
    for (int i = 0; i < 10; ++i) {
        melody.events[i].startTick = i * 72;
        melody.events[i].durationSubticks = (i % 3 ? 40 : 66) * 16;
        melody.events[i].note = tune[i];
    }
    AudioGuard guard{[](void*) {}, [](void*) {}, &e};
    for (int v = 0; v < 2; ++v) {
        SynthSequencerPage::replaceMelodyFor(e, guard, v, melody);
        b.ui.goToPage(1 + v);
        b.shot(v ? "roll-b" : "roll-a");
        b.key('v');
        b.shot(v ? "list-b" : "list-a");
        b.key('v');
    }
}

}  // namespace

int main(int argc, char** argv) {
    const std::filesystem::path out = argc > 1 ? argv[1] : "frames";
    std::filesystem::create_directories(out);
    const auto work = std::filesystem::absolute(out);
    const std::string theme = argc > 2 ? argv[2] : "clean";
    const auto cwd = work / ("work-" + theme);
    std::filesystem::create_directories(cwd);
    std::filesystem::current_path(cwd);
    Screen screen;
    screen.begin();
    // One theme per process: page state such as the TAKE target is global.
    if (theme == "clean") render(screen, work, VisualStyle::MINIMAL, "clean");
    else render(screen, work, VisualStyle::RETRO_CLASSIC, "cyber");
    std::fflush(nullptr);
    _exit(0);
}
