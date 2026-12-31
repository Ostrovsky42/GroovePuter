#include "ui_common.h"
#include "ui_utils.h"
#include "ui_widgets.h"
#include "ui_theme.h"
#include "arrangement_style.h"
#include "imu_probe.h"
#ifdef GROOVEPUTER_TILT
#include "src/input/tilt_axis.h"
#endif
#include "src/dsp/miniacid_engine.h"
#include "project_mute_keys.h"
#include "editor_pattern_routes.h"
#include "src/midi/smf_player_service.h"
#include "src/midi/transport_clock_runtime.h"
#include "src/pattern/pattern_address.h"
#include "retro_ui_theme.h"
#include "amber_ui_theme.h"
#include <cstdio>
#include <cstring>
#ifndef ARDUINO
#include "../../platform_sdl/arduino_compat.h"
#endif

namespace UI {

    // Global overlay state
    WaveformOverlayState waveformOverlay;
    // CLEAN is the default theme.
    VisualStyle currentStyle = VisualStyle::MINIMAL;
    bool hintOverlayActive = false;

    namespace {
        bool g_hintOverlayHeld = false;
        uint32_t g_hPressStartMs = 0;
        bool g_hintOverlayTimedActive = false;
        uint32_t g_hintOverlayTimedUntilMs = 0;

        char gToastMsg[64] = {0};
        unsigned long gToastEndMs = 0;

        char gHudLabel[16] = {0};
        char gInfoLeft[64] = {0};
        char gInfoRight[32] = {0};
        bool gInfoValid = false;

        UiStatusSnapshot gStatusSnapshot{};
        char gStatusLine[48] = {0};
        Panel gStatusLinePanel{};
        UiShellFrameModel* gShellFrameModel = nullptr;
        Panel gPanel = Panel::Default;

        uint16_t statusCount(uint32_t value) {
            if (value == 0) return 1;
            if (value > 65535u) return 65535u;
            return static_cast<uint16_t>(value);
        }

        uint16_t statusOneBasedIndex(int value) {
            if (value < 0) return 1;
            const uint32_t oneBased = static_cast<uint32_t>(value) + 1u;
            return statusCount(oneBased);
        }

        bool smfStateOwnsStatus(GroovePuterMidi::SmfPlayerState state) {
            using GroovePuterMidi::SmfPlayerState;
            return state == SmfPlayerState::Loading ||
                   state == SmfPlayerState::Armed ||
                   state == SmfPlayerState::Playing ||
                   state == SmfPlayerState::Paused;
        }

        UiStatusState uiStateForSmf(GroovePuterMidi::SmfPlayerState state) {
            using GroovePuterMidi::SmfPlayerState;
            switch (state) {
                case SmfPlayerState::Loading: return UiStatusState::Loading;
                case SmfPlayerState::Armed: return UiStatusState::Armed;
                case SmfPlayerState::Playing: return UiStatusState::Play;
                case SmfPlayerState::Paused: return UiStatusState::Pause;
                case SmfPlayerState::Error: return UiStatusState::Error;
                case SmfPlayerState::Unloaded:
                case SmfPlayerState::Stopped:
                    return UiStatusState::Stop;
            }
            return UiStatusState::Stop;
        }

        UiSequencedSource uiSequencedSourceForEngine(
            MiniAcid::SequencedSource source) {
            return source == MiniAcid::SequencedSource::Phrase
                ? UiSequencedSource::Phrase
                : UiSequencedSource::Pattern;
        }

        UiSequencedSource sequencedSourceForContext(
            MiniAcid& miniAcid,
            UiStatusContext context) {
            switch (context) {
                case UiStatusContext::SynthA:
                    return uiSequencedSourceForEngine(
                        miniAcid.currentSequencedSource(0));
                case UiStatusContext::SynthB:
                    return uiSequencedSourceForEngine(
                        miniAcid.currentSequencedSource(1));
                case UiStatusContext::Dx:
                    return miniAcid.sceneManager().currentScene().dxMelodyActive()
                        ? UiSequencedSource::Phrase : UiSequencedSource::Pattern;
                case UiStatusContext::Drums:
                    return UiSequencedSource::Pattern;
                default:
                    return UiSequencedSource::NotApplicable;
            }
        }

        void populatePatternAddress(UiStatusSnapshot& status,
                                    MiniAcid& miniAcid) {
            if (status.routing.sequencedSource() !=
                UiSequencedSource::Pattern) {
                return;
            }

            int bank = -1;
            int slot = -1;
            switch (status.context) {
                case UiStatusContext::SynthA:
                    bank = miniAcid.current303BankIndex(0);
                    slot = miniAcid.display303LocalPatternIndex(0);
                    break;
                case UiStatusContext::SynthB:
                    bank = miniAcid.current303BankIndex(1);
                    slot = miniAcid.display303LocalPatternIndex(1);
                    break;
                case UiStatusContext::Dx: {
                    const auto selected = miniAcid.sceneManager().currentScene().dx.selected;
                    status.patternBank = selected / 8;
                    status.patternSlot = selected % 8;
                    return;
                }
                case UiStatusContext::Drums:
                    bank = miniAcid.currentDrumBankIndex();
                    slot = miniAcid.displayDrumLocalPatternIndex();
                    break;
                default:
                    return;
            }

            const PatternAddress address = patternAddressFromParts(
                miniAcid.currentPageIndex(), bank, slot);
            if (!address.valid()) return;
            status.patternPage = static_cast<uint8_t>(address.page);
            status.patternBank = static_cast<uint8_t>(address.bank);
            status.patternSlot = static_cast<uint8_t>(address.slot);
        }

