#include "sequencer_hub_page.h"
#include "src/midi/transport_clock_runtime.h"
#include "../arrangement_style.h"
#include "../components/track_row.h"
#include "../ui_common.h"
#include "../ui_input.h"
#include "../external_device_studio.h"
#include "../ui_colors.h"
#include "../ui_utils.h"
#include "../retro_ui_theme.h"
#include "../retro_widgets.h"
#include "../amber_ui_theme.h"
#include "../amber_widgets.h"
#include "../ui_clipboard.h"
#include "src/phrase/shared_melody_bar_clipboard.h"
#include "../../debug_log.h"
#include "../key_normalize.h"
#include "../dx_slot_selection.h"
#include "../project_mute_keys.h"
#include "../drum_lanes.h"
#include "../drum_clipboard.h"
#include "../workflow_mode.h"
#include <cstring>

namespace {
constexpr int kHubTrackCount = GroovePuterUi::kProjectMuteCount;
constexpr int kHubVisibleTracks = 6;
constexpr int kHubOverviewTopInset = 8;

inline void buildHubTrackLabel(int trackIdx, char* out, size_t outSize, const std::string&) {
    if (!out || outSize == 0) return;
    static constexpr const char* names[] = {"A", "B", "DX", "BD", "SD", "CP", "CH", "OH", "P1", "P2"};
    if (trackIdx < 0 || trackIdx >= kHubTrackCount) {
        out[0] = 0;
        return;
    }
    const char* name = names[trackIdx];
    const char key = GroovePuterUi::projectMuteKey(GroovePuterUi::projectRowTrack(trackIdx));
    std::snprintf(out, outSize, "%c|%s", key, name);
}

inline bool hubTrackHitAt(uint16_t mask, int step) {
    return mask & (1u << step);
}

// Read each drum cache or DX event list once per row, not once per cell.
inline uint16_t hubTrackHits(MiniAcid& engine, int row) {
    uint16_t hits = 0;
    if (row < 2) {
        const auto* working = engine.currentWorking303Pattern(row);
        const auto* notes = working ? nullptr : engine.pattern303Steps(row);
        for (int step = 0; step < SEQ_STEPS; ++step)
            if ((working ? working->steps[step].note : notes[step]) >= 0) hits |= 1u << step;
        return hits;
    }
    if (row == 2) {
        const auto& scene = engine.sceneManager().currentScene();
        // The latched slot also follows L (two bars) and pending pattern switches.
        const int slot = engine.isPlaying() ? int(engine.dxPlayingPattern()) - 1 : scene.dx.selected;
        if (slot < 0 || slot >= 16) return 0;
        if (const auto* melody = scene.dxMelodies.active(slot)) {
            constexpr int bar = PhraseRuntime::kTicksPerBar;
            const int tick = engine.isPlaying() ? engine.dxMelodyTick(melody->lengthTicks) : 0;
            const int start = tick - tick % bar;
            for (unsigned n = 0; n < melody->count; ++n) {
                const int offset = melody->events[n].startTick - start;
                if (offset >= 0 && offset < bar) hits |= 1u << (offset / (bar / SEQ_STEPS));
            }
        } else {
            for (int step = 0; step < SEQ_STEPS; ++step)
                if (scene.dx.patterns[slot].steps[step].note) hits |= 1u << step;
        }
        return hits;
    }

    const bool* primary = nullptr;
    const bool* layer = nullptr;
    switch (GroovePuterUi::projectRowTrack(row) - 2) {
        case 0: primary = engine.patternKickSteps(); break;
        case 1: primary = engine.patternSnareSteps(); break;
        case 2: primary = engine.patternHatSteps(); break;
        case 3: primary = engine.patternOpenHatSteps(); break;
        case 4: primary = engine.patternMidTomSteps(); layer = engine.patternRimSteps(); break;
        case 5: primary = engine.patternHighTomSteps(); break;
        case 7: primary = engine.patternClapSteps(); break;
        default: return 0;
    }
    for (int step = 0; step < SEQ_STEPS; ++step)
        if (primary[step] || (layer && layer[step])) hits |= 1u << step;
    return hits;
}

inline bool hubTrackActive(const MiniAcid& engine, int row) {
    const int track = GroovePuterUi::projectRowTrack(row);
    return engine.isTrackActive(track) ||
           (track == GroovePuterUi::kPerc1Track && engine.isTrackActive(GroovePuterUi::kRimTrack));
}

inline float hubTrackVolume(const MiniAcid& engine, int row) {
    const int track = GroovePuterUi::projectRowTrack(row);
    if (track == GroovePuterUi::kDxMuteTrack) return 0;  // DX has no mixer fader.
    const float vol = engine.getTrackVolume(static_cast<VoiceId>(track));
    return track == GroovePuterUi::kPerc1Track
        ? std::max(vol, engine.getTrackVolume(static_cast<VoiceId>(GroovePuterUi::kRimTrack)))
        : vol;
}

inline void drawHubScrollbar(IGfx& gfx,
                             int x,
                             int y,
                             int h,
                             int total,
                             int visible,
                             int first,
                             IGfxColor trackColor,
                             IGfxColor thumbColor) {
    if (total <= visible || visible <= 0 || h <= 4) return;
    gfx.drawRect(x, y, 3, h, trackColor);
    int thumbH = (h * visible) / total;
    if (thumbH < 5) thumbH = 5;
    int travel = h - thumbH - 2;
    if (travel < 0) travel = 0;
    int maxFirst = total - visible;
    int thumbY = y + 1;
    if (maxFirst > 0) {
        thumbY += (travel * first) / maxFirst;
    }
    gfx.fillRect(x + 1, thumbY, 1, thumbH, thumbColor);
}
} // namespace

SequencerHubPage::SequencerHubPage(IGfx& gfx, MiniAcid& mini_acid, AudioGuard audio_guard)
    : mini_acid_(mini_acid), audio_guard_(audio_guard) {
    (void)gfx;

    DrumSequencerGridComponent::Callbacks cb;
    cb.onToggle = [this](int step, int voice) {
        withAudioGuard([&]() { mini_acid_.toggleDrumStep(voice, step); });
    };
    cb.cursorStep = [this]() { return stepCursor_; };
    cb.cursorVoice = [this]() { return voiceCursor_; };
    cb.gridFocused = [this]() {
        return mode_ == Mode::DETAIL && isDrumTrack(selectedTrack_) && focus_ == FocusLane::GRID;
    };
    cb.currentStep = [this]() { return mini_acid_.currentStep(); };

    drumGrid_ = std::make_unique<DrumSequencerGridComponent>(mini_acid_, cb);
    syncOverviewScroll();
}

int SequencerHubPage::getDrumVoiceIndex(int trackIdx) {
    return GroovePuterUi::drumEditableVoice(mini_acid_.sceneManager().getCurrentDrumPattern(),
                                            trackIdx - 3, stepCursor_, mini_acid_.currentDrumEngineName());
}

void SequencerHubPage::draw(IGfx& gfx) {
    switch (hub_style_) {
        case VisualStyle::AMBER:
            drawAmberStyle(gfx);
            break;
        case VisualStyle::MINIMAL_DARK:
            drawTEGridStyle(gfx);
            break;
        case VisualStyle::RETRO_CLASSIC:
        case VisualStyle::MINIMAL:
        default:
            // CLEAN shares the CYBER hub structure; forms differ inside the shared draw.
            drawRetroClassicStyle(gfx);
            break;
    }
    if (mode_ == Mode::OVERVIEW && selectedTrack_ == 2) {
        const int slot = mini_acid_.sceneManager().currentScene().dx.selected;
        char hint[32];
        std::snprintf(hint, sizeof(hint), "DX %c%d  Q-I PAT  B BANK",
                      'A' + songPatternBank(slot), 1 + songPatternIndexInBank(slot));
        UI::publishShellInfo(hint, "ENT OPEN");
    } else if (mode_ == Mode::OVERVIEW) {
        const bool drum = isDrumTrack(selectedTrack_);
        UI::publishShellInfo(drum ? "X HIT  A ACC  FN+3 DX" : "U/D TRK  L/R STEP  FN+3 DX", "ENT OPEN");
    }
}

void SequencerHubPage::drawMinimalStyle(IGfx& gfx) {
    if (mode_ == Mode::OVERVIEW) {
        drawOverview(gfx);
    } else {
        drawDetail(gfx);
    }
}

