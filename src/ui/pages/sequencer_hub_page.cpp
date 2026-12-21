#include "sequencer_hub_page.h"
#include "src/midi/transport_clock_runtime.h"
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
#include "../../debug_log.h"
#include "../key_normalize.h"

namespace {
constexpr int kHubTrackCount = 10;    // 303A, 303B, D1..D8
constexpr int kHubVisibleTracks = 6;  // 303A, 303B, D1..D4 on one screen
constexpr int kHubOverviewTopInset = 8;

const char* kDrumLaneShort[8] = {"BD", "SD", "CH", "OH", "MT", "HT", "RM", "CP"};

inline bool isSp12Engine(MiniAcid& mini_acid) {
    return mini_acid.currentDrumEngineName() == "SP12";
}

inline void buildHubTrackLabel(int trackIdx, char* out, size_t outSize, bool sp12Swap90 = false) {
    if (!out || outSize == 0) return;
    int keyNum = (trackIdx + 1) % 10;
    if (trackIdx == 0) {
        std::snprintf(out, outSize, "%d|A", keyNum);
    } else if (trackIdx == 1) {
        std::snprintf(out, outSize, "%d|B", keyNum);
    } else {
        int drumVoice = trackIdx - 2;
        if (drumVoice < 0) drumVoice = 0;
        if (drumVoice > 7) drumVoice = 7;
        if (sp12Swap90) {
            if (drumVoice == 6) drumVoice = 7;
            else if (drumVoice == 7) drumVoice = 6;
        }
        std::snprintf(out, outSize, "%d|%s", keyNum, kDrumLaneShort[drumVoice]);
    }
}

inline bool hubTrackHitAt(MiniAcid& mini_acid, int trackIdx, int step) {
    if (trackIdx < 2) {
        if (const SynthPattern* working =
                mini_acid.currentWorking303Pattern(trackIdx)) {
            return working->steps[step].note >= 0;
        }
        return mini_acid.pattern303Steps(trackIdx)[step] >= 0;
    }
    int voice = trackIdx - 2;
    switch (voice) {
        case 0: return mini_acid.patternKickSteps()[step] > 0;
        case 1: return mini_acid.patternSnareSteps()[step] > 0;
        case 2: return mini_acid.patternHatSteps()[step] > 0;
        case 3: return mini_acid.patternOpenHatSteps()[step] > 0;
        case 4: return mini_acid.patternMidTomSteps()[step] > 0;
        case 5: return mini_acid.patternHighTomSteps()[step] > 0;
        case 6: return mini_acid.patternRimSteps()[step];
        case 7: return mini_acid.patternClapSteps()[step];
        default: return false;
    }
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
        else {
            static char drumName[8];
            snprintf(drumName, sizeof(drumName), "D%d", selectedTrack_ - 1);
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

            float vol = mini_acid_.getTrackVolume((VoiceId)track_idx);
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
            buildHubTrackLabel(track_idx, label, sizeof(label), isSp12Engine(mini_acid_));

            gfx.setTextColor(selected ? TE_WHITE : TE_DIM);
            gfx.drawText(x + 4, ry + 2, label);

            bool active = mini_acid_.isTrackActive(track_idx);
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

            for (int s = 0; s < 16; s++) {
                int cx = grid_x + s * cell_w;
                bool hit = hubTrackHitAt(mini_acid_, track_idx, s);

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
            std::snprintf(volBuf, sizeof(volBuf), "%d", volPct);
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

    char subTitle[32];
    if (mode_ == Mode::OVERVIEW) {
        snprintf(subTitle, sizeof(subTitle), "OVERVIEW");
    } else {
        snprintf(subTitle, sizeof(subTitle), "SEQ:%s",
            selectedTrack_ == 0 ? "303A" : (selectedTrack_ == 1 ? "303B" : "DRUM"));
    }

    drawHeaderBar(gfx, x, y, w, 14, "SEQ HUB", subTitle, isPlaying, bpm, playingStep);

    int contentY = y + 15 + kHubOverviewTopInset;
    int contentH = h - 15 - 12 - kHubOverviewTopInset;
    gfx.fillRect(x, contentY, w, contentH, p.background);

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

            uint32_t trackColor = NEON_ORANGE;
            if (i == 0) trackColor = NEON_CYAN;
            else if (i == 1) trackColor = NEON_MAGENTA;
            // Track identity: CYBER hue per track; CLEAN uses text (identity by label and row).
            const IGfxColor trackIG = clean ? p.text : (i == 0 ? p.accent : (i == 1 ? p.accent2 : p.danger));

            float vol = mini_acid_.getTrackVolume((VoiceId)i);
            float volNorm = vol / 1.2f;
            if (volNorm < 0.0f) volNorm = 0.0f;
            if (volNorm > 1.0f) volNorm = 1.0f;
            int rowW = w - 4;
            int fillW = (int)(rowW * volNorm + 0.5f);

            uint32_t dimTint = ((trackColor >> 3) & 0x1F1F1F);
            gfx.fillRect(x + 2, ry, rowW, rowH, p.background);
            if (fillW > 0) {
                gfx.fillRect(x + 2, ry, fillW, rowH, clean ? p.gridDim : IGfxColor(dimTint));
                if (fillW < rowW - 1) {
                    gfx.drawLine(x + 2 + fillW, ry, x + 2 + fillW, ry + rowH - 1, p.grid);
                }
            }
            if (selected && clean) {
                gfx.drawRect(x + 2, ry, w - 4, rowH, p.text);
            } else if (selected) {
                 drawGlowBorder(gfx, x + 2, ry, w - 4, rowH, trackIG, 1);
            }

            char volBuf[8];
            int volPct = (int)(vol * 100.0f + 0.5f);
            std::snprintf(volBuf, sizeof(volBuf), "%d%%", volPct);
            int volTextW = textWidth(gfx, volBuf);
            gfx.setTextColor(selected ? p.text : p.dim);
            gfx.drawText(x + w - volTextW - 6, ry + 1, volBuf);

            char name[16];
            buildHubTrackLabel(i, name, sizeof(name), isSp12Engine(mini_acid_));

            if (selected && clean) {
                // Selected track: inverted label block.
                const int labelW = textWidth(gfx, name) + 4;
                gfx.fillRect(x + 4, ry + 1, labelW, rowH - 2, p.focus);
                gfx.setTextColor(p.invert);
                gfx.drawText(x + 6, ry + 1, name);
            } else if (selected) {
                drawGlowText(gfx, x + 6, ry + 1, name, p.glow, p.text);
            } else {
                gfx.setTextColor(p.secondary);
                gfx.drawText(x + 6, ry + 1, name);
            }

            int maskX = x + 50;
            int cellW = 10;
            for (int s = 0; s < 16; s++) {
                bool hit = hubTrackHitAt(mini_acid_, i, s);
                IGfxColor color = hit ? (selected ? trackIG : p.grid) : p.inset;
                gfx.fillRect(maskX + s * cellW, ry + 2, cellW - 1, rowH - 4, color);
                IGfxColor border = (s % 4 == 0) ? p.grid : p.gridDim;
                gfx.drawRect(maskX + s * cellW, ry + 2, cellW - 1, rowH - 4, border);
            }

            int gridTotalW = 16 * cellW;
            int volPixelW = (int)(vol * gridTotalW);
            if (volPixelW > gridTotalW) volPixelW = gridTotalW;
            if (volPixelW > 0) {
                gfx.fillRect(maskX, ry + rowH - 2, volPixelW, 2, selected ? trackIG : p.grid);
            }

            if (selected) {
                 drawOverviewCursor(gfx, i, stepCursor_, maskX, ry + 2, cellW, rowH - 4);
            }

            bool active = mini_acid_.isTrackActive(i);
            RetroWidgets::drawLED(gfx, x + 42, ry + (rowH/2), 2, active && isPlaying, trackIG);
        }
        drawHubScrollbar(gfx,
                         x + w - 4,
                         contentY + 1,
                         kHubVisibleTracks * (rowH + spacing) - spacing,
                         kHubTrackCount,
                         kHubVisibleTracks,
                         firstTrack,
                         p.gridDim,
                         p.selectBright);

        // Removed redundant channel activity bar - LED indicators already show activity

        // Scanlines disabled: caused flicker on small TFT
        UI::drawStandardFooter(gfx, "[U/D]TRK [L/R]STEP Fn<>:VOL", "[X]HIT [A]ACC [ENT]OPEN");
    } else {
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

            float vol = mini_acid_.getTrackVolume((VoiceId)i);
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
            std::snprintf(volBuf, sizeof(volBuf), "%d%%", volPct);
            int volTextW = textWidth(gfx, volBuf);
            gfx.setTextColor(selected ? IGfxColor(AmberTheme::TEXT_PRIMARY) : IGfxColor(AmberTheme::TEXT_DIM));
            gfx.drawText(x + w - volTextW - 6, ry + 1, volBuf);

            char name[16];
            buildHubTrackLabel(i, name, sizeof(name), isSp12Engine(mini_acid_));

            if (selected) {
                AmberWidgets::drawGlowText(gfx, x + 6, ry + 1, name, IGfxColor(AmberTheme::FOCUS_GLOW), IGfxColor(AmberTheme::TEXT_PRIMARY));
            } else {
                gfx.setTextColor(IGfxColor(AmberTheme::TEXT_SECONDARY));
                gfx.drawText(x + 6, ry + 1, name);
            }

            int maskX = x + 50;
            int cellW = 10;
            for (int s = 0; s < 16; s++) {
                bool hit = hubTrackHitAt(mini_acid_, i, s);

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

            bool active = mini_acid_.isTrackActive(i);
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

    float vol = mini_acid_.getTrackVolume((VoiceId)trackIdx);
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
    std::snprintf(volBuf, sizeof(volBuf), "%d%%", volPct);
    int volTextW = textWidth(gfx, volBuf);
    gfx.setTextColor(selected ? COLOR_WHITE : COLOR_MUTED);
    gfx.drawText(rowW - volTextW, y + 1, volBuf);

    char name[16];
    buildHubTrackLabel(trackIdx, name, sizeof(name), isSp12Engine(mini_acid_));

    gfx.setTextColor(selected ? COLOR_WHITE : COLOR_LABEL);
    gfx.drawText(4, y + 1, name);
    bool active = mini_acid_.isTrackActive(trackIdx);
    IGfxColor ledColor = (trackIdx == 0) ? COLOR_SYNTH_A : (trackIdx == 1 ? COLOR_SYNTH_B : COLOR_WARN);
    gfx.fillRect(ledX, y + 2, 6, 6, (active && mini_acid_.isPlaying()) ? ledColor : COLOR_BLACK);
    gfx.drawRect(ledX, y + 2, 6, 6, COLOR_GRAY);

    bool isSynth = !isDrumTrack(trackIdx);
    int currentStep = mini_acid_.currentStep();

    for (int s = 0; s < SEQ_STEPS; s++) {
        bool hit = hubTrackHitAt(mini_acid_, trackIdx, s);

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
        const int track = detail && isDrumTrack(selectedTrack_) ? 2 + voiceCursor_ : selectedTrack_;
        const auto view = !detail ? EditorView::Hub :
            isDrumTrack(track) ? EditorView::Drums : EditorView::Roll;
        return ExternalDeviceStudio::openLinked(mini_acid_, audio_guard_,
            EditorOrigin::atStep(track, detail ? stepCursor_ : -1, view));
    }
    if (mode_ == Mode::DETAIL && UIInput::isBack(e)) {
        mode_ = Mode::OVERVIEW;
        return true;
    }

    if (UIInput::isGlobalNav(e)) return false;

    if (handleModeSwitch(e)) return true;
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
            } else {
                int voiceIndex = getDrumVoiceIndex(selectedTrack_);
                int context = (voiceIndex << 8) | stepCursor_;
                requestPageTransition(5, context);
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

    if (mode_ == Mode::OVERVIEW && !e.alt && !e.ctrl && !e.meta && isDrumTrack(selectedTrack_)) {
        if (lower == 'x') {
            int voice = getDrumVoiceIndex(selectedTrack_);
            withAudioGuard([&]() { mini_acid_.toggleDrumStep(voice, stepCursor_); });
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
                    int voice = getDrumVoiceIndex(selectedTrack_);
                    for (int i = 0; i < SEQ_STEPS; ++i) {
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
            const bool* hits[NUM_DRUM_VOICES] = {
                mini_acid_.patternKickSteps(), mini_acid_.patternSnareSteps(),
                mini_acid_.patternHatSteps(), mini_acid_.patternOpenHatSteps(),
                mini_acid_.patternMidTomSteps(), mini_acid_.patternHighTomSteps(),
                mini_acid_.patternRimSteps(), mini_acid_.patternClapSteps()
            };
            const bool* accents[NUM_DRUM_VOICES] = {
                mini_acid_.patternKickAccentSteps(), mini_acid_.patternSnareAccentSteps(),
                mini_acid_.patternHatAccentSteps(), mini_acid_.patternOpenHatAccentSteps(),
                mini_acid_.patternMidTomAccentSteps(), mini_acid_.patternHighTomAccentSteps(),
                mini_acid_.patternRimAccentSteps(), mini_acid_.patternClapAccentSteps()
            };
            for (int v = 0; v < NUM_DRUM_VOICES; ++v) {
                for (int i = 0; i < SEQ_STEPS; ++i) {
                    g_drum_pattern_clipboard.pattern.voices[v].steps[i].hit = hits[v][i];
                    g_drum_pattern_clipboard.pattern.voices[v].steps[i].accent = accents[v][i];
                }
            }
            g_drum_pattern_clipboard.has_pattern = true;
        } else {
            int patIdx = mini_acid_.current303PatternIndex(selectedTrack_);
            const SynthPattern& source = mini_acid_.sceneManager().getSynthPattern(selectedTrack_, patIdx);
            g_pattern_clipboard.pattern = source;
            g_pattern_clipboard.has_pattern = true;
        }
        return true;
    }

    if (e.app_event_type == GROOVEPUTER_APP_EVENT_PASTE) {
        if (isDrumTrack(selectedTrack_)) {
            if (!g_drum_pattern_clipboard.has_pattern) return false;
            const DrumPatternSet& src = g_drum_pattern_clipboard.pattern;
            withAudioGuard([&]() {
                for (int v = 0; v < NUM_DRUM_VOICES; ++v) {
                    for (int i = 0; i < SEQ_STEPS; ++i) {
                         mini_acid_.sceneManager().setDrumStep(v, i, src.voices[v].steps[i].hit, src.voices[v].steps[i].accent);
                    }
                }
            });
        } else {
            if (synthStepsReadOnly()) {
                UI::showToast("MELODY PLAYS: STEPS READ-ONLY", 1000);
                return true;
            }
            if (!g_pattern_clipboard.has_pattern) return false;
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

    bool isVolUp = (e.key == '=' || e.key == '+') ||
                   (e.ctrl && (e.key == '=' || e.key == '+')) ||
                   ((e.alt || e.ctrl || e.meta) && UIInput::isRight(e));
    bool isVolDn = (e.key == '-' || e.key == '_') ||
                   (e.ctrl && (e.key == '-' || e.key == '_')) ||
                   ((e.alt || e.ctrl || e.meta) && UIInput::isLeft(e));

    if (isVolUp || isVolDn) {
        float vol = mini_acid_.getTrackVolume((VoiceId)selectedTrack_);
        float step = e.ctrl ? 0.10f : 0.05f;
        if (isVolDn) {
            vol -= step;
            if (vol < 0.0f) vol = 0.0f;
            withAudioGuard([&]() { mini_acid_.setTrackVolume((VoiceId)selectedTrack_, vol); });
            char label[12];
            buildHubTrackLabel(selectedTrack_, label, sizeof(label), isSp12Engine(mini_acid_));
            char toast[32];
            std::snprintf(toast, sizeof(toast), "%s VOL %d%%", label, (int)(vol * 100.0f + 0.5f));
            UI::showToast(toast, 700);
            return true;
        }
        if (isVolUp) {
            vol += step;
            if (vol > 1.2f) vol = 1.2f;
            withAudioGuard([&]() { mini_acid_.setTrackVolume((VoiceId)selectedTrack_, vol); });
            char label[12];
            buildHubTrackLabel(selectedTrack_, label, sizeof(label), isSp12Engine(mini_acid_));
            char toast[32];
            std::snprintf(toast, sizeof(toast), "%s VOL %d%%", label, (int)(vol * 100.0f + 0.5f));
            UI::showToast(toast, 700);
            return true;
        }
    }
    return false;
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
    return !isDrumTrack(selectedTrack_) &&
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