        UiStatusSnapshot buildUiStatusSnapshot(MiniAcid& miniAcid,
                                               UiStatusContext context) {
            UiStatusSnapshot status{};
            status.context = context;
            status.bpm = normalizeUiStatusBpm(static_cast<int>(miniAcid.bpm()));
            status.liveMixLocked = miniAcid.liveMixModeEnabled();

            const UiSequencedSource sequencedSource =
                sequencedSourceForContext(miniAcid, context);
            const UiTransportOwner defaultTransportOwner =
                miniAcid.songModeEnabled()
                    ? UiTransportOwner::Song
                    : UiTransportOwner::Cycle;
            status.routing = UiStatusRouting{
                sequencedSource,
                defaultTransportOwner,
            };

            const GroovePuterMidi::TransportClockRuntimeSnapshot clock =
                GroovePuterMidi::transportClockRuntime().snapshot();
            status.clock =
                GroovePuterMidi::isExternalClockSource(clock.source) && clock.externalFollowEnabled
                    ? UiStatusClock::External
                    : UiStatusClock::Internal;

            GroovePuterMidi::ISmfPlayerService* player =
                GroovePuterMidi::smfPlayerService();
            if (player != nullptr) {
                const GroovePuterMidi::SmfPlayerSnapshot smf = player->snapshot();
                const bool playerPageSelected =
                    status.context == UiStatusContext::Player;
                const bool loadedPlayerSelected =
                    playerPageSelected &&
                    smf.state != GroovePuterMidi::SmfPlayerState::Unloaded;
                if (smfStateOwnsStatus(smf.state) || loadedPlayerSelected) {
                    status.routing = UiStatusRouting{
                        sequencedSource,
                        UiTransportOwner::Smf,
                    };
                    status.state = uiStateForSmf(smf.state);
                    status.bar = statusCount(smf.bar);
                    status.totalBars = statusCount(smf.totalBars);
                    status.output = UiStatusOutput::Midi;
                    populatePatternAddress(status, miniAcid);
                    if (smf.tempoMode == GroovePuterMidi::SmfTempoMode::Original) {
                        status.clock = UiStatusClock::File;
                    }
                    if (playerPageSelected && smf.bpmX10 > 0) {
                        status.bpm = smf.bpmX10 / 10u;
                        status.bpmTenths = smf.bpmX10 % 10u;
                    }
                    return status;
                }
            }

            status.state = miniAcid.isPlaying()
                ? UiStatusState::Play
                : UiStatusState::Stop;
            status.output = UiStatusOutput::InternalAudio;
            if (context == UiStatusContext::Dx && miniAcid.dxLocalEnabled()) {
                status.output = GroovePuterUi::editorPatternRoutes().dxChannel < 0
                    ? UiStatusOutput::Internal : UiStatusOutput::Layer;
            }
            populatePatternAddress(status, miniAcid);

            if (context == UiStatusContext::Genre && miniAcid.draftFirstSlot() >= 0) {
                // Disabled columns keep their numbers. The FEEL cycle is independent.
                status.bar = statusOneBasedIndex(miniAcid.draftBar());
                status.totalBars = 4;
            } else if (defaultTransportOwner == UiTransportOwner::Song) {
                status.bar = statusOneBasedIndex(miniAcid.songPlayheadPosition());
                status.totalBars = statusCount(
                    static_cast<uint32_t>(miniAcid.songLength() > 0
                        ? miniAcid.songLength()
                        : 1));
            } else {
                status.bar = statusOneBasedIndex(miniAcid.cycleBarIndex());
                status.totalBars = statusCount(
                    static_cast<uint32_t>(miniAcid.cycleBarCount() > 0
                        ? miniAcid.cycleBarCount()
                        : 1));
            }
            return status;
        }
    }

    UiStatusSnapshot captureUiStatusSnapshot(MiniAcid& mini_acid,
                                             UiStatusContext context) {
        return buildUiStatusSnapshot(mini_acid, context);
    }

    static const char* panelTitle(UiStatusContext context) {
#if defined(GROOVEPUTER_IMU_PROBE) || defined(GROOVEPUTER_TILT)
        // The probe and tilt builds reserve the PERFORM header for live readings.
        if (context == UiStatusContext::Perform) return nullptr;
#endif
        if (context == UiStatusContext::Dx) return "DX";
        switch (gPanel) {
            case Panel::Steps:
                if (context == UiStatusContext::Drums) return "DRUMS";
                return context == UiStatusContext::SynthB ? "SYNTH B" : "SYNTH A";
            case Panel::Knobs: return context == UiStatusContext::SynthB ? "SYNTH B" : "SYNTH A";
            case Panel::More: return context == UiStatusContext::SynthB ? "MORE B" : "MORE A";
            case Panel::DrumSound: return "SOUND";
            case Panel::DrumStep: return "STEP EDIT";
            case Panel::Rhythms: return "RHYTHMS";
            case Panel::Overview: return "OVERVIEW";
            case Panel::Genre:
            case Panel::Gen:
            case Panel::Feel: return "GENERATE";
            case Panel::Take: return "TAKE";
            case Panel::Jam: return "JAM TAKE";
            case Panel::Join: return "SONG";
            case Panel::MidiPlayer: return "MIDI PLAYER";
            case Panel::MidiFiles: return "MIDI FILES";
            case Panel::MidiStats: return "MIDI STATS";
            case Panel::MidiTracks: return "MIDI TRACKS";
            case Panel::MidiChannels: return "MIDI CHANNELS";
            case Panel::MidiStructure: return "MIDI STRUCTURE";
            case Panel::MidiHub: return "HUB MIDI";
            case Panel::MidiGrab: return "GRAB";
            case Panel::MidiOutputs: return "MIDI OUTS";
            case Panel::Perform: return "PERFORM";
            case Panel::Tools: return "TOOLS";
            case Panel::Project: return "PROJECT";
            default: return arrangementTitle(context);
        }
    }