void SequencerHubPage::drawTEGridStyle(IGfx& gfx) {
    const Rect& bounds = getBoundaries();
    int x = bounds.x;
    int y = bounds.y;
    int w = bounds.w;
    int h = bounds.h;

    const IGfxColor TE_BLACK = IGfxColor::Black();
    const IGfxColor TE_WHITE = IGfxColor::White();
    const IGfxColor TE_GRID = IGfxColor(0x404040);
    const IGfxColor TE_ACCENT = IGfxColor(0xC0C0C0);
    const IGfxColor TE_DIM = IGfxColor(0x808080);
    const IGfxColor TE_ACTIVE = IGfxColor(0xFFFFFF);

    gfx.fillRect(x, y, w, h, TE_BLACK);

    int header_h = 11;
    gfx.fillRect(x, y, w, header_h, TE_WHITE);
    gfx.setTextColor(TE_BLACK);

    char titleBuf[32];
    if (mode_ == Mode::OVERVIEW) {
        snprintf(titleBuf, sizeof(titleBuf), "SEQ OVERVIEW P%d", mini_acid_.currentPageIndex() + 1);
    } else {
        const char* trackName = "?";
        if (selectedTrack_ == 0) trackName = "A";
        else if (selectedTrack_ == 1) trackName = "B";
        else if (selectedTrack_ == 2) trackName = "DX";
        else {
            static char drumName[8];
            snprintf(drumName, sizeof(drumName), "D%d", selectedTrack_ - 2);
            trackName = drumName;
        }
        snprintf(titleBuf, sizeof(titleBuf), "SEQ %s P%d", trackName, mini_acid_.currentPageIndex() + 1);
    }
    gfx.drawText(x + 2, y + 2, titleBuf);

    char statusBuf[32];
    bool playing = mini_acid_.isPlaying();
    int bpm = (int)mini_acid_.bpm();
    snprintf(statusBuf, sizeof(statusBuf), "%s %03d", playing ? ">" : "||", bpm);
    int statusW = textWidth(gfx, statusBuf);
    gfx.drawText(x + w - statusW - 2, y + 2, statusBuf);

    int content_y = y + header_h + 1 + kHubOverviewTopInset;
    int content_h = h - header_h - 12 - kHubOverviewTopInset;

    if (mode_ == Mode::OVERVIEW) {
        syncOverviewScroll();
        const int row_h = 14;
        const int track_count = kHubTrackCount;
        const int visible_tracks = kHubVisibleTracks;
        const int first_track = overviewScroll_;

        for (int i = 0; i <= visible_tracks; i++) {
            int ly = content_y + i * row_h;
            gfx.drawLine(x, ly, x + w - 1, ly, TE_GRID);
        }

        for (int row = 0; row < visible_tracks; row++) {
            const int track_idx = first_track + row;
            if (track_idx >= track_count) break;
            int ry = content_y + row * row_h;
            bool selected = (track_idx == selectedTrack_);

            float vol = hubTrackVolume(mini_acid_, track_idx);
            float vol_norm = vol / 1.2f;
            if (vol_norm < 0.0f) vol_norm = 0.0f;
            if (vol_norm > 1.0f) vol_norm = 1.0f;
            int row_w = w - 2;
            int fill_w = (int)(row_w * vol_norm + 0.5f);

            const IGfxColor te_strip_empty = TE_BLACK;
            const IGfxColor te_strip_fill = selected ? IGfxColor(0x606060) : IGfxColor(0x282828);
            gfx.fillRect(x + 1, ry + 1, row_w, row_h - 1, te_strip_empty);
            if (fill_w > 0) {
                gfx.fillRect(x + 1, ry + 1, fill_w, row_h - 1, te_strip_fill);
                if (fill_w < row_w - 1) {
                    gfx.drawLine(x + 1 + fill_w, ry + 1, x + 1 + fill_w, ry + row_h - 1, TE_ACCENT);
                }
            }
            if (selected) {
                gfx.drawRect(x + 1, ry + 1, row_w, row_h - 1, TE_WHITE);
            }

            char label[12];
            buildHubTrackLabel(track_idx, label, sizeof(label), mini_acid_.currentDrumEngineName());

            gfx.setTextColor(selected ? TE_WHITE : TE_DIM);
            gfx.drawText(x + 4, ry + 2, label);

            bool active = hubTrackActive(mini_acid_, track_idx);
            int led_x = x + 30;
            int led_y = ry + row_h / 2 - 2;
            if (active && playing) {
                gfx.fillRect(led_x, led_y, 4, 4, TE_ACTIVE);
            }
            gfx.drawRect(led_x, led_y, 4, 4, selected ? TE_WHITE : TE_GRID);

            int grid_x = x + 40;
            int cell_w = 10;
            int cell_h = row_h - 4;
            int currentStep = mini_acid_.currentStep();

            const auto hits = hubTrackHits(mini_acid_, track_idx);
            for (int s = 0; s < 16; s++) {
                int cx = grid_x + s * cell_w;
                const bool hit = hubTrackHitAt(hits, s);

                IGfxColor cellBg = TE_BLACK;
                if (s == currentStep && playing) cellBg = TE_GRID;
                if (hit) cellBg = selected ? TE_ACCENT : TE_WHITE;
                if (selected && s == stepCursor_) cellBg = TE_BLACK;

                gfx.fillRect(cx, ry + 2, cell_w - 1, cell_h, cellBg);

                if (s == currentStep && playing) {
                    float prog = mini_acid_.getStepProgress();
                    int scanX = cx + (int)(prog * (float)(cell_w - 1));
                    gfx.drawLine(scanX, ry + 2, scanX, ry + 2 + cell_h - 1, TE_WHITE);
                }

                IGfxColor borderColor = TE_GRID;
                if (s % 4 == 0) borderColor = TE_ACCENT;
                if (selected && s == stepCursor_) borderColor = TE_WHITE;
                gfx.drawRect(cx, ry + 2, cell_w - 1, cell_h, borderColor);
            }

            char volBuf[8];
            int volPct = (int)(vol * 100.0f + 0.5f);
            if (track_idx == 2) std::strcpy(volBuf, "--");
            else std::snprintf(volBuf, sizeof(volBuf), "%d", volPct);
            int volTextW = textWidth(gfx, volBuf);
            gfx.setTextColor(selected ? TE_WHITE : TE_DIM);
            gfx.drawText(x + w - volTextW - 4, ry + 2, volBuf);
        }
        drawHubScrollbar(gfx,
                         x + w - 3,
                         content_y,
                         visible_tracks * row_h,
                         track_count,
                         visible_tracks,
                         first_track,
                         TE_GRID,
                         TE_ACTIVE);
    } else {
        if (isDrumTrack(selectedTrack_)) {
            drumGrid_->setBoundaries(Rect(x + 2, content_y, w - 4, content_h - 2));
            drumGrid_->draw(gfx);
        } else {
            int cell_w = 14;
            int cell_h = content_h - 20;
            int grid_x = x + (w - cell_w * 16) / 2;
            int grid_y = content_y + 10;

            const int8_t* notes = mini_acid_.pattern303Steps(selectedTrack_);
            const bool* accents = mini_acid_.pattern303AccentSteps(selectedTrack_);
            const bool* slides = mini_acid_.pattern303SlideSteps(selectedTrack_);
            const SynthPattern* working =
                mini_acid_.currentWorking303Pattern(selectedTrack_);
            int playingStep = mini_acid_.currentStep();

            for (int s = 0; s < 16; s++) {
                int cx = grid_x + s * cell_w;
                bool isCursor = (s == stepCursor_);
                bool isPlay = (s == playingStep && playing);
                const int8_t note = working ? working->steps[s].note : notes[s];
                const bool accent = working ? working->steps[s].accent : accents[s];
                const bool slide = working ? working->steps[s].slide : slides[s];

                IGfxColor bgColor = (s % 4 == 0) ? TE_GRID : TE_BLACK;
                if (isCursor) bgColor = TE_ACCENT;
                if (isPlay) bgColor = TE_WHITE;

                gfx.fillRect(cx, grid_y, cell_w - 1, cell_h, bgColor);
                gfx.drawRect(cx, grid_y, cell_w - 1, cell_h, TE_GRID);

                if (note >= 0) {
                    char n[8];
                    formatNoteName(note, n, sizeof(n));
                    IGfxColor textColor = isCursor || isPlay ? TE_BLACK : TE_WHITE;
                    gfx.setTextColor(textColor);
                    int text_w = textWidth(gfx, n);
                    gfx.drawText(cx + (cell_w - text_w) / 2, grid_y + 5, n);

                    if (accent) {
                        gfx.fillRect(cx + 2, grid_y + cell_h - 6, 3, 3, isCursor || isPlay ? TE_BLACK : TE_WHITE);
                    }
                    if (slide) {
                        gfx.fillRect(cx + cell_w - 5, grid_y + cell_h - 6, 3, 3, isCursor || isPlay ? TE_BLACK : TE_WHITE);
                    }
                }
            }
        }
    }

    int footer_y = y + h - 11;
    gfx.drawLine(x, footer_y - 1, x + w - 1, footer_y - 1, TE_GRID);
    gfx.setTextColor(TE_DIM);

    const char* footer_text = (mode_ == Mode::OVERVIEW)
        ? "UP/DN:TRK FN<>:VOL X:HIT A:ACC"
        : "ESC  A/Z:NOTE S/X:OCT";
    gfx.drawText(x + 2, footer_y + 2, footer_text);

    if (playing) {
        gfx.setTextColor(TE_WHITE);
        gfx.drawText(x + w - 10, footer_y + 2, ">");
    }
}

