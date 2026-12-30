#pragma once

#include <cstdint>

#include "../ui_core.h"
#include "src/dsp/miniacid_engine.h"
#include "../layout_manager.h"
#include "../ui_widgets.h"
#include "../components/drum_sequencer_grid.h"
#include "src/state/scene_revision.h"

#ifndef USE_RETRO_THEME
#define USE_RETRO_THEME
#endif
#ifndef USE_AMBER_THEME
#define USE_AMBER_THEME
#endif
#include "../retro_ui_theme.h"
#include "../retro_widgets.h"
#include "../amber_ui_theme.h"
#include "../amber_widgets.h"

#ifdef USE_RETRO_THEME
using namespace RetroTheme;
using namespace RetroWidgets;
#endif

class SequencerHubPageBase : public IPage {
public:
    enum class Mode { OVERVIEW, DETAIL };
    enum class FocusLane { GRID, PATTERN, BANK };

    SequencerHubPageBase(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard);
    
    void draw(IGfx& gfx) override;
    bool handleEvent(UIEvent& ui_event) override;
    const std::string& getTitle() const override { return title_; }

    void setVisualStyle(VisualStyle style) override { hub_style_ = style; }
    void setHubStyle(VisualStyle style) { hub_style_ = style; }
    VisualStyle getHubStyle() const { return hub_style_; }

protected:
    MiniAcid& mini_acid_;
    AudioGuard audio_guard_;
    std::string title_ = "SEQUENCER HUB";
    
    Mode mode_ = Mode::OVERVIEW;
    FocusLane focus_ = FocusLane::GRID;
    int selectedTrack_ = 0; // Visible row: A/B/DX, then the seven drum lanes.
    int overviewScroll_ = 0;
    
    // Cursors
    int stepCursor_ = 0;
    int voiceCursor_ = 0;
    int bankCursor_ = 0;
    int patternCursor_ = 0;

    // Component
    std::unique_ptr<DrumSequencerGridComponent> drumGrid_;

    void drawOverview(IGfx& gfx);
    void drawDetail(IGfx& gfx);
    void drawRetroClassicStyle(IGfx& gfx);
    void drawAmberStyle(IGfx& gfx);
    void drawMinimalStyle(IGfx& gfx);
    void drawTEGridStyle(IGfx& gfx);
    void drawTrackRow(IGfx& gfx, int trackIdx, int y, int h, bool selected);
    void drawOverviewCursor(IGfx& gfx, int trackIdx, int stepIdx, int x, int y, int cellW, int cellH);
    
    VisualStyle hub_style_ = VisualStyle::MINIMAL;
    
    bool handleModeSwitch(UIEvent& e);
    bool handleQuickKeys(UIEvent& e);
    bool handleAppEvent(const UIEvent& e);
    bool handleVolumeInput(UIEvent& e);
    bool handleNavigation(UIEvent& e);
    bool handleGridEdit(UIEvent& e);
    // D3: while MELODY is the sound source of the selected synth, its STEPS are read-only.
    bool synthStepsReadOnly();

    // Helpers
    bool isDrumTrack(int trackIdx) { return trackIdx >= 3; }
    int getDrumVoiceIndex(int trackIdx);
    void syncOverviewScroll();
    
    template <typename F>
    void withAudioGuard(F&& fn) {
        if (audio_guard_) audio_guard_(std::forward<F>(fn));
        else fn();
        GroovePuterState::markSceneMutated();
    }
};

class SequencerHubPage final : public SequencerHubPageBase {
public:
    using SequencerHubPageBase::SequencerHubPageBase;

    void onEnter(int context) override;
    void onExit() override;
    bool showsMidi() const { return midiOverview_; }
    const char* helpAnchor() const override { return midiOverview_ ? "HUB MIDI" : nullptr; }
    bool ownsBracketKeys() const override { return midiGrabGeneration_ != 0; }
    void draw(IGfx& gfx) override;
    bool handleEvent(UIEvent& event) override;
    void tick() override;

private:
    bool midiOverview_{false};
    // The player owns the notes. A nonzero generation pins the source until
    // the preview is saved or dismissed, even if the SD read is still pending.
    uint32_t midiGrabGeneration_{0};
    char midiGrabLabel_[16]{};
    uint32_t midiGrabStartBar_{0};
    uint32_t midiGrabEndBar_{0};
    uint8_t midiGrabVoice_{0};
    int8_t midiGrabSlot_{-1};
    bool midiGrabPresented_{false};
    bool midiReturnToPlayer_{false};
    bool midiRouteEdit_{false};
    // O on the MIDI overview: which tracks occupy each SEQTRAK output.
    bool midiOutputsView_{false};
    int8_t midiRouteDraft_{-1};
    uint8_t midiSelected_{0};
    uint8_t midiScroll_{0};
    uint32_t midiGeneration_{0};

    void drawMidiOverview(IGfx& gfx);
    void drawGrab(IGfx& gfx);
    bool handleGrabEvent(UIEvent& event);
    void cancelGrab();
    void saveGrab();
    bool handleMidiOverviewEvent(UIEvent& event);
    bool toggleMidiLayer(uint8_t layerIndex);
    void syncMidiScroll(uint8_t layerCount);
    void syncMidiSessionSelection();
    void returnFromMidiOverview();
};

#if !defined(GROOVEPUTER_SEQUENCER_HUB_WRAPPER_CONSUMER)
#define SequencerHubPage SequencerHubPageBase
#endif