    void drawArrangementHeader(IGfx& gfx, const UiStatusSnapshot& status,
                               const char* title, const char* line) {
        const auto p = arrangementStyle();
        const auto& r = Layout::HEADER;
        gfx.fillRect(r.x, r.y, r.w, r.h, p.background);
        gfx.drawLine(3, r.h - 1, r.w - 4, r.h - 1, p.divider);

        // Long file counters and Live Mix still need room for the clock.
        const int right = r.w - 3 - gfx.textWidth(line);
        if (right < 8 + gfx.textWidth(title)) title = uiStatusContextToken(status.context);
        const int start = right >= 28 + gfx.textWidth(title) ? 24 : 3;
        if (start == 24) {
            for (int i = 0; i < 3; ++i) {
                const int x = 4 + 5 * i;
                const auto color = currentStyle == VisualStyle::RETRO_CLASSIC
                                       ? p.track(i) : p.live;
                gfx.drawLine(x, 10, x + 5, 4, color);
                gfx.drawLine(x + 1, 10, x + 6, 4, color);
            }
        }
        gfx.setTextColor(p.text);
        gfx.drawText(start, 4, title);
        if (right - start - gfx.textWidth(title) > 9)
            gfx.drawLine(right - 6, 4, right - 6, 10, p.divider);
        const char* word = std::strstr(line, "PLAY");
        if (!word) word = std::strstr(line, "REC");
        int x = right;
        if (word && (word == line || word[-1] == ' ')) {
            char prefix[48];
            const size_t length = static_cast<size_t>(word - line);
            if (length) {
                std::memcpy(prefix, line, length);
                prefix[length] = '\0';
                gfx.drawText(x, 4, prefix);
                x += gfx.textWidth(prefix);
            }
            const char* state = *word == 'P' ? "PLAY" : "REC";
            gfx.setTextColor(p.live);
            gfx.drawText(x, 4, state);
            x += gfx.textWidth(state);
            line = word + std::strlen(state);
            gfx.setTextColor(p.text);
        }
        if (*line) gfx.drawText(x, 4, line);
    }

    void drawStandardHeader(IGfx& gfx, MiniAcid& mini_acid, const char* title) {
        // U1F: pages no longer own global header pixels or re-read live
        // status truth while composing their body.
        (void)gfx;
        (void)mini_acid;
        (void)title;
    }

    static bool isMidiPanel() {
        return gPanel == Panel::MidiPlayer || gPanel == Panel::MidiFiles ||
               gPanel == Panel::MidiStats || gPanel == Panel::MidiHub ||
               gPanel == Panel::MidiGrab || gPanel == Panel::MidiOutputs ||
               gPanel == Panel::MidiTracks || gPanel == Panel::MidiChannels ||
               gPanel == Panel::MidiStructure;
    }