void SequencerHubPage::drawRetroClassicStyle(IGfx& gfx) {
#ifdef USE_RETRO_THEME
    const UI::ThemePalette p = UI::themePalette();
    const bool clean = UI::currentStyle == VisualStyle::MINIMAL;
    const Rect& bounds = getBoundaries();
    int x = bounds.x;
    int y = bounds.y;
    int w = bounds.w;
    int h = bounds.h;

    int playingStep = mini_acid_.currentStep();
    bool isPlaying = mini_acid_.isPlaying();
    int bpm = (int)(mini_acid_.bpm() + 0.5f);

    if (mode_ == Mode::OVERVIEW) {
        UI::publishPanel(UI::Panel::Overview);
        syncOverviewScroll();
        const auto style = UI::arrangementStyle();
        const auto engine = mini_acid_.currentDrumEngineName();
        constexpr int rulerY = Layout::CONTENT.y + 3;
        constexpr int rowY = rulerY + 13;
        constexpr int rowH = 13;
        constexpr int levelRight = Layout::CONTENT.w - 6;
        constexpr int meterW = 24;
        using TrackRow::stepX;
        gfx.fillRect(Layout::CONTENT.x, Layout::CONTENT.y, Layout::CONTENT.w,
                     Layout::CONTENT.h, style.background);

        gfx.setTextColor(style.secondary);
        gfx.drawText(4, rulerY, "GP");
        gfx.drawText(levelRight - gfx.textWidth("VOL"), rulerY, "VOL");
        for (int s = 0; s < SEQ_STEPS; ++s) {
            const int cx = stepX(s);
            const bool focus = s == stepCursor_;
            // Two adjacent two-digit labels need more than a ten-pixel cell.
            const bool crowded = s >= 9 && stepCursor_ == s + 1;
            if (focus || (s % 4 == 0 && !crowded)) {
                char number[4];
                std::snprintf(number, sizeof(number), "%d", s + 1);
                gfx.setTextColor(focus ? style.cursor : style.text);
                gfx.drawText(cx + 5 - gfx.textWidth(number) / 2, rulerY, number);
                if (focus) gfx.fillRect(cx + 1, rulerY + 8, 7, 1, style.cursor);
            } else {
                gfx.fillRect(cx + 4, rulerY + 4, 1, 2, style.rule);
            }
        }
        for (int row = 0; row < kHubVisibleTracks; ++row) {
            const int i = overviewScroll_ + row;
            const int ry = rowY + row * rowH;
            const bool selected = i == selectedTrack_;
            const bool active = hubTrackActive(mini_acid_, i);
            const char synthLabel[] = {GroovePuterUi::projectMuteKey(i), 'S', '-', i == 0 ? 'A' : 'B', 0};
            const int track = GroovePuterUi::projectRowTrack(i);
            const char* label = i < 2 ? synthLabel : i == 2 ? "3DX" : drumVoiceKeyLabel(engine, track - 2);
            if (!active) {
                gfx.setTextColor(style.secondary);
                gfx.drawText(32, ry, "M");
            } else if (isPlaying) {
                gfx.fillRect(33, ry + 2, 4, 4, style.track(track));
            } else {
                gfx.drawRect(33, ry + 2, 4, 4, style.rule);
            }

            const auto mask = hubTrackHits(mini_acid_, i);

            // Levels are scene values, independent of whether this track is muted.
            const float vol = hubTrackVolume(mini_acid_, i);
            const int volPct = (int)(vol * 100.0f + 0.5f);
            char volBuf[8];
            if (i == 2) std::strcpy(volBuf, "--");
            else std::snprintf(volBuf, sizeof(volBuf), "%d%%", volPct);
            TrackRow::draw(gfx, {2, ry, levelRight - 2, rowH},
                           {label, volBuf, selected, true, mask, stepCursor_, active, track}, style);
            if (i == 2) continue;
            const int filled = std::clamp((volPct * meterW + 75) / 150, 0, meterW);
            gfx.fillRect(levelRight - meterW, ry + 9, meterW, 1, style.rule);
            if (filled) gfx.fillRect(levelRight - meterW, ry + 9, filled, 1,
                                     selected ? style.cursor : style.secondary);
        }

        constexpr int gridH = kHubVisibleTracks * rowH - 2;
        if (isPlaying && playingStep >= 0 && playingStep < SEQ_STEPS) {
            gfx.fillRect(stepX(playingStep) - 1, rowY - 3, 1, gridH, style.live);
        }
        drawHubScrollbar(gfx, Layout::CONTENT.w - 4, rowY - 2, gridH,
                         kHubTrackCount, kHubVisibleTracks, overviewScroll_, style.rule, style.ink);

        const bool drum = isDrumTrack(selectedTrack_);
        UI::drawStandardFooter(gfx, "[U/D]TRK [L/R]STEP Fn<>:VOL",
                               drum ? "[X]HIT [A]ACC [ENT]OPEN" : "[ENT]OPEN");
    } else {
        char subTitle[32];
        snprintf(subTitle, sizeof(subTitle), "SEQ:%s",
            selectedTrack_ == 0 ? "303A" : (selectedTrack_ == 1 ? "303B" : "DRUM"));
        drawHeaderBar(gfx, x, y, w, 14, "SEQ HUB", subTitle, isPlaying, bpm, playingStep);
        int contentY = y + 15 + kHubOverviewTopInset;
        int contentH = h - 15 - 12 - kHubOverviewTopInset;
        gfx.fillRect(x, contentY, w, contentH, p.background);

        if (isDrumTrack(selectedTrack_)) {
            drumGrid_->setStyle(GrooveboxStyle::RETRO_CLASSIC);
            drumGrid_->setBoundaries(Rect(0, contentY + 2, 240, contentH - 4));
            drumGrid_->draw(gfx);
            UI::drawStandardFooter(gfx, "[ARWS]GRID [A]ACCENT", "[ESC]BACK [SPACE]PLAY");
        } else {
            int cellW = (w - 20) / 16;
            int cellH = 40;
            int gridX = (w - cellW * 16) / 2;
            int gridY = contentY + (contentH - cellH) / 2;

            const int8_t* notes = mini_acid_.pattern303Steps(selectedTrack_);
            const bool* accents = mini_acid_.pattern303AccentSteps(selectedTrack_);
            const bool* slides = mini_acid_.pattern303SlideSteps(selectedTrack_);
            const SynthPattern* working =
                mini_acid_.currentWorking303Pattern(selectedTrack_);

            for (int s = 0; s < 16; s++) {
                int cx = gridX + s * cellW;
                bool isCursor = (s == stepCursor_ && focus_ == FocusLane::GRID);
                bool isPlay = (s == playingStep && isPlaying);
                const int8_t note = working ? working->steps[s].note : notes[s];
                const bool accent = working ? working->steps[s].accent : accents[s];
                const bool slide = working ? working->steps[s].slide : slides[s];

                IGfxColor bgColor = clean ? p.background : ((s % 4 == 0) ? p.inset : p.panel);
                gfx.fillRect(cx, gridY, cellW - 1, cellH, bgColor);
                gfx.drawRect(cx, gridY, cellW - 1, cellH, p.grid);

                if (clean) {
                    // Focus: inverted cell. Playhead: accent bar in the gap above the cell.
                    if (isCursor) gfx.fillRect(cx, gridY, cellW - 1, cellH, p.focus);
                    if (isPlay) gfx.fillRect(cx, gridY - 2, cellW - 1, 2, p.active);
                } else {
                    if (isCursor) drawGlowBorder(gfx, cx, gridY, cellW - 1, cellH, p.selectBright, 1);
                    if (isPlay) drawGlowBorder(gfx, cx, gridY, cellW - 1, cellH, p.active, 2);
                }

                if (note >= 0) {
                    char n[8]; formatNoteName(note, n, sizeof(n));
                    IGfxColor noteColor = accent ? p.danger : p.accent;
                    if (clean) noteColor = isCursor ? p.invert : (accent ? p.danger : p.text);
                    gfx.setTextColor(noteColor);
                    gfx.drawText(cx + (cellW - textWidth(gfx, n)) / 2, gridY + 10, n);

                    if (slide) drawLED(gfx, cx + cellW / 2 - 1, gridY + cellH - 8, 1, true, clean ? p.text : p.accent2);
                    if (accent) drawLED(gfx, cx + cellW - 5, gridY + cellH - 8, 1, true, p.danger);
                } else {
                    gfx.setTextColor(p.dim);
                    gfx.drawText(cx + (cellW - 4) / 2, gridY + 10, ".");
                }
            }
            // Scanlines disabled: caused flicker on small TFT
            UI::drawStandardFooter(gfx, "[A/Z]NOTE [S/X]OCT [Alt+S]SLD", "[Alt+A]ACC [ESC]BACK");
        }
    }
#else
    drawMinimalStyle(gfx);
#endif
}

