#include "cardputer_smf_player.h"
#include "cardputer_smf_player_registry.h"

#include <atomic>
#include <cstring>
#include <new>

#include "src/midi/smf_player_service.h"
#include "src/platform/cardputer_usb_midi_service.h"
#include "src/ui/ui_common.h"

using namespace GroovePuterMidi;

namespace {
class LazyCardputerSmfPlayer final : public ISmfPlayerService {
public:
    LazyCardputerSmfPlayer() {
        registerSmfPlayerService(this);
    }

    bool requestLoad(const char* path) override {
        return ensureStarted() && player().requestLoad(path);
    }

    bool togglePlayPause() override {
        return ensureStarted() && player().togglePlayPause();
    }

    bool play() override {
        return ensureStarted() && player().play();
    }

    bool pause() override {
        return ensureStarted() && player().pause();
    }

    bool restart(SmfPlayerRestartOrigin origin) override {
        return ensureStarted() && player().restart(origin);
    }

    bool stop() override {
        return ensureStarted() && player().stop();
    }

    bool panic() override {
        return ensureStarted() && player().panic();
    }

    bool seekBars(int deltaBars) override {
        return ensureStarted() && player().seekBars(deltaBars);
    }

    bool toggleRouting() override {
        return ensureStarted() && player().toggleRouting();
    }

    bool toggleTempoMode() override {
        return ensureStarted() && player().toggleTempoMode();
    }

    bool adjustTempoBpm(int deltaBpm) override {
        return ensureStarted() && player().adjustTempoBpm(deltaBpm);
    }

    bool resetTempo() override {
        return ensureStarted() && player().resetTempo();
    }

    bool cycleVelocityBoost() override {
        return ensureStarted() && player().cycleVelocityBoost();
    }

    bool cycleLoopMode() override {
        return ensureStarted() && player().cycleLoopMode();
    }

    bool markLoopStart() override {
        return ensureStarted() && player().markLoopStart();
    }

    bool markLoopEnd() override {
        return ensureStarted() && player().markLoopEnd();
    }

    bool requestGrab(const SmfGrabRequest& request) override {
        return ensureStarted() && player().requestGrab(request);
    }

    SmfGrabResult grabResult() const override {
        CardputerSmfPlayerService* p = started();
        return p ? p->grabResult() : SmfGrabResult{};
    }

    const PhraseRuntime::RuntimeSynthEventBuffer* previewGrabbedMelody() const override {
        CardputerSmfPlayerService* p = started();
        return p ? p->previewGrabbedMelody() : nullptr;
    }

    bool takeGrabbedMelody(PhraseRuntime::RuntimeSynthEventBuffer& out) override {
        CardputerSmfPlayerService* p = started();
        return p && p->takeGrabbedMelody(out);
    }

    void acknowledgeGrab() override {
        if (CardputerSmfPlayerService* p = started()) p->acknowledgeGrab();
    }

    void cancelGrab() override {
        if (CardputerSmfPlayerService* p = started()) p->cancelGrab();
    }

    // Every ISmfPlayerService method must be forwarded here: an unforwarded
    // one silently falls back to the interface default (false / empty), which
    // read as "MIDI PLAYER BUSY", "SAVE BUSY" and a file manager that could
    // rename the file the player is reading.
    bool persistTrackOutputRoutes(uint32_t generation) override {
        CardputerSmfPlayerService* p = started();
        return p && p->persistTrackOutputRoutes(generation);
    }

    bool currentFilePath(char* output, std::size_t outputSize) const override {
        CardputerSmfPlayerService* p = started();
        if (!p) {
            if (output && outputSize > 0) output[0] = '\0';
            return false;
        }
        return p->currentFilePath(output, outputSize);
    }

    // Before the first command there is no player object. Its idle snapshot is
    // reproduced here, so the MIDI PLAYER and HUB screens read the same text.
    SmfPlayerSnapshot snapshot() const override {
        CardputerSmfPlayerService* p = started();
        return p ? p->snapshot() : idleSnapshot();
    }

    const char* lastStartFailure() const override {
        return started() ? nullptr : startFailure_.load(std::memory_order_acquire);
    }

    SmfChannelInspectorSnapshot channelInspector() const override {
        CardputerSmfPlayerService* p = started();
        return p ? p->channelInspector() : SmfChannelInspectorSnapshot{};
    }

    bool begin() {
        return ensureStarted();
    }

private:
    // The player object (about 11.5 KB) is allocated by the first command and
    // never freed: the USB transport and the pages read it from other tasks
    // through snapshot(), so a free would leave them a dangling pointer. The
    // pointer is published only after begin() succeeded (release/acquire).
    CardputerSmfPlayerService* started() const {
        return player_.load(std::memory_order_acquire);
    }

    CardputerSmfPlayerService& player() {
        return *player_.load(std::memory_order_acquire);
    }

    // Reason of the last failed start, as a string literal so other tasks can
    // read it without a lock. Cleared by a successful start.
    static constexpr const char* kMemoryFailure = "SMF memory unavailable";
    static constexpr const char* kQueueFailure = "SMF queue unavailable";
    static constexpr const char* kTaskFailure = "SMF task unavailable";

    // Before a successful start there is no player object: report the idle
    // state, or the Error state of the last failed start so the page can say why.
    SmfPlayerSnapshot idleSnapshot() const {
        SmfPlayerSnapshot idle{};
        idle.rawRouting = false;
        if (const char* failure = startFailure_.load(std::memory_order_acquire)) {
            idle.state = SmfPlayerState::Error;
            std::strncpy(idle.message, failure, sizeof(idle.message) - 1);
        } else {
            std::strncpy(idle.message, "Select a MIDI file", sizeof(idle.message) - 1);
        }
        return idle;
    }

    // Must only be called from the UI task (command paths). A second caller
    // on another task could race the allocation; snapshot() and the other
    // readers never call this.
    bool ensureStarted() {
        if (started()) return true;
        CardputerSmfPlayerService* created = new (std::nothrow) CardputerSmfPlayerService();
        if (!created) {
            startFailure_.store(kMemoryFailure, std::memory_order_release);
            UI::showToast(kMemoryFailure, 1500);
            return false;
        }
        if (!created->begin()) {
            // Keep the reason the service published before it is deleted.
            const SmfPlayerSnapshot failed = created->snapshot();
            const char* reason =
                std::strcmp(failed.message, kMemoryFailure) == 0 ? kMemoryFailure
                : std::strcmp(failed.message, kQueueFailure) == 0 ? kQueueFailure
                                                                  : kTaskFailure;
            delete created;  // never published: no other task can hold it
            startFailure_.store(reason, std::memory_order_release);
            UI::showToast(reason, 1500);
            return false;
        }
        registerCardputerSmfMidiQueue(&created->eventQueue());
        startFailure_.store(nullptr, std::memory_order_release);
        player_.store(created, std::memory_order_release);
        return true;
    }

    std::atomic<CardputerSmfPlayerService*> player_{nullptr};
    std::atomic<const char*> startFailure_{nullptr};
};

LazyCardputerSmfPlayer g_smfPlayer;
}  // namespace

bool beginCardputerSmfPlayerService() {
    return g_smfPlayer.begin();
}