    void drawStatusChrome(IGfx& gfx, const UiStatusSnapshot& status, const char* studioTitle) {
        if (studioTitle) {
            gStatusSnapshot = status;
            gStatusLine[0] = '\0';
            char line[48];
            std::snprintf(line, sizeof(line), "%u/%u %s %u %s%s%s",
                          status.bar, status.totalBars, uiStatusStateToken(status.state),
                          status.bpm, uiStatusClockToken(status.clock),
                          status.liveMixLocked ? " LM" : "", status.dirty ? "*" : "");
            if (gfx.textWidth(studioTitle) + gfx.textWidth(line) + 31 > Layout::HEADER.w)
                std::snprintf(line, sizeof(line), "%s %u %s%s%s", uiStatusStateToken(status.state),
                              status.bpm, uiStatusClockToken(status.clock),
                              status.liveMixLocked ? " LM" : "", status.dirty ? "*" : "");
            drawArrangementHeader(gfx, status, studioTitle, line);
            return;
        }
        if (!gStatusLine[0] || status != gStatusSnapshot || gPanel != gStatusLinePanel) {
            gStatusLinePanel = gPanel;
            gStatusSnapshot = status;
            if (isMidiPanel() &&
                (status.state == UiStatusState::Error || status.state == UiStatusState::Loading)) {
                std::snprintf(gStatusLine, sizeof(gStatusLine), "%s", uiStatusStateToken(status.state));
            } else if (isMidiPanel()) {
                char tempo[12];
                if (status.bpmTenths)
                    std::snprintf(tempo, sizeof(tempo), "%u.%u", status.bpm, status.bpmTenths);
                else
                    std::snprintf(tempo, sizeof(tempo), "%u", status.bpm);
                char owner[16]{};
                if (status.routing.transportOwner() != UiTransportOwner::Smf)
                    std::snprintf(owner, sizeof(owner), "GP ");
                else if (gPanel == Panel::MidiHub)
                    std::snprintf(owner, sizeof(owner), "%u/%u ", status.bar, status.totalBars);
                std::snprintf(gStatusLine, sizeof(gStatusLine), "%s%s %s BPM %s%s%s", owner,
                              uiStatusStateToken(status.state), tempo,
                              uiStatusClockToken(status.clock),
                              status.liveMixLocked ? " LM" : "", status.dirty ? "*" : "");
            } else if (const char* title = panelTitle(status.context)) {
                // The HUD has space for the transport owner and audio output.
                // The header can therefore keep the full page name at 240 px.
                char source[20]{};
                if (gPanel == Panel::Steps && status.context == UiStatusContext::Drums &&
                    status.hasPatternAddress()) {
                    std::snprintf(source, sizeof(source), "GP DR %c%u PG%u",
                                  'A' + status.patternBank, status.patternSlot + 1u, status.patternPage + 1u);
                } else {
                    formatSequencedSource(status, source, sizeof(source));
                }
                auto format = [&](const char* units) {
                    std::snprintf(gStatusLine, sizeof(gStatusLine), "%s%s%u/%u %s %u%s %s%s%s",
                                  source, *source ? "  " : "", status.bar, status.totalBars,
                                  uiStatusStateToken(status.state),
                                  status.bpm, units, uiStatusClockToken(status.clock),
                                  status.liveMixLocked ? " LM" : "", status.dirty ? "*" : "");
                };
                format(" BPM");
                if (gfx.textWidth(gStatusLine) + gfx.textWidth(title) + 31 > Layout::HEADER.w)
                    format("");
                if (gfx.textWidth(gStatusLine) + gfx.textWidth(title) + 31 > Layout::HEADER.w)
                    std::snprintf(gStatusLine, sizeof(gStatusLine), "%s%s%s %u %s%s%s",
                                  source, *source ? " " : "", uiStatusStateToken(status.state),
                                  status.bpm, uiStatusClockToken(status.clock),
                                  status.liveMixLocked ? " LM" : "", status.dirty ? "*" : "");
            } else {
                formatUiStatusLine(status, gStatusLine, sizeof(gStatusLine));
            }
        }

        if (const char* title = panelTitle(status.context)) {
            drawArrangementHeader(gfx, status, title, gStatusLine);
            return;
        }

        IGfxColor background = COLOR_BLACK;
        IGfxColor foreground = COLOR_WHITE;
        IGfxColor divider = COLOR_DARKER;
        if (currentStyle == VisualStyle::MINIMAL) {
            const auto p = arrangementStyle();
            background = p.background;
            foreground = p.text;
            divider = p.divider;
        } else if (currentStyle == VisualStyle::RETRO_CLASSIC) {
            background = IGfxColor(RetroTheme::BG_DEEP_BLACK);
            foreground = IGfxColor(RetroTheme::NEON_CYAN);
            divider = IGfxColor(RetroTheme::STATUS_ACCENT);
        } else if (currentStyle == VisualStyle::AMBER) {
            background = IGfxColor(AmberTheme::BG_DEEP_BLACK);
            foreground = IGfxColor(AmberTheme::NEON_ORANGE);
            divider = IGfxColor(AmberTheme::TEXT_DIM);
        }

        // The current renderer redraws every page each UI frame. Keep status
        // derivation outside the draw path, then paint only the already-
        // reserved 16-pixel header from the captured frame snapshot.
        gfx.fillRect(Layout::HEADER.x,
                     Layout::HEADER.y,
                     Layout::HEADER.w,
                     Layout::HEADER.h,
                     background);
        gfx.drawLine(Layout::HEADER.x,
                     Layout::HEADER.y + Layout::HEADER.h - 1,
                     Layout::HEADER.x + Layout::HEADER.w - 1,
                     Layout::HEADER.y + Layout::HEADER.h - 1,
                     divider);
        gfx.setTextColor(foreground);
#ifdef GROOVEPUTER_IMU_PROBE
        char imuLine[40];
        const char* headerText = gStatusLine;
        if (status.context == UiStatusContext::Perform) {
            ImuProbe::formatLine(imuLine, sizeof(imuLine));
            headerText = imuLine;
        }
#else
        const char* headerText = gStatusLine;
#endif
#ifdef GROOVEPUTER_TILT
        // PERFORM only: a short right-aligned tilt label (offsets are CUTOFF/DELAY steps).
        int tiltLabelW = 0;
        if (status.context == UiStatusContext::Perform) {
            const uint32_t tw = GroovePuterTilt::gWord.loadAcquire();
            char tilt[20];
            if (GroovePuterTilt::wordActive(tw)) {
                std::snprintf(tilt, sizeof(tilt), "TILT %+d %+d",
                              GroovePuterTilt::wordX(tw), GroovePuterTilt::wordY(tw));
            } else {
                std::snprintf(tilt, sizeof(tilt), "TILT OFF");
            }
            tiltLabelW = gfx.textWidth(tilt) + 4;
            gfx.setTextColor(GroovePuterTilt::wordActive(tw) ? COLOR_WHITE : divider);
            Widgets::drawClippedText(gfx,
                                     Layout::HEADER.x + Layout::HEADER.w - 4 - (tiltLabelW - 4),
                                     Layout::HEADER.y + 4,
                                     tiltLabelW,
                                     tilt);
            gfx.setTextColor(foreground);
        }
        Widgets::drawClippedText(gfx,
                                 Layout::HEADER.x + 4,
                                 Layout::HEADER.y + 4,
                                 Layout::HEADER.w - 8 - tiltLabelW,
                                 headerText);
#else
        Widgets::drawClippedText(gfx,
                                 Layout::HEADER.x + 4,
                                 Layout::HEADER.y + 4,
                                 Layout::HEADER.w - 8,
                                 headerText);
#endif
    }

    void drawLiveMixLockBadge(IGfx& gfx, const UiStatusSnapshot& status) {
        // Compatibility hook: MiniAcidDisplay already invokes this once after
        // every page. U1C makes that call render-only; U2 removes the competing
        // page/global header ownership itself.
        drawStatusChrome(gfx, status);
    }

    void beginShellFrameModel(UiShellFrameModel& model) {
        model.clear();
        gShellFrameModel = &model;
        gInfoValid = false;
        gHudLabel[0] = 0;
        gInfoLeft[0] = '\0';
        gInfoRight[0] = '\0';
    }

    void publishKnobWave(UiFooterModel::WaveMark wave) {
        if (gShellFrameModel) gShellFrameModel->footer.wave = wave;
    }

    void publishPanel(Panel panel) {
        if (gShellFrameModel && (panel == Panel::MidiHub || panel == Panel::MidiGrab ||
                                 panel == Panel::MidiOutputs || panel == Panel::Take || panel == Panel::Jam || panel == Panel::Join ||
                                 currentStyle == VisualStyle::MINIMAL ||
                                 currentStyle == VisualStyle::RETRO_CLASSIC))
            gShellFrameModel->panel = panel;
    }