void SequencerHubPage::drawAmberStyle(IGfx& gfx) {
#ifdef USE_AMBER_THEME
    const Rect& bounds = getBoundaries();
    int x = bounds.x;
    int y = bounds.y;
    int w = bounds.w;
    int h = bounds.h;

    int playingStep = mini_acid_.currentStep();
    bool isPlaying = mini_acid_.isPlaying();
    int bpm = (int)(mini_acid_.bpm() + 0.5f);

    char subTitle[32];
    if (mode_ == Mode::OVERVIEW) {
        snprintf(subTitle, sizeof(subTitle), "OVERVIEW P%d", mini_acid_.currentPageIndex() + 1);
    } else {
        snprintf(subTitle, sizeof(subTitle), "SEQ:%s P%d",
            selectedTrack_ == 0 ? "303A" : (selectedTrack_ == 1 ? "303B" : "DRUM"),
            mini_acid_.currentPageIndex() + 1);
    }

    AmberWidgets::drawHeaderBar(gfx, x, y, w, 14, "SEQ HUB", subTitle, isPlaying, bpm, playingStep);

    int contentY = y + 15 + kHubOverviewTopInset;
    int contentH = h - 15 - 12 - kHubOverviewTopInset;
    gfx.fillRect(x, contentY, w, contentH, IGfxColor(AmberTheme::BG_DEEP_BLACK));

    if (mode_ == Mode::OVERVIEW) {
        syncOverviewScroll();
        int rowH = 13;
        int spacing = 1;
        int firstTrack = overviewScroll_;
        for (int row = 0; row < kHubVisibleTracks; row++) {
            int i = firstTrack + row;
            if (i >= kHubTrackCount) break;
            int ry = contentY + row * (rowH + spacing);
            if (ry + rowH > contentY + contentH) break;
            bool selected = (i == selectedTrack_);

            uint32_t AmberTrackColor = AmberTheme::NEON_CYAN;
            if (i == 1) AmberTrackColor = AmberTheme::NEON_MAGENTA;
            else if (i >= 2) AmberTrackColor = AmberTheme::NEON_ORANGE;

            float vol = hubTrackVolume(mini_acid_, i);
            float volNorm = vol / 1.2f;
            if (volNorm < 0.0f) volNorm = 0.0f;
            if (volNorm > 1.0f) volNorm = 1.0f;
            int rowW = w - 4;
            int fillW = (int)(rowW * volNorm + 0.5f);

            uint32_t dimTint = ((AmberTrackColor >> 3) & 0x1F1F1F);
            gfx.fillRect(x + 2, ry, rowW, rowH, IGfxColor(AmberTheme::BG_DEEP_BLACK));
            if (fillW > 0) {
                gfx.fillRect(x + 2, ry, fillW, rowH, IGfxColor(dimTint));
                if (fillW < rowW - 1) {
                    gfx.drawLine(x + 2 + fillW, ry, x + 2 + fillW, ry + rowH - 1, IGfxColor(AmberTheme::GRID_MEDIUM));
                }
            }
            if (selected) {
                 AmberWidgets::drawGlowBorder(gfx, x + 2, ry, w - 4, rowH, IGfxColor(AmberTheme::NEON_CYAN), 1);
            }

            char volBuf[8];
            int volPct = (int)(vol * 100.0f + 0.5f);
            if (i == 2) std::strcpy(volBuf, "--");
            else std::snprintf(volBuf, sizeof(volBuf), "%d%%", volPct);
            int volTextW = textWidth(gfx, volBuf);
            gfx.setTextColor(selected ? IGfxColor(AmberTheme::TEXT_PRIMARY) : IGfxColor(AmberTheme::TEXT_DIM));
            gfx.drawText(x + w - volTextW - 6, ry + 1, volBuf);

            char name[16];
            buildHubTrackLabel(i, name, sizeof(name), mini_acid_.currentDrumEngineName());

            if (selected) {
                AmberWidgets::drawGlowText(gfx, x + 6, ry + 1, name, IGfxColor(AmberTheme::FOCUS_GLOW), IGfxColor(AmberTheme::TEXT_PRIMARY));
            } else {
                gfx.setTextColor(IGfxColor(AmberTheme::TEXT_SECONDARY));
                gfx.drawText(x + 6, ry + 1, name);
            }

            int maskX = x + 50;
            int cellW = 10;
            const auto hits = hubTrackHits(mini_acid_, i);
            for (int s = 0; s < 16; s++) {
                const bool hit = hubTrackHitAt(hits, s);

                IGfxColor color = hit ? (selected ? IGfxColor(AmberTrackColor) : IGfxColor(AmberTheme::GRID_MEDIUM)) : IGfxColor(AmberTheme::BG_INSET);
                if (s == playingStep && isPlaying) {
                    color = IGfxColor(AmberTheme::NEON_YELLOW);
                }
                gfx.fillRect(maskX + s * cellW, ry + 2, cellW - 1, rowH - 4, color);

                if (s == playingStep && isPlaying) {
                    float prog = mini_acid_.getStepProgress();
                    int scanX = maskX + s * cellW + (int)(prog * (float)(cellW - 1));
                    gfx.drawLine(scanX, ry + 2, scanX, ry + 2 + rowH - 4 - 1, IGfxColor(AmberTheme::TEXT_PRIMARY));
                }
                IGfxColor border = (s % 4 == 0) ? IGfxColor(AmberTheme::GRID_MEDIUM) : IGfxColor(AmberTheme::GRID_DIM);
                gfx.drawRect(maskX + s * cellW, ry + 2, cellW - 1, rowH - 4, border);
            }

            int gridTotalW = 16 * cellW;
            int volPixelW = (int)(vol * gridTotalW);
            if (volPixelW > gridTotalW) volPixelW = gridTotalW;

            if (volPixelW > 0) {
                gfx.fillRect(maskX, ry + rowH - 2, volPixelW, 2, selected ? IGfxColor(AmberTheme::NEON_CYAN) : IGfxColor(AmberTheme::GRID_DIM));
            }

            if (selected) {
                 drawOverviewCursor(gfx, i, stepCursor_, maskX, ry + 2, cellW, rowH - 4);
            }

            bool active = hubTrackActive(mini_acid_, i);
            AmberWidgets::drawLED(gfx, x + 42, ry + (rowH/2), 2, active && isPlaying, IGfxColor(AmberTrackColor));
        }
        drawHubScrollbar(gfx,
                         x + w - 4,
                         contentY + 1,
                         kHubVisibleTracks * (rowH + spacing) - spacing,
                         kHubTrackCount,
                         kHubVisibleTracks,
                         firstTrack,
                         IGfxColor(AmberTheme::GRID_DIM),
                         IGfxColor(AmberTheme::SELECT_BRIGHT));

        // Removed redundant channel activity bar - LED indicators already show activity

        UI::drawStandardFooter(gfx, "[U/D]TRK [L/R]STEP Fn<>:VOL", "[X]HIT [A]ACC [ENT]OPEN");
    } else {
        if (isDrumTrack(selectedTrack_)) {
            drumGrid_->setStyle(GrooveboxStyle::AMBER);
            drumGrid_->setBoundaries(Rect(0, contentY + 2, 240, contentH - 4));
            drumGrid_->draw(gfx);
            UI::drawStandardFooter(gfx, "[ARWS]GRID [A]ACCENT", "[ESC]BACK [SPACE]PLAY");
        } else {
            int cellW = (w - 20) / 16;
            int cellH = 40;
            int gridX = (w - cellW * 16) / 2;
            int gridY = contentY + (contentH - cellH) / 2;

            const int8_t* notes = mini_acid_.pattern303Steps(selectedTrack_);
            const bool* accents = mini_acid_.pattern303AccentSteps(selectedTrack_);
            const bool* slides = mini_acid_.pattern303SlideSteps(selectedTrack_);
            const SynthPattern* working =
                mini_acid_.currentWorking303Pattern(selectedTrack_);

            for (int s = 0; s < 16; s++) {
                int cx = gridX + s * cellW;
                bool isCursor = (s == stepCursor_ && focus_ == FocusLane::GRID);
                bool isPlay = (s == playingStep && isPlaying);
                const int8_t note = working ? working->steps[s].note : notes[s];
                const bool accent = working ? working->steps[s].accent : accents[s];
                const bool slide = working ? working->steps[s].slide : slides[s];

                IGfxColor bgColor = (s % 4 == 0) ? IGfxColor(AmberTheme::BG_INSET) : IGfxColor(AmberTheme::BG_PANEL);
                gfx.fillRect(cx, gridY, cellW - 1, cellH, bgColor);
                gfx.drawRect(cx, gridY, cellW - 1, cellH, IGfxColor(AmberTheme::GRID_MEDIUM));

                if (isCursor) AmberWidgets::drawGlowBorder(gfx, cx, gridY, cellW - 1, cellH, IGfxColor(AmberTheme::SELECT_BRIGHT), 1);
                if (isPlay) AmberWidgets::drawGlowBorder(gfx, cx, gridY, cellW - 1, cellH, IGfxColor(AmberTheme::STATUS_PLAYING), 2);

                if (note >= 0) {
                    char n[8]; formatNoteName(note, n, sizeof(n));
                    IGfxColor noteColor = accent ? IGfxColor(AmberTheme::NEON_ORANGE) : IGfxColor(AmberTheme::NEON_CYAN);
                    gfx.setTextColor(noteColor);
                    gfx.drawText(cx + (cellW - textWidth(gfx, n)) / 2, gridY + 10, n);

                    if (slide) AmberWidgets::drawLED(gfx, cx + cellW / 2 - 1, gridY + cellH - 8, 1, true, IGfxColor(AmberTheme::NEON_MAGENTA));
                    if (accent) AmberWidgets::drawLED(gfx, cx + cellW - 5, gridY + cellH - 8, 1, true, IGfxColor(AmberTheme::NEON_ORANGE));
                } else {
                    gfx.setTextColor(IGfxColor(AmberTheme::TEXT_DIM));
                    gfx.drawText(cx + (cellW - 4) / 2, gridY + 10, ".");
                }
            }
            UI::drawStandardFooter(gfx, "[A/Z]NOTE [S/X]OCT [Alt+S]SLD", "[Alt+A]ACC [ESC]BACK");
        }
    }
#else
    drawMinimalStyle(gfx);
#endif
}

