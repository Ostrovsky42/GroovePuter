#pragma once
#include "ui_core.h"
#include "layout_manager.h"
#include "ui_widgets.h"
#include "ui_config.h"
#include "ui_status_chrome.h"
#include "ui_shell_frame.h"

// Forward declaration if needed, but ui_core/layout_manager should cover it
#include "src/dsp/miniacid_engine.h"

namespace UI {
    
    /**
     * State for the waveform overlay (global toggle).
     */
    struct WaveformOverlayState {
        bool enabled = GROOVEPUTER_ENABLE_WAVEFORM != 0;
    };

    // Global overlay state (extern, defined in ui_common.cpp)
    extern WaveformOverlayState waveformOverlay;
    extern VisualStyle currentStyle;
    extern bool hintOverlayActive;

    inline bool isHintOverlayActive() { return hintOverlayActive; }
    void setHintOverlayActive(bool active);
    bool updateHintOverlay(bool hHeld, uint32_t nowMs);
    bool dismissHintOverlay();
    
    /**
     * Legacy page call-site retained during U1F migration. Global header pixels
     * are shell-owned, so this helper performs no drawing and no live reads.
     */
    void drawStandardHeader(IGfx& gfx, MiniAcid& mini_acid, const char* title);

    /**
     * Publishes the effective page footer into the active shell-frame model.
     * The shell owns the actual footer pixels after page composition completes.
     */
    void drawStandardFooter(IGfx& gfx, const char* left, const char* right = nullptr);

    /**
     * Binds one stack-local frame model while the active page composes. Page
     * helpers may only publish presentation data into this value; they do not
     * own shell pixels.
     */
    void beginShellFrameModel(UiShellFrameModel& model);
    void endShellFrameModel();
    void publishPanel(Panel panel);
    void publishKnobWave(UiFooterModel::WaveMark wave);
    void publishShellFooter(const char* left, const char* right = nullptr);
    // Raised strip of the header (top) or the footer, with the frame line inside.
    void drawShellBand(IGfx& gfx, int x, int y, int w, int h, bool top);
    void publishShellInfo(const char* left, const char* right = nullptr);
    // While Song plays this track from a page that is not open, the editor has
    // no playhead. Name what sounds instead of `left`. track: 0 A, 1 B, 2 drums.
    void publishTrackInfo(const MiniAcid& engine, int track, const char* left,
                          const char* right = nullptr);
    // The info line last published (tests and diagnostics; empty when none).
    const char* publishedShellInfoLeft();
    const char* publishedShellInfoRight();
    void publishShellFeelOverlay(bool visible);
    void drawShellFooter(IGfx& gfx, const UiFooterModel& footer);

    /**
     * Draws a vertical list of items with selection and focus highlighting.
     */
    void drawVerticalList(IGfx& gfx, int x, int y, int width,
                          const char* const* items, int itemCount,
                          int selectedIndex, bool hasFocus,
                          int iconIndex = -1);

    /**
     * Draws a horizontal bar reflecting track activity.
     */
    void drawChannelActivityBar(IGfx& gfx, int x, int y, int width, int height,
                                const bool* activeFlags, int channelCount);

    /**
     * Helper to draw a button grid with standard layout parameters.
     */
    void drawButtonGridHelper(IGfx& gfx, int x, int y,
                              const char* const* labels, int labelsCount,
                              int selectedIndex, bool hasFocus);

    // TAKE and JOIN draw their own trace. Other panels share the performance strip.
    void drawTakeWaveform(IGfx& gfx, MiniAcid& mini_acid, LayoutRect bounds);
    void drawWaveformOverlay(IGfx& gfx, MiniAcid& mini_acid);

    /**
     * Draws a compact mutes/activity overlay.
     */
    void drawMutesOverlay(IGfx& gfx, MiniAcid& mini_acid);

    /**
     * Draws a compact FEEL overlay (Grid + Cycle length) with optional pulse.
     */
    void drawFeelOverlay(IGfx& gfx, MiniAcid& mini_acid, bool pulse);

    /**
     * Owns the complete bottom performance strip for one frame. Clears stale
     * pixels first, then draws waveform, feel and mute activity in a stable
     * back-to-front order.
     */
    void drawPerformanceHud(IGfx& gfx, MiniAcid& mini_acid, bool feelPulse,
                            bool showFeelOverlay = true);

    /**
     * Global toast (single line).
     */
    void showToast(const char* msg, int durationMs = 1500);
    void drawToast(IGfx& gfx);

    /**
     * Mini HUD for G/T/L in header area.
     */
    void drawFeelHeaderHud(IGfx& gfx, MiniAcid& mini_acid, int x, int y);

    /**
     * Captures the bounded status projection once from authoritative runtime
     * state. The returned snapshot is independent of renderer residency and is
     * small enough to live on the stack for one frame.
     */
    UiStatusSnapshot captureUiStatusSnapshot(MiniAcid& mini_acid,
                                             UiStatusContext context);

    /**
     * Draws the one-line global context/status chrome inside the existing
     * 16-pixel header from an already captured snapshot. Rendering is pure with
     * respect to MiniAcid: no second live runtime read is performed here.
     */
    void drawStatusChrome(IGfx& gfx, const UiStatusSnapshot& status);

    /**
     * Compatibility hook retained for external callers. MiniAcidDisplay uses
     * drawStatusChrome directly once U1F gives the shell sole header ownership.
     */
    void drawLiveMixLockBadge(IGfx& gfx, const UiStatusSnapshot& status);

}