    void endShellFrameModel() {
        if (gShellFrameModel && gPanel != gShellFrameModel->panel) {
            gPanel = gShellFrameModel->panel;
            gStatusLine[0] = '\0';
        }
        gShellFrameModel = nullptr;
    }

    void publishShellFooter(const char* left, const char* right) {
        if (gShellFrameModel == nullptr) return;
        gShellFrameModel->setFooter(left, right);
    }

    void publishShellHudLabel(const char* label) {
        std::snprintf(gHudLabel, sizeof(gHudLabel), "%s", label);
    }

    const char* publishedShellInfoLeft() { return gInfoLeft; }
    const char* publishedShellInfoRight() { return gInfoRight; }

    void publishShellInfo(const char* left, const char* right) {
        if (gShellFrameModel) gShellFrameModel->footer.parameterArrows = false;
        if (left) {
            std::strncpy(gInfoLeft, left, sizeof(gInfoLeft) - 1);
            gInfoLeft[sizeof(gInfoLeft) - 1] = '\0';
        } else {
            gInfoLeft[0] = '\0';
        }
        if (right) {
            std::strncpy(gInfoRight, right, sizeof(gInfoRight) - 1);
            gInfoRight[sizeof(gInfoRight) - 1] = '\0';
        } else {
            gInfoRight[0] = '\0';
        }
        gInfoValid = (left != nullptr || right != nullptr);
    }

    void publishParameterHelp(const char* hint) {
        publishShellInfo("L/R SELECT  U/D VALUE", hint);
        if (gShellFrameModel) gShellFrameModel->footer.parameterArrows = true;
    }

    void publishShellFeelOverlay(bool visible) {
        if (gShellFrameModel == nullptr) return;
        gShellFrameModel->feelOverlay = visible;
    }

    void publishShellRecording() {
        if (gShellFrameModel) gShellFrameModel->recording = true;
    }

    void drawShellFooter(IGfx& gfx, const UiFooterModel& footer) {
        if (!hintOverlayActive) {
            ThemePalette p = themePalette();
            if (currentStyle == VisualStyle::MINIMAL || currentStyle == VisualStyle::RETRO_CLASSIC) {
                const auto style = arrangementStyle();
                p.background = style.background;
                p.panel = style.divider;
                p.secondary = style.ink;
            }
            gfx.fillRect(Layout::FOOTER.x, Layout::FOOTER.y, Layout::FOOTER.w, Layout::FOOTER.h, p.background);
            gfx.drawLine(Layout::FOOTER.x, Layout::FOOTER.y,
                         Layout::FOOTER.x + Layout::FOOTER.w - 1, Layout::FOOTER.y,
                         p.panel);

            const int y = Layout::FOOTER.y + 3;
            if (gInfoValid) {
                // Oscillator shape, not a simulated audio trace. Leave other engines blank.
                using WaveMark = UiFooterModel::WaveMark;
                if (!footer.parameterArrows && gPanel == Panel::Knobs && footer.wave != WaveMark::None) {
                    for (int x = 101; x < 141; x += 10) {
                        if (footer.wave == WaveMark::Saw) {
                            gfx.drawLine(x, y + 6, x + 8, y, p.secondary);
                            gfx.drawLine(x + 8, y, x + 8, y + 6, p.secondary);
                        } else {
                            const int edge = x + (footer.wave == WaveMark::Pulse ? 2 : 5);
                            gfx.drawLine(x, y + 6, x, y, p.secondary);
                            gfx.drawLine(x, y, edge, y, p.secondary);
                            gfx.drawLine(edge, y, edge, y + 6, p.secondary);
                            gfx.drawLine(edge, y + 6, x + 9, y + 6, p.secondary);
                        }
                    }
                }
                if (footer.parameterArrows) {
                    // The device bitmap font has no arrow glyphs.
                    gfx.setTextColor(p.text);
                    for (int sign : {-1, 1}) {
                        const int x = sign < 0 ? 10 : 23;
                        gfx.drawLine(x, y + 3, x - sign * 6, y + 3, p.text);
                        const int cx = sign < 0 ? 88 : 96;
                        const int tip = y + 3 + 3 * sign;
                        gfx.drawLine(cx, y, cx, y + 6, p.text);
                        for (int side : {-1, 1}) {
                            gfx.drawLine(x, y + 3, x - sign * 2, y + 3 + side * 2, p.text);
                            gfx.drawLine(cx, tip, cx + 2 * side, tip - 2 * sign, p.text);
                        }
                    }
                    gfx.drawText(29, y, "SELECT");
                    gfx.drawText(102, y, "VALUE");
                } else if (gInfoLeft[0] != '\0') {
                    gfx.setTextColor(p.text);
                    int maxW = Layout::FOOTER.w - 8;
                    if (gInfoRight[0] != '\0') {
                        maxW -= (gfx.textWidth(gInfoRight) + 8);
                    }
                    Widgets::drawClippedText(gfx, Layout::FOOTER.x + 4, y, maxW, gInfoLeft);
                }
                if (gInfoRight[0] != '\0') {
                    gfx.setTextColor(footer.parameterArrows ? p.text :
                                     gPanel == Panel::MidiHub || gPanel == Panel::MidiGrab
                                         ? arrangementStyle().cursor : p.secondary);
                    int tw = gfx.textWidth(gInfoRight);
                    const int pad = footer.parameterArrows && tw <= 94 ? 12 : 4;
                    gfx.drawText(Layout::FOOTER.x + Layout::FOOTER.w - pad - tw, y, gInfoRight);
                }
            } else {
                if (gStatusSnapshot.dirty) {
                    gfx.setTextColor(p.accent);
                    gfx.drawText(Layout::FOOTER.x + 4, y, "* MODIFIED");
                }
                gfx.setTextColor(p.secondary);
                const char* hPrompt = "ALT+H HELP";  // plain H is page-local (Melody chord)
                int tw = gfx.textWidth(hPrompt);
                gfx.drawText(Layout::FOOTER.x + Layout::FOOTER.w - 4 - tw, y, hPrompt);
            }
            return;
        }
        LayoutManager::drawFooter(gfx,
                                  footer.valid ? footer.left : "",
                                  footer.valid ? footer.right : "");
    }