void SequencerHubPage::drawOverview(IGfx& gfx) {
    char headerBuf[64];
    int swingPct = (int)(mini_acid_.swing() * 100.0f + 0.5f);
    char bankChar = 'A' + (mini_acid_.currentScene() / 16);
    snprintf(headerBuf, sizeof(headerBuf), "SEQUENCER [BANK:%c SW:%d%%]", bankChar, swingPct);

    UI::drawStandardHeader(gfx, mini_acid_, headerBuf);
    UI::drawFeelHeaderHud(gfx, mini_acid_, 166, 9);
    LayoutManager::clearContent(gfx);

    const int startY = LayoutManager::lineY(0) + kHubOverviewTopInset;
    const int rowH = 13;
    syncOverviewScroll();

    for (int row = 0; row < kHubVisibleTracks; row++) {
        int trackIdx = overviewScroll_ + row;
        if (trackIdx >= kHubTrackCount) break;
        drawTrackRow(gfx, trackIdx, startY + row * (rowH + 1), rowH, trackIdx == selectedTrack_);
    }
    drawHubScrollbar(gfx,
                     236,
                     startY,
                     kHubVisibleTracks * (rowH + 1) - 1,
                     kHubTrackCount,
                     kHubVisibleTracks,
                     overviewScroll_,
                     COLOR_GRAY_DARKER,
                     COLOR_ACCENT);

    UI::drawStandardFooter(gfx,
        "[UP/DN]TRK [L/R]STEP [FN<>]VOL",
        "[X]HIT [A]ACC [ENT]OPEN");
}

void SequencerHubPage::drawTrackRow(IGfx& gfx, int trackIdx, int y, int h, bool selected) {
    const int ledX = 50;
    const int maskX = 58;
    const int cellW = 10;
    const int rowW = 236;

    IGfxColor stripEmpty, stripFill;
    if (trackIdx == 0) {
        stripEmpty = IGfxColor(0x0B1A10);
        stripFill  = IGfxColor(0x164028);
    } else if (trackIdx == 1) {
        stripEmpty = IGfxColor(0x0B1220);
        stripFill  = IGfxColor(0x163060);
    } else {
        stripEmpty = IGfxColor(0x1A1410);
        stripFill  = IGfxColor(0x3A2818);
    }

    float vol = hubTrackVolume(mini_acid_, trackIdx);
    float volNorm = vol / 1.2f;
    if (volNorm < 0.0f) volNorm = 0.0f;
    if (volNorm > 1.0f) volNorm = 1.0f;
    int fillW = (int)(rowW * volNorm + 0.5f);

    gfx.fillRect(2, y, rowW, h, stripEmpty);
    if (fillW > 0) {
        gfx.fillRect(2, y, fillW, h, stripFill);
        if (fillW < rowW - 1) {
            gfx.drawLine(2 + fillW, y, 2 + fillW, y + h - 1, COLOR_MUTED);
        }
    }
    if (selected) {
        gfx.drawRect(2, y, rowW, h, COLOR_ACCENT);
    }

    char volBuf[8];
    int volPct = (int)(vol * 100.0f + 0.5f);
    if (trackIdx == 2) std::strcpy(volBuf, "--");
    else std::snprintf(volBuf, sizeof(volBuf), "%d%%", volPct);
    int volTextW = textWidth(gfx, volBuf);
    gfx.setTextColor(selected ? COLOR_WHITE : COLOR_MUTED);
    gfx.drawText(rowW - volTextW, y + 1, volBuf);

    char name[16];
    buildHubTrackLabel(trackIdx, name, sizeof(name), mini_acid_.currentDrumEngineName());

    gfx.setTextColor(selected ? COLOR_WHITE : COLOR_LABEL);
    gfx.drawText(4, y + 1, name);
    bool active = hubTrackActive(mini_acid_, trackIdx);
    IGfxColor ledColor = (trackIdx == 0) ? COLOR_SYNTH_A : (trackIdx == 1 ? COLOR_SYNTH_B : COLOR_WARN);
    gfx.fillRect(ledX, y + 2, 6, 6, (active && mini_acid_.isPlaying()) ? ledColor : COLOR_BLACK);
    gfx.drawRect(ledX, y + 2, 6, 6, COLOR_GRAY);

    bool isSynth = !isDrumTrack(trackIdx);
    int currentStep = mini_acid_.currentStep();

    const auto hits = hubTrackHits(mini_acid_, trackIdx);
    for (int s = 0; s < SEQ_STEPS; s++) {
        const bool hit = hubTrackHitAt(hits, s);

        IGfxColor baseColor = isSynth ? (trackIdx == 0 ? COLOR_SYNTH_A : COLOR_SYNTH_B) : COLOR_TEXT;
        IGfxColor color = hit ? (selected ? baseColor : COLOR_LIGHT_GRAY) : COLOR_DARKER;
        if (s == currentStep && mini_acid_.isPlaying()) color = COLOR_WARN;

        gfx.fillRect(maskX + s * cellW, y + 2, cellW - 1, h - 4, color);

        if (s == currentStep && mini_acid_.isPlaying()) {
            float prog = mini_acid_.getStepProgress();
            int scanX = maskX + s * cellW + (int)(prog * (float)(cellW - 1));
            gfx.drawLine(scanX, y + 2, scanX, y + 2 + h - 4 - 1, COLOR_WHITE);
        }
        IGfxColor border = (s % 4 == 0) ? COLOR_ACCENT : COLOR_GRAY_DARKER;
        gfx.drawRect(maskX + s * cellW, y + 2, cellW - 1, h - 4, border);
    }

    if (selected) {
        int cx = maskX + stepCursor_ * cellW;
        gfx.drawRect(cx, y + 2, cellW - 1, h - 4, COLOR_STEP_SELECTED);
    }
}

