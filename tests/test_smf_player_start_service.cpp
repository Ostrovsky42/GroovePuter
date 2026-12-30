// The real CardputerSmfPlayerService and its task, on host threads: a file has
// to start by itself after Load + Play, whenever the UI restores its routes.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "src/audio/audio_config.h"
#include "src/midi/smf_session_generation.h"
#include "src/platform/cardputer_smf_player.h"

using namespace GroovePuterMidi;

SerialMock Serial;
SDMock SD;

namespace {
std::atomic<bool> audioRunning{true};

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition); \
            std::_Exit(1); \
        } \
    } while (0)

void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

bool until(const std::function<bool()>& done, int timeoutMs = 2000) {
    for (int waited = 0; waited < timeoutMs; waited += 2) {
        if (done()) return true;
        sleepMs(2);
    }
    return done();
}

// Format 1, 96 ticks per quarter: a tempo track and one track of quarter notes.
void writeSong(const std::filesystem::path& path, uint8_t note, int notes) {
    const auto chunk = [](const char* id, const std::vector<uint8_t>& data) {
        std::vector<uint8_t> out(id, id + 4);
        for (int shift = 24; shift >= 0; shift -= 8) {
            out.push_back(static_cast<uint8_t>(data.size() >> shift));
        }
        out.insert(out.end(), data.begin(), data.end());
        return out;
    };
    std::vector<uint8_t> track;
    for (int i = 0; i < notes; ++i) {
        for (uint8_t b : {uint8_t{0}, uint8_t{0x90}, note, uint8_t{100},
                          uint8_t{96}, uint8_t{0x80}, note, uint8_t{0}}) track.push_back(b);
    }
    for (uint8_t b : {0x00, 0xFF, 0x2F, 0x00}) track.push_back(b);
    std::ofstream file(path, std::ios::binary);
    for (const auto& bytes : {chunk("MThd", {0, 1, 0, 2, 0, 96}),
                              chunk("MTrk", {0x00, 0xFF, 0x51, 0x03, 0x07, 0xA1, 0x20,
                                             0x00, 0xFF, 0x2F, 0x00}),
                              chunk("MTrk", track)}) {
        file.write(reinterpret_cast<const char*>(bytes.data()),
                   static_cast<std::streamsize>(bytes.size()));
    }
}

// What the UI task does once per frame.
bool restoreRoutes() {
    SmfTrackRouteProfileIdentity identity{};
    uint32_t generation = 0;
    if (!smfTrackRouteProfileRuntime().takeLoadRequest(identity, generation)) return false;
    smfTrackRouteProfileRuntime().completeLoad(generation, true);
    return true;
}

SmfPlayerState state(const CardputerSmfPlayerService& player) { return player.snapshot().state; }
std::string message(const CardputerSmfPlayerService& player) { return player.snapshot().message; }

struct Notes {
    int a{0};  // notes of a.mid
    int b{0};  // notes of b.mid
};

// What the MIDI dispatcher would send: like it, drop events of an old generation.
Notes drainNotes(CardputerSmfPlayerService& player) {
    ScheduledSmfMidiEvent event{};
    Notes notes{};
    while (player.eventQueue().tryPop(event)) {
        if (!scheduledSmfMidiEventGenerationIsCurrent(event, player.eventQueue().generation()) ||
            event.type != ScheduledSmfMidiEventType::NoteOn) {
            continue;
        }
        ++(event.note == 60 ? notes.a : notes.b);
    }
    return notes;
}
}  // namespace

bool snapshotCardputerUsbMidiBlockAnchor(uint32_t& block, uint32_t& micros) {
    if (!audioRunning.load()) return false;
    const auto now = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    const uint64_t blockMicros = 1000000ull * kBlockFrames / kSampleRate;
    block = static_cast<uint32_t>(now / blockMicros);
    micros = static_cast<uint32_t>(::micros());
    return true;
}

int main() {
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "groove_smf_player_start";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    writeSong(root / "a.mid", 60, 64);
    writeSong(root / "b.mid", 72, 64);
    SD.setRoot(root);

    auto& player = *new CardputerSmfPlayerService();  // its task never ends
    CHECK(player.begin());

    // Load + Play, routes late: the request waits, visibly, and then starts.
    CHECK(player.requestLoad("/a.mid") && player.play());
    CHECK(until([&] { return message(player) == kSmfStarting; }));
    CHECK(state(player) == SmfPlayerState::Stopped);
    sleepMs(60);
    CHECK(state(player) == SmfPlayerState::Stopped);
    CHECK(drainNotes(player).a == 0);
    CHECK(restoreRoutes());
    CHECK(until([&] { return state(player) == SmfPlayerState::Playing; }));
    CHECK(until([&] { return drainNotes(player).a > 0; }));

    // Play again must not pause; the toggle still does.
    CHECK(player.play());
    sleepMs(40);
    CHECK(state(player) == SmfPlayerState::Playing);
    CHECK(player.togglePlayPause());
    CHECK(until([&] { return state(player) == SmfPlayerState::Paused; }));

    // A second file replaces the first one while it plays, and only its notes sound.
    CHECK(player.play());
    CHECK(until([&] { return state(player) == SmfPlayerState::Playing; }));
    CHECK(player.requestLoad("/b.mid") && player.play());
    CHECK(until([&] {
        restoreRoutes();
        return state(player) == SmfPlayerState::Playing &&
               std::strcmp(player.snapshot().filename, "b.mid") == 0;
    }));
    int oldNotes = 0;
    CHECK(until([&] {
        const Notes notes = drainNotes(player);
        oldNotes += notes.a;
        return notes.b > 0;
    }));
    CHECK(oldNotes == 0);

    // Stop during the wait cancels the start for good.
    CHECK(player.requestLoad("/a.mid") && player.play());
    CHECK(until([&] { return message(player) == kSmfStarting; }));
    CHECK(player.stop());
    sleepMs(40);
    CHECK(restoreRoutes());
    sleepMs(60);
    CHECK(state(player) == SmfPlayerState::Stopped);

    // Routes that never arrive end in a reason, and loading again recovers.
    CHECK(player.requestLoad("/a.mid") && player.play());
    CHECK(until([&] { return message(player) == kSmfRoutesMissing; },
                static_cast<int>(SmfPendingStart::kTimeoutMs) + 2000));
    CHECK(state(player) == SmfPlayerState::Stopped);
    CHECK(player.requestLoad("/a.mid") && player.play());
    CHECK(until([&] {
        restoreRoutes();  // every UI frame, as on the device
        return state(player) == SmfPlayerState::Playing;
    }));

    // A missing file is an error, and the Play behind it does not hide that.
    CHECK(player.requestLoad("/none.mid") && player.play());
    CHECK(until([&] { return state(player) == SmfPlayerState::Error; }));
    sleepMs(40);
    CHECK(state(player) == SmfPlayerState::Error);

    std::filesystem::remove_all(root);
    std::printf("SMF player start: load+play, late routes, second file, stop, errors PASS\n");
    std::fflush(stdout);
    std::_Exit(0);  // the player task is still running, as on the device
}