    void drawStandardFooter(IGfx& gfx, const char* left, const char* right) {
        (void)gfx;
        publishShellFooter(left, right);
    }

    void drawVerticalList(IGfx& gfx, int x, int y, int width,
                          const char* const* items, int itemCount,
                          int selectedIndex, bool hasFocus,
                          int iconIndex) {
        for (int i = 0; i < itemCount; i++) {
            int rowY = y + i * Layout::LINE_HEIGHT;
            bool selected = (i == selectedIndex) && hasFocus;
            bool hasIcon = (i == iconIndex);
            Widgets::drawListRow(gfx, x, rowY, width, items[i], selected, hasIcon);
        }
    }

    void drawChannelActivityBar(IGfx& gfx, int x, int y, int width, int height,
                                const bool* activeFlags, int channelCount) {
        if (channelCount <= 0) return;

        const int gap = 2;
        const int segmentW = (width - gap * (channelCount - 1)) / channelCount;

        for (int i = 0; i < channelCount; ++i) {
            int sx = x + i * (segmentW + gap);

            if (activeFlags[i]) {
                gfx.fillRect(sx, y, segmentW, height, COLOR_KNOB_1);
            } else {
                gfx.drawRect(sx, y, segmentW, height, COLOR_DARKER);
            }
        }
    }

    void drawButtonGridHelper(IGfx& gfx, int x, int y,
                              const char* const* labels, int labelsCount,
                              int selectedIndex, bool hasFocus) {
        Widgets::drawButtonGrid(
            gfx,
            x, y,
            58, 10,
            2, 4,
            labels,
            labelsCount,
            hasFocus ? selectedIndex : -1
        );
    }

#if GROOVEPUTER_ENABLE_WAVEFORM
    // One reader-owned PCM block per frame, drawn directly without a UI history.
    static void drawTrace(IGfx& gfx, MiniAcid& mini_acid, int x, int y, int w, int h, bool inTake) {
        if (!waveformOverlay.enabled || w < 2 || h < 4) return;
        const int midY = y + h / 2;
        const int amplitudeUp = midY - y;
        const int amplitudeDown = y + h - 1 - midY;
        const auto palette = arrangementStyle();
        gfx.drawLine(x, midY, x + w - 1, midY, palette.rule);
        if (GroovePuterMidi::followOutputSilenced()) return;
        const auto& waveBuffer = mini_acid.getWaveformBuffer();
        if (waveBuffer.count < 2 || mini_acid.lastAudioPeak() == 0) return;
        int32_t peak = 0;
        for (size_t i = 0; i < waveBuffer.count; ++i) {
            const int32_t s = waveBuffer.data[i];
            peak = std::max(peak, s < 0 ? -s : s);
        }
        if (peak < 128) return;
        const int32_t visualPeak = std::max<int32_t>(peak, 2048);
        const int points = w;
        const auto sampleY = [&](int px) {
            const size_t idx = px * (waveBuffer.count - 1) / (points - 1);
            const int32_t sample = waveBuffer.data[idx];
            const int scale = sample >= 0 ? amplitudeUp : amplitudeDown;
            return midY - (sample * scale) / visualPeak;
        };
        int prev = sampleY(0);
        for (int px = 1; px < points; ++px) {
            const int next = sampleY(px);
            drawLineColored(gfx, x + px - 1, prev, x + px, next, inTake ? palette.ink : palette.divider);
            prev = next;
        }
    }
#endif

    void drawTakeWaveform(IGfx& gfx, MiniAcid& mini_acid, LayoutRect bounds) {
#if GROOVEPUTER_ENABLE_WAVEFORM
        drawTrace(gfx, mini_acid, bounds.x, bounds.y, bounds.w, bounds.h, true);
#else
        (void)gfx;
        (void)mini_acid;
        (void)bounds;
#endif
    }

    constexpr int kHudRouteX = Layout::PERFORMANCE_WAVEFORM.x - 2;

    static int routeOutputX(IGfx& gfx) {
        const char* owner = uiTransportOwnerToken(gStatusSnapshot.routing.transportOwner());
        return kHudRouteX + gfx.textWidth(owner) + 4;
    }

    void drawWaveformOverlay(IGfx& gfx, MiniAcid& mini_acid) {
#if GROOVEPUTER_ENABLE_WAVEFORM
        if (gPanel == Panel::Jam || gPanel == Panel::Take || gPanel == Panel::Join) return;
        const auto& area = Layout::PERFORMANCE_WAVEFORM;
        int x = area.x;
        if (panelTitle(gStatusSnapshot.context)) {
            const char* output = uiStatusOutputToken(uiStatusCanonicalTrackOutput(gStatusSnapshot));
            x = routeOutputX(gfx) + gfx.textWidth(output) + 2;
        }
        drawTrace(gfx, mini_acid, x, area.y, area.x + area.w - x, area.h, false);
#else
        (void)gfx;
        (void)mini_acid;
#endif
    }