void SequencerHubPage::drawOverviewCursor(IGfx& gfx, int trackIdx, int stepIdx, int x, int y, int cellW, int cellH) {
     int cx = x + stepIdx * cellW;
     if (UI::currentStyle == ::VisualStyle::AMBER) {
         AmberWidgets::drawGlowBorder(gfx, cx, y, cellW - 1, cellH, IGfxColor(AmberTheme::SELECT_BRIGHT), 2);
     } else if (UI::currentStyle == ::VisualStyle::RETRO_CLASSIC) {
         RetroWidgets::drawGlowBorder(gfx, cx, y, cellW - 1, cellH, IGfxColor(RetroTheme::SELECT_BRIGHT), 2);
     } else if (UI::currentStyle == ::VisualStyle::MINIMAL) {
         // CLEAN: 2 px text-colour frame; keeps the hit glyph readable inside the cell.
         const UI::ThemePalette p = UI::themePalette();
         gfx.drawRect(cx - 1, y - 1, cellW + 1, cellH + 2, p.text);
     } else {
         gfx.drawRect(cx, y, cellW - 1, cellH, COLOR_STEP_SELECTED);
     }
}

void SequencerHubPage::drawDetail(IGfx& gfx) {
    char title[32];
    std::snprintf(title, sizeof(title), "SEQ DETAIL: %s",
        selectedTrack_ == 0 ? "303 A" : (selectedTrack_ == 1 ? "303 B" : "DRUMS"));

    UI::drawStandardHeader(gfx, mini_acid_, title);
    UI::drawFeelHeaderHud(gfx, mini_acid_, 166, 9);
    LayoutManager::clearContent(gfx);

    if (isDrumTrack(selectedTrack_)) {
        int contentY = LayoutManager::lineY(0);
        drumGrid_->setBoundaries(Rect(0, contentY, 240, 100));
        drumGrid_->draw(gfx);
    } else {
        const int gridY = LayoutManager::lineY(1);
        const int cellW = 14;
        const int gridX = (240 - cellW * SEQ_STEPS) / 2;

        const int8_t* steps = mini_acid_.pattern303Steps(selectedTrack_);
        const bool* accents = mini_acid_.pattern303AccentSteps(selectedTrack_);
        const bool* slides = mini_acid_.pattern303SlideSteps(selectedTrack_);
        const SynthPattern* working =
            mini_acid_.currentWorking303Pattern(selectedTrack_);
        int playingStep = mini_acid_.currentStep();

        for (int s = 0; s < SEQ_STEPS; s++) {
            int x = gridX + s * cellW;
            bool isCurrent = (s == playingStep && mini_acid_.isPlaying());
            bool isCursor = (s == stepCursor_ && focus_ == FocusLane::GRID);
            const int8_t note = working ? working->steps[s].note : steps[s];
            const bool accent = working ? working->steps[s].accent : accents[s];
            const bool slide = working ? working->steps[s].slide : slides[s];

            IGfxColor bgColor = isCurrent ? IGfxColor(0x303000) : (isCursor ? IGfxColor(0x3C3C64) : COLOR_BLACK);
            gfx.fillRect(x, gridY, cellW - 1, 40, bgColor);
            gfx.drawRect(x, gridY, cellW - 1, 40, COLOR_GRAY);

            if (note >= 0) {
                IGfxColor noteColor = selectedTrack_ == 0 ? COLOR_SYNTH_A : COLOR_SYNTH_B;
                gfx.fillRect(x + 2, gridY + 5, cellW - 5, 10, noteColor);
                char n[4]; std::snprintf(n, sizeof(n), "%d", note % 12);
                gfx.setTextColor(COLOR_BLACK);
                gfx.drawText(x + 3, gridY + 6, n);
            }

            if (accent) gfx.fillRect(x + 2, gridY + 20, 4, 4, COLOR_ACCENT);
            if (slide) gfx.fillRect(x + 8, gridY + 20, 4, 4, IGfxColor::Cyan());
        }
    }

    const char* left = "[ESC]  [SPACE] PLAY";
    const char* right = isDrumTrack(selectedTrack_) ? "[A] ACCENT" : "[A] ACC  [S] SLIDE";
    UI::drawStandardFooter(gfx, left, right);
}

bool SequencerHubPage::handleEvent(UIEvent& e) {
    if (e.event_type == GROOVEPUTER_MOUSE_DOWN) {
        if (mode_ == Mode::DETAIL && isDrumTrack(selectedTrack_)) {
            return drumGrid_->handleEvent(e);
        }
        return false;
    }

    if (e.event_type != GROOVEPUTER_KEY_DOWN) return false;

    if (UIInput::seqtrakShortcut(e)) {
        using namespace GroovePuterUi;
        if (e.repeat) return true;
        const bool detail = mode_ == Mode::DETAIL;
        const int track = isDrumTrack(selectedTrack_)
            ? 2 + (detail ? voiceCursor_ : getDrumVoiceIndex(selectedTrack_))
            : projectRowTrack(selectedTrack_);
        const auto view = !detail ? EditorView::Hub :
            isDrumTrack(selectedTrack_) ? EditorView::Drums : EditorView::Roll;
        return ExternalDeviceStudio::openLinked(mini_acid_, audio_guard_,
            EditorOrigin::atStep(track, detail ? stepCursor_ : -1, view));
    }
    if (mode_ == Mode::DETAIL && UIInput::isBack(e)) {
        mode_ = Mode::OVERVIEW;
        return true;
    }

    if (UIInput::isGlobalNav(e)) return false;

    if (handleModeSwitch(e)) return true;
    // DX has its own bank. Keep unrelated quick edits out of A/B and drums.
    if (selectedTrack_ == 2 && e.key != ' ') {
        const bool plain = !e.alt && !e.meta && !e.ctrl;
        const char lower = asciiLower(e.key);
        int pattern = qwertyToPatternIndex(lower);
        if (pattern < 0) pattern = scancodeToPatternIndex(e.scancode);
        const bool cycleBank = plain && (lower == 'b' || e.scancode == GROOVEPUTER_B);
        const bool setBank = e.ctrl && !e.meta && !e.alt && (e.key == '1' || e.key == '2');
        if (!cycleBank && !setBank && !(plain && pattern >= 0)) return handleNavigation(e);
        if (e.repeat) return true;
        const int current = mini_acid_.sceneManager().currentScene().dx.selected;
        int bank = songPatternBank(current);
        if (cycleBank || setBank) {
            bank = setBank ? e.key - '1' : (bank + 1) % kBankCount;
            pattern = songPatternIndexInBank(current);
        }
        const int slot = songPatternFromBank(bank, pattern);
        if (slot != current) {
            withAudioGuard([&] { GroovePuterUi::selectDxSlot(mini_acid_, slot); });
        }
        char msg[24];
        std::snprintf(msg, sizeof(msg), mini_acid_.songModeEnabled() ? "DX EDIT %c%d  SONG" : "DX %c%d",
                      'A' + bank, pattern + 1);
        UI::showToast(msg, 800);
        return true;
    }
    // B: switch the bank of the selected track (303 A/B or drums), from the hub.
    if (!e.alt && !e.ctrl && !e.meta && !mini_acid_.songModeEnabled() &&
        ((e.key == 'b' || e.key == 'B') || e.scancode == GROOVEPUTER_B)) {
        if (isDrumTrack(selectedTrack_)) {
            const int next = (mini_acid_.currentDrumBankIndex() + 1) % kBankCount;
            withAudioGuard([&]() { mini_acid_.setDrumBankIndex(next); });
            char msg[12];
            std::snprintf(msg, sizeof(msg), "BANK %c", 'A' + next);
            UI::showToast(msg, 800);
        } else {
            const int next = (mini_acid_.current303BankIndex(selectedTrack_) + 1) % kBankCount;
            if (mini_acid_.hasUnsavedWorkingMelody(selectedTrack_)) {
                UI::showToast("ALT+ENTER SAVE", 1200);
            } else {
                withAudioGuard([&]() { mini_acid_.tryManual303BankSwitch(selectedTrack_, next); });
                char msg[12];
                std::snprintf(msg, sizeof(msg), "BANK %c", 'A' + next);
                UI::showToast(msg, 800);
            }
        }
        return true;
    }
    if (synthStepsReadOnly()) {
        const char k = e.key;
        const char lowerKey = static_cast<char>(std::tolower(static_cast<unsigned char>(k)));
        const bool backspace = k == '\b' || k == 0x7F;
        const bool detailEdit = mode_ == Mode::DETAIL && !e.ctrl && !e.meta &&
            (lowerKey == 'a' || lowerKey == 'z' || lowerKey == 's' || lowerKey == 'x' ||
             k == '\n' || k == '\r');
        if (backspace || detailEdit) {
            UI::showToast("MELODY PLAYS: STEPS READ-ONLY", 1000);
            return true;
        }
    }
    if (handleQuickKeys(e)) return true;
    if (handleVolumeInput(e)) return true;
    if (handleNavigation(e)) return true;
    if (handleGridEdit(e)) return true;

    return false;
}

