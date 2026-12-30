#pragma once

#include <string>
#include <utility>

#include "../ui_common.h"
#include "../midi_file_manager.h"
#include "src/midi/smf_player_service.h"

// Stage 1A remains the accepted player implementation. Stage 1B derives a
// thin view wrapper from it so structural inspection cannot change scheduler,
// transport, mute ownership or the validated U-table behavior.
class SmfPlayerPageBase : public IPage {
public:
    SmfPlayerPageBase(IGfx& gfx, MiniAcid& miniAcid, AudioGuard audioGuard);

    const std::string& getTitle() const override { return title_; }
    void onEnter(int context) override;
    bool handleEvent(UIEvent& event) override;
    // A file rename typed in the browser owns the digits, so Fn+digit must not jump away.
    bool capturesTextEntry() const override {
        return browserVisible_ &&
               GroovePuterUi::midiFileManager().mode() ==
                   GroovePuterUi::MidiFileManager::Mode::Rename;
    }
    void drawHeader(IGfx& gfx) override;
    void drawContent(IGfx& gfx) override;
    void drawFooter(IGfx& gfx) override;

protected:
    bool browserDialogOpen() const {
        return browserVisible_ &&
               GroovePuterUi::midiFileManager().mode() != GroovePuterUi::MidiFileManager::Mode::Browse;
    }
    bool loadMidiPath(const char* path);
    void openBrowser();
    // The project clock drives the file and is stopped: G has to come first.
    bool waitsForGroovePuterStart(const GroovePuterMidi::SmfPlayerSnapshot& state) const;
    struct TrackSummary {
        int audible{0};
        int unrouted{0};   // audible tracks whose notes never leave the device
        int partial{0};    // tracks that lose some of their source channels
        int selected{-1};  // position among the audible tracks
    };
    // Hotkeys 1..9 as tiles: on, muted, or struck through without an output.
    TrackSummary drawTrackStrip(IGfx& gfx, int x, int y, int right, bool rawRouting);
    bool togglePlayerTransport();
    void toggleGrooveTransport();
    void drawBrowser(IGfx& gfx);
    void drawNowPlaying(IGfx& gfx);
    void drawMuteMixer(IGfx& gfx);
    void drawPerformance(IGfx& gfx);
    void drawChannelInspector(IGfx& gfx);
    void drawMidiWaveOverlay(IGfx& gfx,
                             const GroovePuterMidi::SmfPlayerSnapshot& state,
                             const Rect& region,
                             IGfxColor color);

    MiniAcid& miniAcid_;
    AudioGuard audioGuard_;
    GroovePuterMidi::ISmfPlayerService* player_{nullptr};
    std::string title_{"MIDI PLAYER"};
    bool browserVisible_{true};
    bool performanceVisible_{false};
    bool channelInspectorVisible_{false};
    bool muteMixerVisible_{false};
    int channelInspectorScroll_{0};
    uint32_t lastMidiVisualEpoch_{0};
    uint32_t lastMidiVisualPulse_{0};
    uint16_t midiWavePhase_{0};
    uint8_t midiWaveEnvelope_{0};

    template <typename F>
    void withAudioGuard(F&& fn) {
        if (audioGuard_) audioGuard_(std::forward<F>(fn));
        else fn();
    }
};

class SmfPlayerPage final : public SmfPlayerPageBase {
public:
    using SmfPlayerPageBase::SmfPlayerPageBase;

    void onEnter(int context) override;
    void onExit() override;
    bool handleEvent(UIEvent& event) override;
    void drawHeader(IGfx& gfx) override;
    void drawContent(IGfx& gfx) override;
    void drawFooter(IGfx& gfx) override;

private:
    bool structuralInspectorVisible_{false};
};

// The legacy implementation translation unit includes this header first. Its
// qualified definitions are redirected to SmfPlayerPageBase. Consumers define
// GROOVEPUTER_SMF_PLAYER_WRAPPER_CONSUMER before including this header and see
// the public Stage 1B wrapper class instead.
#if !defined(GROOVEPUTER_SMF_PLAYER_WRAPPER_CONSUMER)
#define SmfPlayerPage SmfPlayerPageBase
#endif