    void drawMutesOverlay(IGfx& gfx, MiniAcid& mini_acid) {
        const auto p = arrangementStyle();
        const bool amber = currentStyle == VisualStyle::AMBER;
        const auto mutedColor = amber ? IGfxColor(AmberTheme::NEON_ORANGE) : themePalette().danger;
        const uint16_t active = mini_acid.liveControlActiveMask();
        const uint16_t pulses = mini_acid.trackPulseMask();
        const int y = Layout::PERFORMANCE_HUD.y;

        for (int i = 0; i < GroovePuterUi::kProjectMuteCount; ++i) {
            const int x = Layout::PERFORMANCE_MUTE_X + i * 9;
            const char digit[] = {GroovePuterUi::kProjectMuteKeys[i], 0};
            const int track = GroovePuterUi::projectRowTrack(i);
            const auto bit = GroovePuterUi::projectTrackMask(track);
            const bool muted = !(active & bit);
            const bool hit = pulses & bit;
            const auto normal = amber ? IGfxColor(AmberTheme::NEON_CYAN) : p.track(track);
            const auto color = muted ? mutedColor : normal;

            // Keep mute legible even during a flash, without crossing the digit.
            if (hit) gfx.fillRect(x - 1, y, 8, 8, color);
            gfx.setTextColor(hit ? COLOR_BLACK : color);
            gfx.drawText(x, y, digit);
            if (muted) gfx.fillRect(x, y + Layout::PERFORMANCE_HUD.h - 1, 6, 1, color);
        }
    }

    void drawFeelOverlay(IGfx& gfx, MiniAcid& mini_acid, bool pulse) {
        const auto& feel = mini_acid.sceneManager().currentScene().feel;
        int grid = feel.gridSteps;
        if (grid != 8 && grid != 16 && grid != 32) grid = 16;
        int bars = feel.patternBars;
        if (gStatusSnapshot.context == UiStatusContext::Dx && mini_acid.pairPlayActive(2))
            bars = 2;
        if (bars != 1 && bars != 2 && bars != 4 && bars != 8) bars = 1;
        int tb = feel.timebase;
        if (tb < 0) tb = 0;
        if (tb > 2) tb = 2;

        const char* gridStr = (grid == 8) ? "1/8" : (grid == 32) ? "1/32" : "1/16";
        // Readable without a legend: "1/16 1BAR", plus x.5 / x2 when the
        // timebase is half or double (it read "G1/16 TN L1B").
        const char* tbStr = (tb == 0) ? " x.5" : (tb == 2) ? " x2" : "";
        char buf[24];
        snprintf(buf, sizeof(buf), "%s %dBAR%s", gridStr, bars, tbStr);

        const int x = Layout::CONTENT_PAD_X;
        const int y = Layout::PERFORMANCE_HUD.y;

        const auto p = arrangementStyle();
        IGfxColor textColor = p.secondary;
        if (currentStyle == VisualStyle::RETRO_CLASSIC) {
            textColor = IGfxColor(RetroTheme::TEXT_SECONDARY);
        } else if (currentStyle == VisualStyle::AMBER) {
            textColor = IGfxColor(AmberTheme::TEXT_SECONDARY);
        }

        if (pulse) {
            int w = gfx.textWidth(buf);
            gfx.fillRect(x - 2, y - 1, w + 4, 10, p.chip);
            gfx.setTextColor(p.chipText);
        } else {
            gfx.setTextColor(textColor);
        }

        gfx.drawText(x, y, buf);
    }

    static void drawArrangementRouting(IGfx& gfx, const ThemePalette& palette) {
        // Even the longest feel label ends at x=82. The mute digits start at 138.
        const char* owner = uiTransportOwnerToken(gStatusSnapshot.routing.transportOwner());
        const char* output = uiStatusOutputToken(uiStatusCanonicalTrackOutput(gStatusSnapshot));
        gfx.setTextColor(palette.secondary);
        if (*owner) gfx.drawText(kHudRouteX, Layout::PERFORMANCE_HUD.y, owner);
        gfx.drawText(routeOutputX(gfx), Layout::PERFORMANCE_HUD.y, output);
    }

    void drawPerformanceHud(IGfx& gfx, MiniAcid& mini_acid, bool feelPulse,
                            bool showFeelOverlay) {
        // HUB and GRAB use this row for the selected range and destination.
        if (gPanel == Panel::MidiHub || gPanel == Panel::MidiGrab) return;
        if (gPanel == Panel::DrumStep || gPanel == Panel::Rhythms) return;
        if (isMidiPanel()) {
            // A pattern's local mutes and audio trace are unrelated to the file.
            const auto style = arrangementStyle();
            const auto& r = Layout::PERFORMANCE_HUD;
            gfx.fillRect(r.x, r.y, r.w, r.h, style.background);
            gfx.setTextColor(style.secondary);
            if (gStatusSnapshot.state == UiStatusState::Error ||
                gStatusSnapshot.state == UiStatusState::Loading ||
                gStatusSnapshot.routing.transportOwner() != UiTransportOwner::Smf) return;
            if (gPanel == Panel::MidiPlayer) {
                gfx.drawText(4, r.y + 1, "1-9 MUTE");
                const char* tools = "H ROUTES  I INFO  D STATS";
                gfx.drawText(r.w - 4 - gfx.textWidth(tools), r.y + 1, tools);
            } else if (gPanel != Panel::MidiStructure) {  // its last row needs the space
                // The cursor browses a new file while the loaded one keeps playing.
                if (auto* player = GroovePuterMidi::smfPlayerService()) {
                    const auto smf = player->snapshot();
                    if (smf.filename[0] && (smf.state == GroovePuterMidi::SmfPlayerState::Stopped ||
                        smf.state == GroovePuterMidi::SmfPlayerState::Playing ||
                        smf.state == GroovePuterMidi::SmfPlayerState::Paused ||
                        smf.state == GroovePuterMidi::SmfPlayerState::Armed)) {
                        gfx.drawText(4, r.y + 1, "LOADED");
                        gfx.setTextColor(style.ink);
                        Widgets::drawClippedFilename(gfx, 50, r.y + 1, r.w - 54, smf.filename);
                    }
                }
            }
            return;
        }
        const ThemePalette palette = themePalette();
        gfx.fillRect(Layout::PERFORMANCE_HUD.x,
                     Layout::PERFORMANCE_HUD.y,
                     Layout::PERFORMANCE_HUD.w,
                     Layout::PERFORMANCE_HUD.h,
                     palette.background);
        drawWaveformOverlay(gfx, mini_acid);
        if (showFeelOverlay) drawFeelOverlay(gfx, mini_acid, feelPulse);
        else if (gHudLabel[0]) {
            gfx.setTextColor(palette.secondary);
            gfx.drawText(4, Layout::PERFORMANCE_HUD.y, gHudLabel);
        }
        if (panelTitle(gStatusSnapshot.context)) drawArrangementRouting(gfx, palette);
        // Mutes are intentionally last so their digits remain the topmost,
        // readable layer even while the waveform is moving.
        drawMutesOverlay(gfx, mini_acid);
    }