bool SequencerHubPage::handleModeSwitch(UIEvent& e) {
    if (e.key == '\n' || e.key == '\r') {
        if (mode_ == Mode::OVERVIEW) {
            if (selectedTrack_ == 0) {
                requestPageTransition(1, stepCursor_);
                return true;
            } else if (selectedTrack_ == 1) {
                requestPageTransition(2, stepCursor_);
                return true;
            } else if (selectedTrack_ == 2) {
                requestPageTransition(WorkflowPages::kDx, 0);
                return true;
            } else {
                int voiceIndex = getDrumVoiceIndex(selectedTrack_);
                int context = (voiceIndex << 8) | stepCursor_;
                requestPageTransition(WorkflowPages::kDrums, context);
                return true;
            }
        }
        return false;
    }

    if (e.key == 0x1B || e.key == 0x08) {
        if (mode_ == Mode::DETAIL) {
            mode_ = Mode::OVERVIEW;
            return true;
        }
        return false;
    }

    return false;
}

bool SequencerHubPage::handleQuickKeys(UIEvent& e) {
    char lower = std::tolower(e.key);

    const bool clearStep = !e.alt && (e.key == '\b' || e.key == 0x7F);
    const bool quickEdit = !e.alt && !e.ctrl && !e.meta && (lower == 'x' || lower == 'a');
    if (selectedTrack_ == 3 + GroovePuterUi::kPerc1Lane && (clearStep || quickEdit) &&
        GroovePuterUi::drumLayered(mini_acid_.sceneManager().getCurrentDrumPattern(), stepCursor_)) {
        UI::showToast("TWO HITS: ENTER DRUMS", 1100);
        return true;
    }

    if (mode_ == Mode::OVERVIEW && !e.alt && !e.ctrl && !e.meta && isDrumTrack(selectedTrack_)) {
        if (lower == 'x') {
            const int voice = getDrumVoiceIndex(selectedTrack_);
            withAudioGuard([&]() {
                mini_acid_.toggleDrumStep(voice, stepCursor_);
                // A legacy Rim-only hit has no stored preference. A second X
                // should bring back that timbre, including its step settings.
                if (voice == 6) mini_acid_.sceneManager().editCurrentDrumPattern()
                    .voices[4].steps[stepCursor_].setPrefersRim(true);
            });
            return true;
        }
        if (lower == 'a') {
            const int voice = getDrumVoiceIndex(selectedTrack_);
            const DrumStep& current =
                mini_acid_.sceneManager().getCurrentDrumPattern()
                    .voices[voice].steps[stepCursor_];
            if (!current.hit) {
                UI::showToast("ACCENT: ADD HIT", 900);
                return true;
            }
            const bool nextAccent = !current.accent;
            withAudioGuard([&]() {
                mini_acid_.setDrumAccentStep(voice, stepCursor_, nextAccent);
            });
            return true;
        }
    }

    if (e.key == '\b' || e.key == 0x7F) {
        if (e.alt) {
            withAudioGuard([&]() {
                if (isDrumTrack(selectedTrack_)) {
                    const int lane = selectedTrack_ - 3;
                    for (int voice = 0; voice < NUM_DRUM_VOICES; ++voice) {
                        if (GroovePuterUi::drumVoiceLane(voice) != lane) continue;
                        for (int i = 0; i < SEQ_STEPS; ++i)
                            mini_acid_.sceneManager().setDrumStep(voice, i, false, false);
                    }
                } else {
                    for (int i = 0; i < SEQ_STEPS; ++i) {
                        mini_acid_.clear303Step(i, selectedTrack_);
                    }
                }
            });
            UI::showToast("Track Cleared");
            return true;
        } else {
            withAudioGuard([&]() {
                if (isDrumTrack(selectedTrack_)) {
                    int voice = getDrumVoiceIndex(selectedTrack_);
                    mini_acid_.sceneManager().setDrumStep(voice, stepCursor_, false, false);
                    if (voice == 6) mini_acid_.sceneManager().editCurrentDrumPattern()
                        .voices[4].steps[stepCursor_].setPrefersRim(true);
                } else {
                    mini_acid_.clear303Step(stepCursor_, selectedTrack_);
                }
            });
            return true;
        }
    }

    if (e.key == ' ') {
        if (GroovePuterMidi::externalClockOwnsTransport()) {
            UI::showToast(GroovePuterMidi::toggleFollowOutputMute(), 900);
            return true;
        }
        withAudioGuard([&]() {
            if (mini_acid_.isPlaying()) mini_acid_.stop();
            else mini_acid_.start();
        });
        return true;
    }

    if (e.ctrl && !e.alt && e.key >= '1' && e.key <= '2') {
        int bankIdx = e.key - '1';
        withAudioGuard([&]() {
            if (isDrumTrack(selectedTrack_)) {
                mini_acid_.setDrumBankIndex(bankIdx);
            } else {
                mini_acid_.tryManual303BankSwitch(selectedTrack_, bankIdx);
            }
        });
        UI::showToast(bankIdx == 0 ? "Bank: A" : "Bank: B", 800);
        return true;
    }

    if (!e.ctrl && !e.alt && !e.meta) {
        int patIdx = qwertyToPatternIndex(lower);
        if (patIdx >= 0) {
            withAudioGuard([&]() {
                if (isDrumTrack(selectedTrack_)) {
                    mini_acid_.setDrumPatternIndex(patIdx);
                } else {
                    mini_acid_.tryManual303TargetSwitch(selectedTrack_, patIdx);
                }
            });
            char buf[32];
            std::snprintf(buf, sizeof(buf), "Track %d -> Pat %d", selectedTrack_ + 1, patIdx + 1);
            UI::showToast(buf, 800);
            return true;
        }
    }

    if (lower == 'c' && e.ctrl) {
        UIEvent app_evt{};
        app_evt.event_type = GROOVEPUTER_APPLICATION_EVENT;
        app_evt.app_event_type = GROOVEPUTER_APP_EVENT_COPY;
        return handleAppEvent(app_evt);
    }
    if (lower == 'v' && e.ctrl) {
        UIEvent app_evt{};
        app_evt.event_type = GROOVEPUTER_APPLICATION_EVENT;
        app_evt.app_event_type = GROOVEPUTER_APP_EVENT_PASTE;
        return handleAppEvent(app_evt);
    }

    return false;
}