    void drawFeelHeaderHud(IGfx& gfx, MiniAcid& mini_acid, int x, int y) {
        (void)x;
        (void)y;
        const auto& feel = mini_acid.sceneManager().currentScene().feel;
        int grid = feel.gridSteps;
        if (grid != 8 && grid != 16 && grid != 32) grid = 16;
        int bars = feel.patternBars;
        if (bars != 1 && bars != 2 && bars != 4 && bars != 8) bars = 1;
        int tb = feel.timebase;
        if (tb < 0) tb = 0;
        if (tb > 2) tb = 2;

        char tbChar = (tb == 0) ? 'H' : (tb == 2) ? 'D' : 'N';
        char buf[20];
        snprintf(buf, sizeof(buf), "G%d T%c L%d", grid, tbChar, bars);

        // Draw as right-aligned chip inside header, clipped and isolated from title text.
        const int chipW = 72;
        const int chipH = 9;
        const int chipX = Layout::HEADER.x + Layout::HEADER.w - chipW - 14; // keep REC area free
        const int chipY = 3;

        gfx.fillRect(chipX, chipY, chipW, chipH, COLOR_BLACK);
        gfx.setTextColor(COLOR_LABEL);
        Widgets::drawClippedText(gfx, chipX, chipY, chipW, buf);
    }

    void showToast(const char* msg, int durationMs) {
        if (!msg) return;
        snprintf(gToastMsg, sizeof(gToastMsg), "%s", msg);
        gToastEndMs = millis() + durationMs;
    }

    void drawToast(IGfx& gfx) {
        if (millis() < gToastEndMs) {
            const ThemePalette p = themePalette();
            int w = gfx.width();
            int tw = gfx.textWidth(gToastMsg);
            int x = (w - tw) / 2;
            const bool synth = gStatusSnapshot.context == UiStatusContext::SynthA ||
                               gStatusSnapshot.context == UiStatusContext::SynthB ||
                               gStatusSnapshot.context == UiStatusContext::Dx;
            // Reserve the mute strip and all 16 steps even while a source
            // change or a note edit is being confirmed.
            const int y = synth ? Layout::FOOTER.y + 4 : gfx.height() - 25;
            if (synth)
                gfx.fillRect(0, Layout::FOOTER.y + 1, w, Layout::FOOTER.h - 1, p.background);
            gfx.fillRect(x - 4, y - 2, tw + 8, 11, p.background);
            gfx.drawRect(x - 4, y - 2, tw + 8, 11, p.accent);
            gfx.setTextColor(COLOR_WHITE);
            gfx.drawText(x, y, gToastMsg);
        }
    }

    void setHintOverlayActive(bool active) {
        hintOverlayActive = active;
        if (!active) {
            g_hintOverlayHeld = false;
            g_hintOverlayTimedActive = false;
            g_hintOverlayTimedUntilMs = 0;
        }
    }

    bool dismissHintOverlay() {
        g_hintOverlayTimedActive = false;
        g_hintOverlayTimedUntilMs = 0;
        if (hintOverlayActive) {
            hintOverlayActive = false;
            return true;
        }
        return false;
    }

    bool updateHintOverlay(bool hHeld, uint32_t nowMs) {
        if (hHeld && !g_hintOverlayHeld) {
            g_hPressStartMs = nowMs;
        } else if (!hHeld && g_hintOverlayHeld) {
            const uint32_t holdDuration = nowMs - g_hPressStartMs;
            if (holdDuration < 350) {
                // Short press (single click / tap): toggle or activate for 5 seconds
                if (g_hintOverlayTimedActive && static_cast<int32_t>(g_hintOverlayTimedUntilMs - nowMs) > 0) {
                    g_hintOverlayTimedActive = false;
                    g_hintOverlayTimedUntilMs = 0;
                } else {
                    g_hintOverlayTimedActive = true;
                    g_hintOverlayTimedUntilMs = nowMs + 5000;
                }
            } else {
                // Long press (hold): immediately dismiss on release
                g_hintOverlayTimedActive = false;
                g_hintOverlayTimedUntilMs = 0;
            }
        }
        g_hintOverlayHeld = hHeld;

        if (g_hintOverlayTimedActive && static_cast<int32_t>(nowMs - g_hintOverlayTimedUntilMs) >= 0) {
            g_hintOverlayTimedActive = false;
            g_hintOverlayTimedUntilMs = 0;
        }

        const bool shouldBeActive = hHeld || g_hintOverlayTimedActive;
        if (shouldBeActive != hintOverlayActive) {
            hintOverlayActive = shouldBeActive;
            return true;
        }
        return false;
    }

}