bool SequencerHubPage::handleAppEvent(const UIEvent& e) {
    if (e.event_type != GROOVEPUTER_APPLICATION_EVENT) return false;

    if (e.app_event_type == GROOVEPUTER_APP_EVENT_COPY) {
        if (isDrumTrack(selectedTrack_)) {
            const auto& current = mini_acid_.sceneManager().getCurrentDrumPattern();
            std::memcpy(g_drum_pattern_clipboard.pattern.voices, current.voices, sizeof(current.voices));
            g_drum_pattern_clipboard.has_pattern = true;
        } else {
            int patIdx = mini_acid_.current303PatternIndex(selectedTrack_);
            const SynthPattern& source = mini_acid_.sceneManager().getSynthPattern(selectedTrack_, patIdx);
            g_pattern_clipboard.pattern = source;
            g_pattern_clipboard.has_pattern = true;
            SharedMelodyBarClipboard::clear(SharedMelodyBarClipboard::Kind::Pattern);
        }
        return true;
    }

    if (e.app_event_type == GROOVEPUTER_APP_EVENT_PASTE) {
        if (isDrumTrack(selectedTrack_)) {
            if (!g_drum_pattern_clipboard.has_pattern) return false;
            const DrumPatternSet& src = g_drum_pattern_clipboard.pattern;
            withAudioGuard([&]() {
                GroovePuterUi::pasteDrumSteps(mini_acid_.sceneManager().editCurrentDrumPattern(), src);
            });
        } else {
            if (synthStepsReadOnly()) {
                UI::showToast("MELODY PLAYS: STEPS READ-ONLY", 1000);
                return true;
            }
            if (!SharedMelodyBarClipboard::holdsSteps() || !g_pattern_clipboard.has_pattern) {
                UI::showToast("COPY A FULL STEPS SLOT", 1000);
                return true;
            }
            const SynthPattern& src = g_pattern_clipboard.pattern;
            withAudioGuard([&]() {
                mini_acid_.sceneManager().editCurrentSynthPattern(selectedTrack_) = src;
            });
        }
        return true;
    }

    return false;
}

bool SequencerHubPage::handleVolumeInput(UIEvent& e) {
    if (mode_ != Mode::OVERVIEW) return false;

    const bool modified = e.alt || e.ctrl || e.meta;
    const bool up = modified ? UIInput::isRight(e) : e.key == '=' || e.key == '+';
    const bool down = modified ? UIInput::isLeft(e) : e.key == '-' || e.key == '_';
    if (!up && !down) return false;

    const int track = GroovePuterUi::projectRowTrack(selectedTrack_);
    if (track == GroovePuterUi::kDxMuteTrack) return false;
    const float delta = (down ? -1.0f : 1.0f) * (e.ctrl ? 0.10f : 0.05f);
    const auto adjust = [&](int id) {
        const auto voice = static_cast<VoiceId>(id);
        const float vol = std::clamp(mini_acid_.getTrackVolume(voice) + delta, 0.0f, 1.2f);
        mini_acid_.setTrackVolume(voice, vol);
    };
    withAudioGuard([&]() {
        adjust(track);
        if (track == GroovePuterUi::kPerc1Track) adjust(GroovePuterUi::kRimTrack);
    });
    char label[12], toast[32];
    buildHubTrackLabel(selectedTrack_, label, sizeof(label), mini_acid_.currentDrumEngineName());
    const float vol = hubTrackVolume(mini_acid_, selectedTrack_);
    std::snprintf(toast, sizeof(toast), "%s VOL %d%%", label, int(vol * 100.0f + 0.5f));
    UI::showToast(toast, 700);
    return true;
}

bool SequencerHubPage::handleNavigation(UIEvent& e) {
    auto isNavKey = [](const UIEvent& ev) {
        return UIInput::isUp(ev) || UIInput::isDown(ev) || UIInput::isLeft(ev) || UIInput::isRight(ev);
    };

    if (!isNavKey(e)) return false;

    if (mode_ == Mode::OVERVIEW) {
        if (UIInput::isUp(e)) {
            selectedTrack_ = (selectedTrack_ - 1 + kHubTrackCount) % kHubTrackCount;
            syncOverviewScroll();
            return true;
        }
        if (UIInput::isDown(e)) {
            selectedTrack_ = (selectedTrack_ + 1) % kHubTrackCount;
            syncOverviewScroll();
            return true;
        }

        if (UIInput::isLeft(e)) {
            stepCursor_ = (stepCursor_ - 1 + SEQ_STEPS) % SEQ_STEPS;
            return true;
        }
        if (UIInput::isRight(e)) {
            stepCursor_ = (stepCursor_ + 1) % SEQ_STEPS;
            return true;
        }
    } else {
        if (isDrumTrack(selectedTrack_)) {
            return drumGrid_->handleEvent(e);
        }
        if (UIInput::isLeft(e)) {
            stepCursor_ = (stepCursor_ - 1 + SEQ_STEPS) % SEQ_STEPS;
            return true;
        }
        if (UIInput::isRight(e)) {
            stepCursor_ = (stepCursor_ + 1) % SEQ_STEPS;
            return true;
        }
    }
    return false;
}

void SequencerHubPage::syncOverviewScroll() {
    if (selectedTrack_ < 0) selectedTrack_ = 0;
    if (selectedTrack_ >= kHubTrackCount) selectedTrack_ = kHubTrackCount - 1;

    int maxScroll = kHubTrackCount - kHubVisibleTracks;
    if (maxScroll < 0) maxScroll = 0;
    if (overviewScroll_ < 0) overviewScroll_ = 0;
    if (overviewScroll_ > maxScroll) overviewScroll_ = maxScroll;

    if (selectedTrack_ < overviewScroll_) {
        overviewScroll_ = selectedTrack_;
    } else if (selectedTrack_ >= overviewScroll_ + kHubVisibleTracks) {
        overviewScroll_ = selectedTrack_ - kHubVisibleTracks + 1;
    }

    if (overviewScroll_ < 0) overviewScroll_ = 0;
    if (overviewScroll_ > maxScroll) overviewScroll_ = maxScroll;
}

bool SequencerHubPage::synthStepsReadOnly() {
    return selectedTrack_ < 2 &&
           mini_acid_.currentSequencedSource(selectedTrack_) ==
               MiniAcid::SequencedSource::Phrase;
}

bool SequencerHubPage::handleGridEdit(UIEvent& e) {
    if (mode_ != Mode::DETAIL || focus_ != FocusLane::GRID) return false;

    char key = e.key;
    char lower = std::tolower(key);

    if (key == '\n' || key == '\r' || lower == 'x') {
        withAudioGuard([&]() {
            if (isDrumTrack(selectedTrack_)) {
                mini_acid_.toggleDrumStep(voiceCursor_, stepCursor_);
            } else {
                const SynthPattern* working =
                    mini_acid_.currentWorking303Pattern(selectedTrack_);
                const int8_t* steps = mini_acid_.pattern303Steps(selectedTrack_);
                const int8_t note =
                    working ? working->steps[stepCursor_].note : steps[stepCursor_];
                if (note >= 0) {
                    mini_acid_.clear303StepNote(selectedTrack_, stepCursor_);
                } else {
                    mini_acid_.adjustWorking303StepNote(selectedTrack_, stepCursor_, 1);
                }
            }
        });
        return true;
    }

    if (lower == 'a' && isDrumTrack(selectedTrack_)) {
        const DrumStep& current =
            mini_acid_.sceneManager().getCurrentDrumPattern()
                .voices[voiceCursor_].steps[stepCursor_];
        if (!current.hit) {
            UI::showToast("ACCENT: ADD HIT", 900);
            return true;
        }
        const bool nextAccent = !current.accent;
        withAudioGuard([&]() {
            mini_acid_.setDrumAccentStep(
                voiceCursor_, stepCursor_, nextAccent);
        });
        return true;
    }

    if (!isDrumTrack(selectedTrack_)) {
        if (lower == 'a') {
            if (e.alt) {
                 withAudioGuard([&]() { mini_acid_.toggle303AccentStep(selectedTrack_, stepCursor_); });
            } else {
                 withAudioGuard([&]() { mini_acid_.adjustWorking303StepNote(selectedTrack_, stepCursor_, 1); });
            }
            return true;
        }
        if (lower == 'z') {
            withAudioGuard([&]() {
                mini_acid_.adjustWorking303StepNote(selectedTrack_, stepCursor_, -1);
            });
            return true;
        }

        if (lower == 's') {
            if (e.alt) {
                 withAudioGuard([&]() { mini_acid_.toggle303SlideStep(selectedTrack_, stepCursor_); });
            } else {
                 withAudioGuard([&]() { mini_acid_.adjust303StepOctave(selectedTrack_, stepCursor_, 1); });
            }
            return true;
        }
        if (lower == 'x') {
            focus_ = FocusLane::GRID;
             withAudioGuard([&]() { mini_acid_.adjust303StepOctave(selectedTrack_, stepCursor_, -1); });
            return true;
        }
    }

    return false;
}
