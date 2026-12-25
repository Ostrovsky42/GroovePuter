#include "src/platform/gp_breadcrumb.h"
#include "src/ui/save_probe.h"
#include "miniacid_display.h"
#include "song_pages_overlay.h"
#include "components/editor_header.h"
#include "external_device_studio.h"
#include "src/midi/transport_clock_runtime.h"
#include "src/dsp/miniacid_engine.h"
#include "src/state/scene_revision.h"
#include "src/ui/project_key.h"
#include "src/state/undo_owner.h"
#include "undo_ux.h"
#include "rhythm_audition_session.h"
#include "src/platform/cardputer_ui_session.h"
#include "src/platform/cardputer_smf_route_persistence.h"

#ifndef ARDUINO
#include "../../platform_sdl/arduino_compat.h"
#endif

#include "pages/sequencer_hub_page.h"
#include "pages/genre_page.h"
#include "pages/drum_sequencer_page.h"
#include "pages/synth_sequencer_page.h"
#include "pages/feel_texture_page.h"
#include "pages/settings_page.h"
#include "pages/project_page.h"
#include "pages/mode_page.h"
#include "pages/song_page.h"
#include "pages/phrase_page.h"
#include "pages/help_dialog.h"
#include "pages/sampler_page.h"
#include "pages/perform_page.h"
#include "pages/smf_player_page.h"
#include "workflow_mode.h"
#include "ui_colors.h"
#include "ui_input.h"
#include "ui_common.h"
#include "ui_location.h"
#include "ui_theme.h"
#include "arrangement_style.h"
#include "splash_palette.h"
#include "screen_geometry.h"
#if defined(ESP32) || defined(ESP_PLATFORM)
#ifdef ARDUINO
#include <esp_partition.h>
#endif
#include "esp_heap_caps.h"
#endif
#include "../audio/pattern_paging.h"
#include "../audio/song_pages.h"
#include <cstdio>
#include "../debug_log.h"

namespace {
constexpr int kSmfPlayerPage = WorkflowPages::kPlayer;
#if defined(ARDUINO) && (defined(ESP32) || defined(ESP_PLATFORM))
int g_firstSynthFrameTracePage = -1;
void traceSynthUiStage(int page, const char* stage) {
    if (page != 1 && page != 2) return;
    Serial.printf("[UI-TRACE] page=%d stage=%s\n", page, stage);
    Serial.flush();
}
#else
int g_firstSynthFrameTracePage = -1;
void traceSynthUiStage(int, const char*) {}
#endif

// Transition-only breadcrumbs: no logging in steady-state rendering or audio.
void tracePageStage(int page, const char* stage) {
#if defined(ESP32) || defined(ESP_PLATFORM)
    Serial.printf("[UI-TRACE] page=%d stage=%s freeInt=%u largestInt=%u\n",
                  page, stage,
                  static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
                  static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)));
#else
    (void)page;
    (void)stage;
#endif
}

VisualStyle nextVisualStyle(VisualStyle style) {
    return UI::nextThemeStyle(style);
}

const char* visualStyleName(VisualStyle style) {
    switch (style) {
        case VisualStyle::MINIMAL: return "CLEAN";
        case VisualStyle::RETRO_CLASSIC: return "CYBER";
        case VisualStyle::AMBER: return "AMBER";
        default: return "CLEAN";
    }
}
} // namespace

MiniAcidDisplay::MiniAcidDisplay(IGfx& gfx,
                                 MiniAcid& mini_acid,
                                 PerformanceKeyboard& performance_keyboard)
    : gfx_(gfx),
      mini_acid_(mini_acid),
      performance_keyboard_(performance_keyboard) {
    
    LOG_FUNC_ENTRY("UI");
    LOG_INFO_UI("Initializing MiniAcidDisplay...");
    splash_start_ms_ = millis();
    splash_active_ = true;

    ui_session_ = GroovePuterState::defaultUiSessionState();
    ui_session_loaded_ =
        GroovePuterPlatform::loadCardputerUiSession(ui_session_);
    if (!ui_session_loaded_) {
        ui_session_.masterVolumePermille =
            GroovePuterState::masterVolumeToPermille(mini_acid_.mainVolume());
    }
    GroovePuterState::sanitizeUiSessionState(ui_session_);
    page_index_ = WorkflowPages::normalizeLegacyPage(ui_session_.activePage);
    ui_session_.activePage = static_cast<int8_t>(page_index_);
    previous_page_index_ = page_index_;
    active_workspace_ = WorkflowPages::workspaceForPage(page_index_);
    Serial.printf("[SESSION] load=%d active=%d mem=%d,%d,%d,%d,%d\n",
                  ui_session_loaded_ ? 1 : 0,
                  page_index_,
                  static_cast<int>(ui_session_.lastPageByWorkflow[0]),
                  static_cast<int>(ui_session_.lastPageByWorkflow[1]),
                  static_cast<int>(ui_session_.lastPageByWorkflow[2]),
                  static_cast<int>(ui_session_.lastPageByWorkflow[3]),
                  static_cast<int>(ui_session_.lastPageByWorkflow[4]));
    UI::currentStyle = static_cast<VisualStyle>(ui_session_.visualStyle);
    UI::waveformOverlay.enabled = GROOVEPUTER_ENABLE_WAVEFORM && ui_session_.waveformOverlayEnabled != 0;
    if (mini_acid_.lastSceneLoadRecoveredAutosave()) {
        GroovePuterState::markSceneMutated();
    }
    observed_scene_revision_ =
        GroovePuterState::sceneRevisionSnapshot().currentRevision;

    LOG_DEBUG_UI("Initializing skin and pages...");
    skin_ = std::make_unique<CassetteSkin>(gfx, CassetteTheme::WarmTape);
    
    pages_.resize(kPageCount);
    pages_[page_index_] = createPage_(page_index_);
    
    applyPageBounds_();
    applied_visual_style_ = UI::currentStyle;
    visual_style_initialized_ = true;
    
    LOG_SUCCESS_UI("MiniAcidDisplay initialization complete");
    mute_buttons_initialized_ = true; 
}

MiniAcidDisplay::~MiniAcidDisplay() = default;

std::unique_ptr<IPage> MiniAcidDisplay::createPage_(int index) {
#if defined(ESP32) || defined(ESP_PLATFORM)
    uint32_t freeBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    Serial.printf("[UI] Creating page %d (DRAM: %u bytes free)\n", index, (unsigned)freeBefore);
#endif
    std::unique_ptr<IPage> page;
    switch (index) {
        case 0:  page = std::make_unique<GenrePage>(gfx_, mini_acid_, audio_guard_); break;
        case 1:  page = std::make_unique<SynthSequencerPage>(gfx_, mini_acid_, audio_guard_, 0); break;
        case 2:  page = std::make_unique<SynthSequencerPage>(gfx_, mini_acid_, audio_guard_, 1); break;
        case 5:  page = std::make_unique<DrumSequencerPage>(gfx_, mini_acid_, audio_guard_); break;
        case 6:  page = std::make_unique<SongPage>(gfx_, mini_acid_, audio_guard_); break;
        case 7:  page = std::make_unique<SequencerHubPage>(gfx_, mini_acid_, audio_guard_); break;
        case 8:  page = std::make_unique<FeelTexturePage>(gfx_, mini_acid_, audio_guard_); break;
        case 9:  page = std::make_unique<SettingsPage>(gfx_, mini_acid_, audio_guard_); break;
        case 10: page = std::make_unique<ProjectPage>(gfx_, mini_acid_, audio_guard_); break;
        case 11: page = std::make_unique<ModePage>(gfx_, mini_acid_, audio_guard_); break;
        case 12: page = std::make_unique<PerformPage>(gfx_, mini_acid_, performance_keyboard_, audio_guard_); break;
        case WorkflowPages::kPhrase:
            page = std::make_unique<PhrasePage>(
                gfx_, mini_acid_, audio_guard_, /*coreMode=*/false);
            break;
        case WorkflowPages::kPhraseCore:
            page = std::make_unique<PhrasePage>(
                gfx_, mini_acid_, audio_guard_, /*coreMode=*/true);
            break;
        case WorkflowPages::kSampler:
#if GROOVEPUTER_ENABLE_SAMPLER
            page = std::make_unique<SamplerPage>(gfx_, mini_acid_, audio_guard_);
#else
            page = std::make_unique<DrumSequencerPage>(gfx_, mini_acid_, audio_guard_);
#endif
            break;
        case kSmfPlayerPage:
            page = std::make_unique<SmfPlayerPage>(gfx_, mini_acid_, audio_guard_);
            break;
    }
#if defined(ESP32) || defined(ESP_PLATFORM)
    uint32_t freeAfter = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (page) {
        Serial.printf("[UI] Page %d created SUCCESS (size: %u, DRAM left: %u)\n", 
                      index, (unsigned)(freeBefore - freeAfter), (unsigned)freeAfter);
    } else {
        Serial.printf("[UI] Page %d creation FAILED or INVALID\n", index);
    }
#endif
    return page;
}

IPage* MiniAcidDisplay::getPage_(int index) {
    if (index < 0 || index >= kPageCount) return nullptr;
    
    if (!pages_[index]) {
#if defined(ESP32) || defined(ESP_PLATFORM)
        uint32_t freeDRAM = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        bool aggressive = (freeDRAM < 16384);
#else
        bool aggressive = false;
#endif

        for (int i = 0; i < kPageCount; ++i) {
            bool keep = (i == index);
            if (!aggressive && i == previous_page_index_) keep = true;
            if (!keep && pages_[i]) {
                pages_[i]->captureViewContinuity(ui_view_continuity_);
                pages_[i].reset();
            }
        }

        pages_[index] = createPage_(index);
        if (pages_[index]) {
            traceSynthUiStage(index, "post-create");
            traceSynthUiStage(index, "restore-begin");
            pages_[index]->restoreViewContinuity(ui_view_continuity_);
            traceSynthUiStage(index, "restore-end");
            pages_[index]->setBoundaries(Rect{0, 0, gfx_.width(), gfx_.height()});
            traceSynthUiStage(index, "bounds-end");
            pages_[index]->setVisualStyle(UI::currentStyle);
            traceSynthUiStage(index, "style-end");
            if (index == 1 || index == 2) g_firstSynthFrameTracePage = index;
        }
    }
    return pages_[index].get();
}

void MiniAcidDisplay::setAudioGuard(AudioGuard guard) {
    audio_guard_ = guard;
    const float persistedVolume =
        GroovePuterState::masterVolumeFromPermille(
            ui_session_.masterVolumePermille);
    withAudioGuard([&]() {
        mini_acid_.setDeviceMasterVolume(persistedVolume);
    });
}

void MiniAcidDisplay::setAudioRecorder(IAudioRecorder* recorder) {
    audio_recorder_ = recorder;
}

// One key for the whole project (0.9.17): the scene's key (Melody K/M, G)
// and the KEYBOARD's scale/root are the same setting. The scene owns it; a
// change made on KEYBOARD is written back, any other change (K/M, a loaded
// scene) is pushed to the KEYBOARD. Runs once per frame on the UI thread.
void MiniAcidDisplay::syncProjectKey_() {
    auto& params = mini_acid_.sceneManager().currentScene().generatorParams;
    const uint8_t sceneRoot = ProjectKey::pitchClass(params.scaleRoot);
    const PerformanceScale sceneScale = ProjectKey::toPerformanceScale(
        static_cast<ProjectKey::ScaleTypeValue>(params.scale));
    const uint8_t keyboardRoot = performance_keyboard_.rootPitchClass();
    const PerformanceScale keyboardScale = performance_keyboard_.scale();
    const bool keyboardEdited = key_synced_ &&
        (keyboardRoot != synced_key_root_ || keyboardScale != synced_key_scale_);
    if (keyboardEdited) {
        withAudioGuard([&]() {
            params.scaleRoot = keyboardRoot;
            params.scale = static_cast<ScaleType>(
                ProjectKey::fromPerformanceScale(keyboardScale));
        });
        GroovePuterState::markSceneMutated();
    } else if (!key_synced_ || keyboardRoot != sceneRoot ||
               keyboardScale != sceneScale) {
        performance_keyboard_.syncProjectKey(sceneRoot, sceneScale);
    }
    key_synced_ = true;
    synced_key_root_ = performance_keyboard_.rootPitchClass();
    synced_key_scale_ = performance_keyboard_.scale();
}

void MiniAcidDisplay::update(void (*frameOverlay)()) {
    if (mini_acid_.rhythmAuditionCleanupDue()) {
        withAudioGuard([&]() { mini_acid_.serviceRhythmAuditionCleanup(); });
    }
    // Restore a preview stopped outside the page before autosave can see
    // its temporary playhead and loop.
    if (page_index_ == WorkflowPages::kArrange && !mini_acid_.isPlaying()) {
        auto* song = static_cast<SongPage*>(pages_[page_index_].get());
        if (song && song->previewingTransition()) {
            song->endTransition();
            performance_keyboard_.setTransportPlaying(false);
        }
    }
    syncProjectKey_();
    servicePersistence_();
    syncVisualStyle_();
    handlePaging_();
    servicePatternOpen_();
    // Song cells of closed pages are read here, a page per frame at most.
    if (mini_acid_.songModeEnabled()) {
        const bool retry = guest_retry_at_ != 0 &&
            static_cast<int32_t>(millis() - guest_retry_at_) >= 0;
        const auto status = SongPages::service(mini_acid_, audio_guard_, retry);
        if (status == SongPages::GuestResult::ReadFailed) {
            // The track is silent for now; keep trying, quietly.
            if (guest_retry_at_ == 0) showToast("Song page unreadable", 1500);
            guest_retry_at_ = (millis() + 1500) | 1u;
        } else if (retry) {
            guest_retry_at_ = 0;
        }
        if (status != SongPages::GuestResult::Idle) guest_read_at_ = millis();
    }
    // The table names Patterns of closed pages. Playback goes first.
    if (page_index_ == WorkflowPages::kArrange && millis() - guest_read_at_ >= 100 &&
        SongPages::refreshDirectory(mini_acid_)) {
        guest_read_at_ = millis();
    } else if (song_pages_ && millis() - guest_read_at_ >= 40) {
        song_pages_->service(mini_acid_);
    }
    // Song rows that name a Melody slot are prepared here, off the audio thread.
    if (mini_acid_.songMaterialServiceDue()) {
        withAudioGuard([&]() { mini_acid_.serviceSongMaterial(); });
    }
    // A finished synth engine crossfade is committed here, under the guard:
    // the AudioTask never frees an engine the UI may be reading.
    if (mini_acid_.synthEngineSwitchDue()) {
        withAudioGuard([&]() { mini_acid_.commitSettledSynthEngineSwitches(); });
    }
    if (mini_acid_.drumEngineSwitchDue()) {
        withAudioGuard([&]() { mini_acid_.applyPendingDrumEngineSwitch(); });
    }
    gfx_.startWrite();
    if (splash_active_) {
        drawSplashScreen();
        if (millis() - splash_start_ms_ > 2000) dismissSplash();
        if (splash_active_) {
            if (frameOverlay) frameOverlay();
            gfx_.flush();
            gfx_.endWrite();
            return;
        }
    }

    if (!boot_seqtrak_checked_) {
        boot_seqtrak_checked_ = true;
        if (GroovePuterUi::ExternalDeviceStudio::offered() &&
            !mini_acid_.isPlaying()) {
            const auto bootView = GroovePuterPlatform::loadCardputerSeqtrakBootView();
            if (bootView != GroovePuterPlatform::SeqtrakBootView::Off) {
                const int voice = page_index_ == WorkflowPages::kSynthB ? 1 : 0;
                if (bootView == GroovePuterPlatform::SeqtrakBootView::Melody) {
                    GroovePuterUi::ExternalDeviceStudio::openMelody(
                        mini_acid_, audio_guard_, voice);
                } else if (bootView == GroovePuterPlatform::SeqtrakBootView::Drums) {
                    GroovePuterUi::ExternalDeviceStudio::openDrums(
                        mini_acid_, audio_guard_, voice);
                } else {
                    GroovePuterUi::ExternalDeviceStudio::openHub(
                        mini_acid_, audio_guard_, voice);
                }
                GroovePuterUi::ExternalDeviceStudio::tickBootView(false, millis());
            }
        }
    }

    UI::UiStatusContext statusContext = UI::UiStatusContext::Unknown;
    UI::UiLocation statusLocation{};
    if (UI::tryUiLocationForPage(page_index_, statusLocation)) {
        statusContext = UI::uiStatusContextForLocation(statusLocation);
    }
    // HUB shares a page with OVERVIEW. The paused file still owns the
    // position and clock while choosing a layer or checking a GRAB.
    if (page_index_ == WorkflowPages::kPattern) {
        auto* hub = static_cast<SequencerHubPage*>(pages_[page_index_].get());
        if (hub && hub->showsMidi()) statusContext = UI::UiStatusContext::Player;
    }

    // The one-pixel event marks need a solid field. Skip the cassette
    // texture pass here instead of clearing the body a second time.
    const bool trackPage = statusContext == UI::UiStatusContext::SynthA ||
                           statusContext == UI::UiStatusContext::SynthB ||
                           statusContext == UI::UiStatusContext::Drums;
    const bool trackStyle = trackPage && (UI::currentStyle == VisualStyle::MINIMAL ||
                                          UI::currentStyle == VisualStyle::RETRO_CLASSIC);
    if ((UI::arrangementTitle(statusContext) || trackStyle) &&
        !GroovePuterUi::ExternalDeviceStudio::anyOpen()) {
        gfx_.clear(UI::arrangementStyle().background);
    } else if (skin_) {
        skin_->drawBackground();
    } else {
        gfx_.clear(UI::arrangementStyle().background);
    }
    if (skin_) skin_->tick();

    if (g_firstSynthFrameTracePage == page_index_) traceSynthUiStage(page_index_, "frame-status-begin");
    const UI::UiStatusSnapshot frameStatus = UI::captureUiStatusSnapshot(mini_acid_, statusContext);
    if (g_firstSynthFrameTracePage == page_index_) traceSynthUiStage(page_index_, "frame-status-end");
    
    UI::UiShellFrameModel shellFrame{};
    UI::beginShellFrameModel(shellFrame);
    bool localRoll = false;
    if (GroovePuterUi::ExternalDeviceStudio::anyOpen()) {
        GroovePuterUi::ExternalDeviceStudio::tickAndDraw(
            gfx_, mini_acid_, mini_acid_.isPlaying(), millis());
    } else
    {
        if (g_firstSynthFrameTracePage == page_index_) traceSynthUiStage(page_index_, "frame-get-begin");
        IPage* currentPage = getPage_(page_index_);
        if (g_firstSynthFrameTracePage == page_index_) traceSynthUiStage(page_index_, "frame-get-end");
        if (currentPage) {
            if (first_draw_trace_pending_) tracePageStage(page_index_, "frame.bounds.begin");
            currentPage->setBoundaries(Rect{0, 0, gfx_.width(), gfx_.height()});
            if (g_firstSynthFrameTracePage == page_index_) traceSynthUiStage(page_index_, "frame-tick-begin");
            currentPage->tick();
            if (g_firstSynthFrameTracePage == page_index_) {
                traceSynthUiStage(page_index_, "frame-tick-end");
                traceSynthUiStage(page_index_, "frame-draw-begin");
            }
            localRoll = !song_pages_ && currentPage->fullScreenRollVisible();
            if (!song_pages_) currentPage->draw(gfx_);
            if (g_firstSynthFrameTracePage == page_index_) {
                traceSynthUiStage(page_index_, "frame-draw-end");
                g_firstSynthFrameTracePage = -1;
            }
        } else {
            LayoutManager::clearContent(gfx_);
            gfx_.setTextColor(UI::arrangementStyle().text);
            gfx_.drawText(Layout::COL_1, LayoutManager::lineY(2), "PAGE INDEX INVALID");
            char buf[32];
            snprintf(buf, sizeof(buf), "idx=%d kPageCount=%d", page_index_, kPageCount);
            gfx_.drawText(Layout::COL_1, LayoutManager::lineY(3), buf);
            UI::publishShellFooter("[ ] workspaces", "Fn+M menu");
        }
    }
    if (song_pages_) song_pages_->draw(gfx_, mini_acid_);
    UI::endShellFrameModel();
    const bool fullScreenRoll = localRoll || GroovePuterUi::ExternalDeviceStudio::fullScreenRollVisible();
    if (!fullScreenRoll) {
        namespace Studio = GroovePuterUi::ExternalDeviceStudio;
        if (Studio::anyOpen()) {
            EditorHeader::transport(gfx_, Layout::HEADER, frameStatus,
                Studio::drumsOpen() ? "SEQTRAK DRUMS" :
                Studio::hubOpen() ? "SEQTRAK" : "SEQTRAK MELODY");
        } else if (!song_pages_ && page_index_ == WorkflowPages::kDrums &&
                   shellFrame.panel == UI::Panel::Steps && frameStatus.hasPatternAddress()) {
            char address[20];
            std::snprintf(address, sizeof address, "GP DR %c%u PG%u", 'A' + frameStatus.patternBank,
                          frameStatus.patternSlot + 1u, frameStatus.patternPage + 1u);
            EditorHeader::transport(gfx_, Layout::HEADER, frameStatus, address);
        } else {
            UI::drawStatusChrome(gfx_, frameStatus);
        }
        UI::drawShellFooter(gfx_, shellFrame.footer);
    }

    updateCyclePulse_();
    if (!fullScreenRoll && !song_pages_) {
        UI::drawPerformanceHud(gfx_, mini_acid_, millis() < cycle_pulse_until_ms_,
                               shellFrame.feelOverlay);
    }

    if (workspace_launcher_.isVisible()) {
        workspace_launcher_.draw(gfx_);
    }
    
    if (global_help_overlay_.isVisible()) {
        global_help_overlay_.setPageContext(page_index_);
        global_help_overlay_.draw(gfx_);
    }

    if (global_midi_sync_overlay_.isVisible()) {
        global_midi_sync_overlay_.draw(gfx_, mini_acid_);
    }
    
    drawToast();
    if (frameOverlay) frameOverlay();
    gfx_.flush();
    gfx_.endWrite();
    if (first_draw_trace_pending_) tracePageStage(page_index_, "frame.end");
    first_draw_trace_pending_ = false;
}

void MiniAcidDisplay::captureUiSession_() {
    GroovePuterState::UiSessionState next = ui_session_;
    if (WorkflowPages::isStandalonePage(page_index_)) {
        next.activePage = static_cast<int8_t>(page_index_);
    } else {
        GroovePuterState::rememberWorkflowPage(next, page_index_);
    }
    next.visualStyle = static_cast<uint8_t>(UI::currentStyle);
    next.waveformOverlayEnabled = UI::waveformOverlay.enabled ? 1 : 0;
    next.masterVolumePermille =
        GroovePuterState::masterVolumeToPermille(mini_acid_.mainVolume());
    GroovePuterState::sanitizeUiSessionState(next);
    if (next == ui_session_) return;
    ui_session_ = next;
    scheduleUiSessionSave_();
}

void MiniAcidDisplay::scheduleUiSessionSave_() {
    ui_session_save_pending_ = true;
    ui_session_save_due_ms_ = millis() + 1000;
}

void MiniAcidDisplay::servicePersistence_() {
    GroovePuterPlatform::serviceCardputerSmfRoutePersistence();
    const unsigned long now = millis();
    const auto due = [now](unsigned long deadline) {
        return static_cast<int32_t>(now - deadline) >= 0;
    };

    captureUiSession_();
    if (ui_session_save_pending_ && !mini_acid_.isPlaying() &&
        due(ui_session_save_due_ms_)) {
        if (GroovePuterPlatform::saveCardputerUiSession(ui_session_)) {
            ui_session_save_pending_ = false;
            Serial.printf("[SESSION] saved active=%d mem=%d,%d,%d,%d,%d\n",
                          static_cast<int>(ui_session_.activePage),
                          static_cast<int>(ui_session_.lastPageByWorkflow[0]),
                          static_cast<int>(ui_session_.lastPageByWorkflow[1]),
                          static_cast<int>(ui_session_.lastPageByWorkflow[2]),
                          static_cast<int>(ui_session_.lastPageByWorkflow[3]),
                          static_cast<int>(ui_session_.lastPageByWorkflow[4]));
        } else {
            ui_session_save_due_ms_ = now + 5000;
        }
    }

    const GroovePuterState::SceneRevisionState revision =
        GroovePuterState::sceneRevisionSnapshot();
    if (!revision.dirty()) {
        observed_scene_revision_ = revision.currentRevision;
        recovery_save_pending_ = false;
        return;
    }
    if (revision.currentRevision != observed_scene_revision_) {
        observed_scene_revision_ = revision.currentRevision;
        recovery_save_pending_ = true;
        // One recovery write per burst of edits: each write blocks the UI for up to ~3 s on SD,
        // so wait 5 s of quiet before writing (was 12 s; 3 s was too soon).
        recovery_save_due_ms_ = now + 5000;
    }
    if (!recovery_save_pending_ || mini_acid_.draftFirstSlot() >= 0 || mini_acid_.isPlaying() ||
        !due(recovery_save_due_ms_)) {
        return;
    }

    bool saved = false;
    SAVE_PROBE_BEGIN("autosave", mini_acid_.isPlaying())
    withAudioGuard([&]() {
        SAVE_PROBE_HOLD_BEGIN();
        saved = mini_acid_.autoSaveSceneRecovery();
        SAVE_PROBE_HOLD_END();
    });
    SAVE_PROBE_END(saved);
    if (saved) {
        recovery_save_pending_ = false;
        Serial.printf("[AUTOSAVE] recovery revision=%u\n",
                      static_cast<unsigned>(observed_scene_revision_));
    } else {
        recovery_save_due_ms_ = now + 5000;
        Serial.println("[AUTOSAVE] recovery write failed; retry deferred");
    }
}

void MiniAcidDisplay::syncVisualStyle_() {
    if (!visual_style_initialized_ || applied_visual_style_ != UI::currentStyle) {
        for (auto& p : pages_) {
            if (p) p->setVisualStyle(UI::currentStyle);
        }
        applied_visual_style_ = UI::currentStyle;
        visual_style_initialized_ = true;
    }
}

void MiniAcidDisplay::nextPage(bool workflowModifier) {
    // Either source counts. The hardware query stays so the device keeps the
    // exact behaviour it had; the argument is what makes the same gesture
    // reachable where hardwareWorkflowModifierHeld() is compiled out to false.
    if (workflowModifier ||
        WorkflowPages::hardwareWorkflowModifierHeld()) {
        switchWorkflow_(1);
        return;
    }
    transitionToPage_(GroovePuterState::workflowNavigationTarget(
        ui_session_, page_index_, 1, false));
}

void MiniAcidDisplay::previousPage(bool workflowModifier) {
    if (workflowModifier ||
        WorkflowPages::hardwareWorkflowModifierHeld()) {
        switchWorkflow_(-1);
        return;
    }
    transitionToPage_(GroovePuterState::workflowNavigationTarget(
        ui_session_, page_index_, -1, false));
}

void MiniAcidDisplay::switchWorkflow_(int direction) {
    const int target = GroovePuterState::rememberedAdjacentWorkflowPage(
        ui_session_, page_index_, direction);
    Serial.printf("[NAV] workflow dir=%d current=%d target=%d mem=%d,%d,%d,%d,%d\n",
                  direction,
                  page_index_,
                  target,
                  static_cast<int>(ui_session_.lastPageByWorkflow[0]),
                  static_cast<int>(ui_session_.lastPageByWorkflow[1]),
                  static_cast<int>(ui_session_.lastPageByWorkflow[2]),
                  static_cast<int>(ui_session_.lastPageByWorkflow[3]),
                  static_cast<int>(ui_session_.lastPageByWorkflow[4]));
    transitionToPage_(target);
}

void MiniAcidDisplay::goToPage(int index) {
    transitionToPage_(index);
}

void MiniAcidDisplay::togglePreviousPage() {
    int next = (page_index_ < 0 || page_index_ >= kPageCount) ? 0 : page_index_;
    (void)next;
    int prev = (previous_page_index_ < 0 || previous_page_index_ >= kPageCount) ? 0 : previous_page_index_;
    // After power-on there is no earlier page yet: Esc must still lead out.
    if (prev == page_index_) prev = WorkflowPages::kArrange;
    transitionToPage_(prev);
}

void MiniAcidDisplay::transitionToPage_(int index, int context) {
    index = WorkflowPages::normalizeLegacyPage(index);
    if (index < 0 || index >= kPageCount) {
        Serial.printf("[UI] transitionToPage(%d) INVALID\n", index);
        return;
    }

    if (page_index_ == index && context == 0) return;
    GP_MARK(PageSwitch, index);
    reset_pending_until_ms_ = 0;

    Serial.printf("[UI] transitionToPage: %d -> %d (ctx=%d)\n", page_index_, index, context);

    IPage* oldPage = getPage_(page_index_);
    if (oldPage) oldPage->onExit();
    if (oldPage && (page_index_ == WorkflowPages::kArrange || page_index_ == WorkflowPages::kGenre))
        performance_keyboard_.setTransportPlaying(mini_acid_.isPlaying());

    previous_page_index_ = page_index_;
    page_index_ = index;
    first_draw_trace_pending_ = true;
    if (WorkflowPages::isWorkspacePage(index)) {
        active_workspace_ = WorkflowPages::workspaceForPage(index);
    }
    if (WorkflowPages::isStandalonePage(index)) {
        // A direct utility page must not replace the user's remembered
        // workflow child in the compact session state.
        ui_session_.activePage = static_cast<int8_t>(index);
    } else {
        GroovePuterState::rememberWorkflowPage(ui_session_, index);
    }
    scheduleUiSessionSave_();

    IPage* newPage = getPage_(index);
    traceSynthUiStage(index, "transition-get-end");
    if (newPage) {
        newPage->setBoundaries(Rect{0, 0, gfx_.width(), gfx_.height()});
        traceSynthUiStage(index, "transition-bounds-end");
        newPage->onEnter(context);
        traceSynthUiStage(index, "transition-enter-end");
        traceSynthUiStage(index, "transition-title-begin");
        const std::string& transitionTitle = newPage->getTitle();
        traceSynthUiStage(index, "transition-title-end");
        Serial.printf("[UI] transition: %d -> %d (%s, ctx=%d)\n", 
                      previous_page_index_, page_index_, transitionTitle.c_str(), context);
        traceSynthUiStage(index, "transition-log-end");
    }
}

// Help opens at the section of what the page shows now (SYNTH help starts at
// MELODY on the Melody editor, not at the pattern keys 25 lines above).
void MiniAcidDisplay::openPageHelp_() {
    global_help_overlay_.setPageContext(page_index_);
    IPage* page = getPage_(page_index_);
    const char* anchor = page ? page->helpAnchor() : nullptr;
    global_help_overlay_.toggle(HelpContent::findLine(page_index_, anchor));
}

bool MiniAcidDisplay::repeatsAltVertical() {
    if (splash_active_ || global_midi_sync_overlay_.isVisible() ||
        global_help_overlay_.isVisible() || workspace_launcher_.isVisible() || song_pages_) {
        return false;
    }
    if (GroovePuterUi::ExternalDeviceStudio::blocksGlobalNav()) {
        return GroovePuterUi::ExternalDeviceStudio::melodyRollRepeatsAltVertical();
    }
    IPage* page = getPage_(page_index_);
    return page != nullptr && page->repeatsAltVertical();
}

void MiniAcidDisplay::dismissSplash() {
    splash_active_ = false;
}

void MiniAcidDisplay::toggleGlobalMute_(char key, bool showToast) {
    const int track = RhythmAuditionSession::trackForKey(
        key, mini_acid_.currentDrumEngineName() == "SP12");
    if (track < 0) return;
    withAudioGuard([&]() { mini_acid_.setTrackMuted(track, mini_acid_.isTrackActive(track)); });
    IPage* currentPage = getPage_(page_index_);
    if (!currentPage || !currentPage->recordTrackMute())
        GroovePuterState::markSceneMutated();
    if (showToast) RhythmAuditionSession::toastMute(&mini_acid_, track);
}

bool MiniAcidDisplay::handleEvent(UIEvent event) {
    if (event.repeat && UIInput::seqtrakShortcut(event)) return true;
    // A temporary join owns transport and may never be saved as the loop.
    if (page_index_ == WorkflowPages::kArrange &&
        (event.event_type == GROOVEPUTER_KEY_DOWN ||
         event.event_type == GROOVEPUTER_APPLICATION_EVENT)) {
        auto* song = static_cast<SongPage*>(pages_[page_index_].get());
        if (song && song->previewingTransition()) {
            const bool jump = (event.alt || event.meta) && !event.ctrl &&
                event.key >= '0' && event.key <= '9';
            if (jump) song->endTransition();
            else song->handleEvent(event);
            if (!song->previewingTransition()) performance_keyboard_.setTransportPlaying(false);
            if (!jump) return true;
        }
    }
    // A modal page that owns [ and ] (NOTE SETTINGS) takes them before any
    // global view or page switch; the modal swallows them.
    // Not while a global overlay or a SEQTRAK screen is open: those own [ and ].
    if (event.event_type == GROOVEPUTER_KEY_DOWN &&
        !global_help_overlay_.isVisible() &&
        !GroovePuterUi::ExternalDeviceStudio::blocksGlobalNav() &&
        (event.key == '[' || event.key == ']' || event.key == '{' || event.key == '}')) {
        if (IPage* modal = getPage_(page_index_)) {
            if (modal->ownsBracketKeys()) {
                modal->handleEvent(event);
                return true;
            }
        }
    }
    const auto toggleWaveform = [&]() {
        if (event.event_type != GROOVEPUTER_KEY_DOWN || event.ctrl || event.meta) return false;
        if (event.alt && (event.key == 'w' || event.key == 'W') &&
            page_index_ != WorkflowPages::kPhraseCore) {
            if (event.repeat) return true;
            UI::waveformOverlay.enabled = GROOVEPUTER_ENABLE_WAVEFORM && !UI::waveformOverlay.enabled;
            return true;
        }
        return false;
    };
    // Consume shortcuts before global save, reset and page navigation.
    if (GroovePuterUi::ExternalDeviceStudio::blocksGlobalNav()) {
        if (global_help_overlay_.isVisible()) {
            if (global_help_overlay_.handleEvent(event)) return true;
        }
        if (event.event_type == GROOVEPUTER_KEY_DOWN && event.alt &&
            !event.ctrl && !event.meta &&
            (event.key == 'h' || event.key == 'H')) {
            global_help_overlay_.setSeqtrakMode(true);
            global_help_overlay_.toggle(0);
            return true;
        }
        if (event.event_type == GROOVEPUTER_KEY_DOWN &&
            !event.alt && !event.ctrl && !event.meta &&
            (event.key == 'h' || event.key == 'H')) {
            return true;
        }
        if (!GroovePuterUi::ExternalDeviceStudio::fullScreenRollVisible() && toggleWaveform())
            return true;
        // Fn+1..0 mutes on every SEQTRAK screen. While a rhythm is heard it is
        // the audition mute; otherwise the normal global mute. Key repeat is
        // swallowed; nothing is sent to the device and no draft is touched.
        if (event.event_type == GROOVEPUTER_KEY_DOWN && event.meta && !event.alt &&
            !event.ctrl && RhythmAuditionSession::isMuteKey(event.key)) {
            if (!event.repeat && !GroovePuterUi::ExternalDeviceStudio::toggleAuditionMute(event.key))
                toggleGlobalMute_(event.key, true);
            return true;
        }
        if (event.event_type == GROOVEPUTER_KEY_DOWN && event.key == ' ' &&
            (event.alt || !GroovePuterUi::ExternalDeviceStudio::rhythmBrowserOwnsTransportKeys())) {
            if (event.alt) {
                performance_keyboard_.panic();
                if (mini_acid_.isPlaying()) {
                    withAudioGuard([&]() { mini_acid_.stop(); });
                    performance_keyboard_.setTransportPlaying(false);
                }
                showToast("PANIC", 700);
                return true;
            }
            if (!mini_acid_.isPlaying()) {
                if (const char* busyMsg =
                        GroovePuterUi::ExternalDeviceStudio::busyEditMessage()) {
                    showToast(busyMsg, 1000);
                    return true;
                }
            }
            if (GroovePuterMidi::externalClockOwnsTransport()) {
                showToast(GroovePuterMidi::toggleFollowOutputMute(), 900);
                return true;
            }
            if (!mini_acid_.isPlaying()) performance_keyboard_.setTransportPlaying(true);
            withAudioGuard([&]() {
                if (mini_acid_.isPlaying()) mini_acid_.stop();
                else mini_acid_.start();
            });
            performance_keyboard_.setTransportPlaying(mini_acid_.isPlaying());
            showToast(mini_acid_.isPlaying() ? "Play" : "Stop", 500);
            return true;
        }
        const int voice = GroovePuterUi::ExternalDeviceStudio::ownerVoice();
        if (GroovePuterUi::ExternalDeviceStudio::handleTransition(
                event, mini_acid_, audio_guard_, voice)) return true;
        if (GroovePuterUi::ExternalDeviceStudio::hubOpen()) {
            return GroovePuterUi::ExternalDeviceStudio::handleHub(
                event, mini_acid_, audio_guard_, voice);
        }
        if (event.event_type == GROOVEPUTER_KEY_DOWN &&
            !event.alt && !event.ctrl && !event.meta &&
            (event.key == '[' || event.key == ']')) {
            if (const char* busyMsg =
                    GroovePuterUi::ExternalDeviceStudio::busyEditMessage()) {
                showToast(busyMsg, 1000);
                return true;
            }
            return GroovePuterUi::ExternalDeviceStudio::cycleView(
                event.key == ']' ? 1 : -1, mini_acid_, audio_guard_, voice);
        }
        if (GroovePuterUi::ExternalDeviceStudio::handleEvent(
                event, mini_acid_, audio_guard_, voice)) {
            return true;
        }
        return true;
    }
    if (reset_pending_until_ms_ != 0) {
        // Modifier-only events (no key) must not cancel: Ctrl and Alt arrive before Backspace.
        const bool modifierOnly = event.key == 0;
        const bool resetCombo = event.ctrl && event.alt &&
                                (event.key == '\b' || event.key == 0x7F);
        if (!modifierOnly && (!resetCombo || millis() > reset_pending_until_ms_)) {
            reset_pending_until_ms_ = 0;
            showToast("RESET CANCELLED", 800);
        }
    }
    if (global_midi_sync_overlay_.isVisible()) {
        // Alt or Fn + digit leaves the overlay: it closes and the normal jump
        // below runs. 7 is the TEMPO key itself, so it only closes. A name being
        // typed keeps the overlay open and swallows the digit. The digit never
        // reaches the overlay's handler, so no tempo delta is applied.
        const bool overlayDigitJump = event.event_type == GROOVEPUTER_KEY_DOWN &&
            (event.alt || event.meta) && !event.ctrl &&
            event.key >= '0' && event.key <= '9';
        if (!overlayDigitJump) {
            global_midi_sync_overlay_.handleEvent(event);
            const int tempoDelta = global_midi_sync_overlay_.takeTempoDelta();
            const auto& clock = GroovePuterMidi::transportClockRuntime();
            const bool followsMidiClock = clock.source() ==
                GroovePuterMidi::TransportClockSource::SeqtrakExternal &&
                clock.externalFollowEnabled();
            if (tempoDelta != 0 && !followsMidiClock) {
                const float before = mini_acid_.projectBpm();
                withAudioGuard([&]() { mini_acid_.setBpm(before + tempoDelta); });
                if (mini_acid_.projectBpm() != before) GroovePuterState::markSceneMutated();
            }
            return true;
        }
        IPage* typing = getPage_(page_index_);
        if (typing && typing->capturesTextEntry()) return true;
        global_midi_sync_overlay_.close();
        if (event.key == '7') return true;
    }

    if (global_help_overlay_.isVisible()) {
        if (global_help_overlay_.handleEvent(event)) return true;
    }

    if (event.event_type == GROOVEPUTER_KEY_DOWN && event.alt &&
        !event.ctrl && !event.meta &&
        (event.key == 'y' || event.key == 'Y')) {
        workspace_launcher_.close();
        global_midi_sync_overlay_.open();
        return true;
    }

    if (song_pages_) {
        const bool key = event.event_type == GROOVEPUTER_KEY_DOWN;
        const bool jump = key && (event.alt || event.meta) && !event.ctrl &&
            event.key >= '0' && event.key <= '9';
        // Space keeps its global meaning; every other key belongs to PAGES.
        const bool transport = key && event.key == ' ' && !event.alt && !event.ctrl && !event.meta;
        if (jump) {
            song_pages_.reset();
        } else if (!transport) {
            if (key) handleSongPages_(event);
            return true;
        }
    }

    if (workspace_launcher_.isVisible()) {
        if (workspace_launcher_.handleEvent(event)) {
            int requestedPage = -1;
            if (workspace_launcher_.takePageRequest(requestedPage)) {
                transitionToPage_(requestedPage);
            } else if (workspace_launcher_.takeHelpRequest()) {
                openPageHelp_();
            } else if (workspace_launcher_.takeSyncRequest()) {
                global_midi_sync_overlay_.open();
            }
            else {
                int requestedSubView = -1;
                if (workspace_launcher_.takeExternalStudioRequest(requestedSubView)) {
                    GroovePuterUi::ExternalDeviceStudio::openSubView(
                        requestedSubView, mini_acid_, audio_guard_,
                        page_index_ == WorkflowPages::kSynthB ? 1 : 0);
                }
            }
            return true;
        }
    }
    
    if (splash_active_) {
        dismissSplash();
        return true;
    }

    if (event.event_type == GROOVEPUTER_KEY_DOWN) {
        if (event.meta && (event.key == 'm' || event.key == 'M')) {
            global_help_overlay_.close();
            workspace_launcher_.toggle(
                active_workspace_,
                ui_session_.lastPageByWorkflow,
                GroovePuterState::kWorkflowSessionCount,
                GroovePuterUi::ExternalDeviceStudio::offered());
            return true;
        }

        if (event.meta && (event.key == '\t' || event.scancode == GROOVEPUTER_TAB)) {
            switchWorkflow_(1);
            return true;
        }

        // Modified brackets belong to top-level workflow navigation. Handle
        // them before the current page gets first refusal, otherwise synth and
        // drum pages can consume Fn+[ / ] as ordinary local bracket input.
        if (event.meta && (event.key == '[' || event.key == '{')) {
            switchWorkflow_(-1);
            return true;
        }
        if (event.meta && (event.key == ']' || event.key == '}')) {
            switchWorkflow_(1);
            return true;
        }

        if (event.alt && (event.key == 'h' || event.key == 'H')) {
            workspace_launcher_.close();
            openPageHelp_();
            return true;
        }

        if (event.alt && !event.ctrl && !event.meta &&
            (event.key == 'i' || event.key == 'I' || event.scancode == GROOVEPUTER_I)) {
            if (!event.repeat) openSongPages_();
            return true;
        }

        // A refused page switch says why instead of doing nothing.
        const auto switchPageOrSay = [&](int page) {
            if (mini_acid_.draftFirstSlot() >= 0) {
                UI::showToast("FINISH DRAFT FIRST", 900);
                return;
            }
            if (mini_acid_.tryManualPageSwitch(page)) return;
            const bool melody = mini_acid_.hasUnsavedWorkingMelody(0) ||
                                mini_acid_.hasUnsavedWorkingMelody(1);
            UI::showToast(melody ? "SAVE MELODY FIRST" : "SAVE STEPS FIRST", 1000);
        };
        if (event.alt && (event.key == '[' || event.key == '{')) {
            int prev = mini_acid_.currentPageIndex() - 1;
            if (prev < 0) prev = kMaxPages - 1;
            switchPageOrSay(prev);
            return true;
        }
        if (event.alt && (event.key == ']' || event.key == '}')) {
            int next = (mini_acid_.currentPageIndex() + 1) % kMaxPages;
            switchPageOrSay(next);
            return true;
        }

        if (event.alt && (event.key == 'v' || event.key == 'V')) {
            // GENRE (0.9.17); legacy page id 11 would resolve to FEEL.
            goToPage(WorkflowPages::kGenre);
            return true;
        }

        if (event.alt && (event.key == 'p' || event.key == 'P')) {
            goToPage(kSmfPlayerPage);
            return true;
        }

        if (event.alt && (event.key == 'k' || event.key == 'K')) {
#if GROOVEPUTER_ENABLE_SAMPLER
            goToPage(WorkflowPages::kSampler);
#else
            UI::showToast("SAMPLER NOT IN THIS BUILD", 1200);
#endif
            return true;
        }

        if (toggleWaveform()) return true;

        if (event.alt && (event.key == 'x' || event.key == 'X')) {
            bool enable = !mini_acid_.liveMixModeEnabled();
            withAudioGuard([&]() { mini_acid_.setLiveMixMode(enable); });
            showToast(enable ? "LiveMix: ON" : "LiveMix: OFF", 900);
            return true;
        }

        if (event.alt && (event.key == '\\' || event.key == '|')) {
            UI::currentStyle = nextVisualStyle(UI::currentStyle);
            for (auto& p : pages_) {
                if (p) p->setVisualStyle(UI::currentStyle);
            }
            char buf[32];
            snprintf(buf, sizeof(buf), "Style: %s", visualStyleName(UI::currentStyle));
            showToast(buf);
            return true;
        }

        if (event.alt && (event.key == 'm' || event.key == 'M')) {
            static uint32_t lastToggle = 0;
            if (millis() - lastToggle < 400) return true;
            lastToggle = millis();

            bool newState = !mini_acid_.songModeEnabled();
            withAudioGuard([&]() { mini_acid_.setSongMode(newState); });
            GroovePuterState::markSceneMutated();
            showToast(newState ? "Song: ON" : "Song: OFF");
            return true;
        }

        if (event.ctrl && event.alt && (event.key == '\b' || event.key == 0x7F)) {
            if (reset_pending_until_ms_ == 0) {
                reset_pending_until_ms_ = millis() + 3000;
                showToast("PRESS AGAIN TO RESET", 3000);
                return true;
            }
            reset_pending_until_ms_ = 0;
            performance_keyboard_.panic();
            withAudioGuard([&]() {
                mini_acid_.sceneManager().loadDefaultScene();
                mini_acid_.reset();
            });
            GroovePuterState::markSceneMutated();
            showToast("PROJECT RESET", 1500);
            return true;
        }

        // A name being typed owns the digits: no jump, no TEMPO, and the digit is
        // not typed either (the name stays as it is).
        if ((event.alt || event.meta) && !event.ctrl &&
            event.key >= '0' && event.key <= '9') {
            IPage* typing = getPage_(page_index_);
            if (typing && typing->capturesTextEntry()) return true;
        }

        // Alt or Fn + digit jumps on every page, MIDI PLAYER included (plain
        // 1..9 there mute tracks). Fn/Alt+7 opens TEMPO.
        if ((event.alt || event.meta) && !event.ctrl) {
            const int targetPage = WorkflowPages::directJumpPage(event.key);
            if (targetPage == WorkflowPages::kTempoOverlayJump) {
                // Same as Alt+Y (see the MIDI sync handler above).
                workspace_launcher_.close();
                global_midi_sync_overlay_.open();
                return true;
            }
            if (targetPage >= 0) {
                Serial.printf("[UI] Shortcut Alt+%c -> Page %d\n", event.key, targetPage);
                goToPage(targetPage);
                return true;
            }
        }
    }
    
    // R6 exposes one global user gesture while preserving page ownership.
    // The active page still decides whether it can restore the retained
    // domain receipt; this layer only promotes Ctrl+Z to APP_EVENT_UNDO.
    GroovePuterUndoUx::promoteUndoShortcut(event);

    IPage* currentPage = getPage_(page_index_);
    if (currentPage && !song_pages_) {
        if (UIInput::seqtrakShortcut(event) && currentPage->capturesTextEntry()) return true;
        if (currentPage->handleEvent(event)) {
            const bool arrangement = page_index_ == WorkflowPages::kArrange ||
                                     page_index_ == WorkflowPages::kGenre;
            if (currentPage->hasPageRequest()) {
                int nextIndex = currentPage->getRequestedPage();
                int context = currentPage->getRequestedContext();
                currentPage->clearPageRequest();
                transitionToPage_(nextIndex, context);
            }
            if (arrangement && performance_keyboard_.transportPlaying() != mini_acid_.isPlaying())
                performance_keyboard_.setTransportPlaying(mini_acid_.isPlaying());
            return true;
        }
    }

    if (UIInput::seqtrakShortcut(event) &&
        GroovePuterUi::ExternalDeviceStudio::offered()) {
        if (!event.repeat && page_index_ != WorkflowPages::kArrange &&
            page_index_ != WorkflowPages::kPlayer && page_index_ != WorkflowPages::kPattern)
            GroovePuterUi::ExternalDeviceStudio::openLinked(mini_acid_, audio_guard_, {});
        return true;
    }

    // Direct BPM: Ctrl+= / Ctrl+- by 1, Alt+= / Alt+- by 5 (10-250). Pages get
    // first refusal; Alt+Y and the TEMPO panel are unchanged.
    if (event.event_type == GROOVEPUTER_KEY_DOWN && !event.meta &&
        (event.ctrl != event.alt)) {
        int bpmDelta = 0;
        if (event.key == '=' || event.key == '+') bpmDelta = 1;
        else if (event.key == '-' || event.key == '_') bpmDelta = -1;
        if (bpmDelta != 0) {
            if (event.alt) bpmDelta *= 5;
            const auto& clock = GroovePuterMidi::transportClockRuntime();
            const bool followsMidiClock = clock.source() ==
                GroovePuterMidi::TransportClockSource::SeqtrakExternal &&
                clock.externalFollowEnabled();
            if (followsMidiClock) {
                showToast("SEQ MASTER BPM", 700);
                return true;
            }
            const float before = mini_acid_.projectBpm();
            withAudioGuard([&]() { mini_acid_.setBpm(before + bpmDelta); });
            if (mini_acid_.projectBpm() != before) GroovePuterState::markSceneMutated();
            char toast[24];
            std::snprintf(toast, sizeof(toast), "BPM %d",
                          static_cast<int>(mini_acid_.projectBpm() + 0.5f));
            showToast(toast, 700);
            return true;
        }
    }

    // Pages get first refusal on Space. This lets MIDI Player own its transport
    // without also toggling the global GroovePuter transport.
    if (event.event_type == GROOVEPUTER_KEY_DOWN && event.key == ' ') {
        if (GroovePuterMidi::externalClockOwnsTransport()) {
            showToast(GroovePuterMidi::toggleFollowOutputMute(), 900);
            return true;
        }
        if (!mini_acid_.isPlaying()) performance_keyboard_.setTransportPlaying(true);
        withAudioGuard([&]() {
            if (mini_acid_.isPlaying()) mini_acid_.stop();
            else mini_acid_.start();
        });
        performance_keyboard_.setTransportPlaying(mini_acid_.isPlaying());
        showToast(mini_acid_.isPlaying() ? "Play" : "Stop", 500);
        return true;
    }

    if (event.event_type == GROOVEPUTER_KEY_DOWN &&
        !event.alt && !event.ctrl && !event.meta &&
        WorkflowPages::allowsPerformanceKeyboard(page_index_) &&
        performance_keyboard_.keyDown(event.key)) {
        return true;
    }

    if (event.event_type == GROOVEPUTER_KEY_DOWN) {
        if (event.key == ']') { nextPage(event.meta); return true; }
        if (event.key == '[') { previousPage(event.meta); return true; }

        if (event.key == 'h' || event.key == 'H') {
            return true;
        }

        if (!event.alt && !event.ctrl && !event.meta &&
            RhythmAuditionSession::isMuteKey(event.key)) {
            toggleGlobalMute_(event.key, false);
            return true;
        }
    }

    // If the active page declined Undo, do not restore another domain here.
    // A retained receipt remains intact so the user can return to its owner.
    if (GroovePuterUndoUx::isUndoEvent(event)) {
        const bool hasReceipt = GroovePuterUndo::undoOwner().hasUndo();
        UI::showToast(GroovePuterUndoUx::fallbackToast(hasReceipt), 1000);
        return true;
    }

    if (event.event_type == GROOVEPUTER_APPLICATION_EVENT) {
        if (event.app_event_type == GROOVEPUTER_APP_EVENT_SET_VISUAL_STYLE) {
            UI::currentStyle = nextVisualStyle(UI::currentStyle);
            for (auto& p : pages_) {
                if (p) p->setVisualStyle(UI::currentStyle);
            }

            char buf[32];
            snprintf(buf, sizeof(buf), "Style: %s", visualStyleName(UI::currentStyle));
            showToast(buf);
            return true;
        }
    }
    
    if (event.event_type == GROOVEPUTER_KEY_DOWN) {
        const bool isBack = 
            (event.key == '`' || event.key == 0x08 || event.key == 0x1B ||
             event.scancode == GROOVEPUTER_ESCAPE);
             
        if (isBack) {
            togglePreviousPage();
            return true;
        }
    }
    
    return false;
}

void MiniAcidDisplay::initMuteButtons(int x, int y, int w, int h) {}
void MiniAcidDisplay::initPageHint(int x, int y, int w) {}
void MiniAcidDisplay::drawMutesSection(int x, int y, int w, int h) {}
int MiniAcidDisplay::drawPageTitle(int x, int y, int w, const char* text) { return 0; }

void MiniAcidDisplay::drawSplashScreen() {
  gfx_.clear(UI::arrangementStyle().background);

  auto centerText = [&](int y, const char* text, IGfxColor color) {
    if (!text) return;
    int x = (gfx_.width() - textWidth(gfx_, text)) / 2;
    if (x < 0) x = 0;
    gfx_.setTextColor(color);
    gfx_.drawText(x, y, text);
  };

  unsigned long elapsed = millis() - splash_start_ms_;
  
    static const char* const logo[] = {
      "_$$$$__$$$$$___$$$$___$$$$__$$__$$_$$$$$",
      "$$_____$$__$$_$$__$$_$$__$$_$$__$$_$$___",
      "$$_$$$_$$$$$__$$__$$_$$__$$_$$__$$_$$$$_",
      "$$__$$_$$__$$_$$__$$_$$__$$__$$$$__$$___",
      "_$$$$__$$__$$__$$$$___$$$$____$$___$$$$$",
      "________________________________________",
      "___$$$$$__$$__$$_$$$$$$_$$$$$_$$$$$____",
      "___$$__$$_$$__$$___$$___$$____$$__$$___",
      "___$$$$$__$$__$$___$$___$$$$__$$$$$____",
      "___$$_____$$__$$___$$___$$____$$__$$___",
      "___$$______$$$$____$$___$$$$$_$$__$$___",
    };

  constexpr int kLineCount = 11;
  constexpr int kLineDelay = 70;

  gfx_.setFont(GfxFont::kFont5x7);
  int small_h = gfx_.fontHeight();
  int logo_h = kLineCount * (small_h + 1);
  int start_y = (gfx_.height() - logo_h - 40) / 2;
  if (start_y < 10) start_y = 10;

  const IGfxColor splashAccent = UI::themePalette(UI::currentStyle).accent;
  auto drawGradientText = [&](int y, const char* text, unsigned long timeShift, int offset) {
      if (!text) return;
      int len = strlen(text);
      int tw = len * 6;
      int sx = (gfx_.width() - tw) / 2;
      
      for (int j = 0; j < len; ++j) {
          if (text[j] != ' ') {
              const int x = sx + j * 6 + offset;
              if (x < 0 || x + 5 > gfx_.width()) continue;
              float t = 0.5f + 0.5f * sinf(timeShift * 0.005f + j * 0.2f + y * 0.05f);
              gfx_.setTextColor(UI::splashGradientColor(UI::currentStyle, t));
              char tmp[2] = {text[j], 0};
              gfx_.drawText(x, y, tmp);
          }
      }
  };

  for (int i = 0; i < kLineCount; ++i) {
    unsigned long lineTrigger = i * kLineDelay;
    if (elapsed < lineTrigger) continue;

    int y = start_y + i * (small_h + 1);
    if (elapsed < lineTrigger + 100) {
        char glitchLine[64];
        strncpy(glitchLine, logo[i], 63);
        glitchLine[63] = '\0';
        int len = strlen(glitchLine);
        for (int j = 0; j < len; ++j) {
            if (glitchLine[j] != ' ') {
                glitchLine[j] = "01#$%&@*"[rand() % 8];
            }
        }
        centerText(y, glitchLine, splashAccent);
    } else {
        drawGradientText(y, logo[i], elapsed, UI::splashSliceOffset(elapsed, i));
    }
  }

  if (elapsed > kLineCount * kLineDelay + 1000) {
    int info_y = start_y + logo_h + 15;
    uint8_t pulse = 160 + 95 * sinf(elapsed * 0.005f);
    IGfxColor pulseColor((pulse << 16) | (pulse << 8) | pulse);

    centerText(info_y, "[ ] Workspaces  Fn+M Menu", pulseColor);
    centerText(info_y + small_h + 2, "Space - start/stop sound", pulseColor);
    centerText(info_y + 2 * small_h + 4, "Alt+H - page-aware help", pulseColor);
  }
}

void MiniAcidDisplay::drawDebugOverlay() {
    auto& stats = mini_acid_.perfStats;
    uint32_t s1, s2;
    uint32_t underruns;
    float cpuIdeal, cpuActual;
    
    do {
        s1 = stats.seq;
        underruns = stats.audioUnderruns;
        cpuIdeal = stats.cpuAudioPctIdeal;
        cpuActual = stats.cpuAudioPctActual;
        s2 = stats.seq;
    } while (s1 != s2 || (s1 & 1));
    
    char buf[64];
    int yy = 2;
    gfx_.setTextColor(IGfxColor(0x00FF00));
#if defined(ESP32) || defined(ESP_PLATFORM)
    uint32_t freeDRAM = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    uint32_t minDRAM = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    snprintf(buf, sizeof(buf), "DRAM:%u/%u", (unsigned)freeDRAM, (unsigned)minDRAM);
    gfx_.drawText(2, yy, buf); yy += 10;
#endif
    (void)cpuIdeal;
    (void)cpuActual;
    gfx_.drawText(2, yy, buf); yy += 10;
    snprintf(buf, sizeof(buf), "UNDR:%lu",
             static_cast<unsigned long>(underruns));
    gfx_.drawText(2, yy, buf); yy += 10;
}

bool MiniAcidDisplay::translateToApplicationEvent(UIEvent& event) { return false; }

void MiniAcidDisplay::applyPageBounds_() {
    Rect r{0, 0, gfx_.width(), gfx_.height()};
    for (auto& p : pages_) {
        if (p) p->setBoundaries(r);
    }
}

HeaderState MiniAcidDisplay::buildHeaderState() const { return {}; }
FooterState MiniAcidDisplay::buildFooterState() const { return {}; }

void MiniAcidDisplay::showToast(const char* msg, int durationMs) {
    UI::showToast(msg, durationMs);
}

void MiniAcidDisplay::drawToast() {
    UI::drawToast(gfx_);
}

void MiniAcidDisplay::updateCyclePulse_() {
    uint32_t counter = mini_acid_.cyclePulseCounter();
    if (counter != last_cycle_pulse_counter_) {
        last_cycle_pulse_counter_ = counter;
        cycle_pulse_until_ms_ = millis() + 250;
    }
}

void MiniAcidDisplay::openSongPages_() {
    IPage* page = getPage_(page_index_);
    if (page && page->capturesTextEntry()) return;
    if (mini_acid_.draftFirstSlot() >= 0) {
        UI::showToast("FINISH DRAFT FIRST", 900);
        return;
    }
    SongPagesOverlay::Cell cell;
    if (page_index_ == WorkflowPages::kArrange && page)
        static_cast<SongPage*>(page)->patternCell(cell.row, cell.track, cell.pattern);
    pattern_open_.page = -1;
    song_pages_.reset(new (std::nothrow) SongPagesOverlay(mini_acid_.currentPageIndex(), cell));
    if (!song_pages_) UI::showToast("NO MEMORY", 1000);
}

void MiniAcidDisplay::handleSongPages_(const UIEvent& event) {
    using Request = SongPagesOverlay::Request;
    SongPagesOverlay& view = *song_pages_;
    char message[32];
    switch (view.handleEvent(event, mini_acid_)) {
        case Request::None:
            return;
        case Request::Close:
            song_pages_.reset();
            return;
        case Request::OpenPage:
        case Request::OpenPattern: {
            if (!mini_acid_.tryManualPageSwitch(view.page())) {
                const bool melody = mini_acid_.hasUnsavedWorkingMelody(0) ||
                                    mini_acid_.hasUnsavedWorkingMelody(1);
                UI::showToast(melody ? "SAVE MELODY FIRST" : "SAVE STEPS FIRST", 1000);
                return;
            }
            if (view.slotCursor()) {
                pattern_open_.page = view.page();
                pattern_open_.track = view.track();
                pattern_open_.slot = view.slot();
            }
            song_pages_.reset();
            return;
        }
        case Request::Put: {
            // Loading a project refuses a Song that names a page the card lacks.
            if (!SongPages::ensureStored(mini_acid_, view.page())) {
                UI::showToast("SAVE PROJECT FIRST", 1200);
                return;
            }
            auto* song = static_cast<SongPage*>(getPage_(WorkflowPages::kArrange));
            const auto cell = view.cell();
            if (song && song->putPattern(cell.row, cell.track, view.pattern())) {
                std::snprintf(message, sizeof(message), "ROW %d: %d%c%d  CTRL+Z", cell.row + 1,
                              view.page() + 1, 'A' + view.slot() / 8, view.slot() % 8 + 1);
                UI::showToast(message, 1200);
            }
            song_pages_.reset();
            return;
        }
        case Request::Copy:
        case Request::Clear: {
            const int from = view.copySource(), page = view.page();
            const bool copy = view.copying();
            const char* error = copy
                ? SongPages::copyPage(mini_acid_, audio_guard_, from, page)
                : SongPages::clearPage(mini_acid_, page);
            if (error) {
                UI::showToast(error, 1500);
                return;
            }
            GroovePuterState::markSceneMutated();
            view.finishDialog();
            if (copy) std::snprintf(message, sizeof(message), "PAGE %d COPIED TO %d", from + 1, page + 1);
            else std::snprintf(message, sizeof(message), "PAGE %d IS EMPTY NOW", page + 1);
            UI::showToast(message, 1200);
            return;
        }
    }
}

void MiniAcidDisplay::servicePatternOpen_() {
    if (pattern_open_.page < 0) return;
    if (mini_acid_.currentPageIndex() != pattern_open_.page) {
        if (mini_acid_.targetPageIndex() != pattern_open_.page) pattern_open_.page = -1;
        return;
    }
    pattern_open_.page = -1;
    const int track = pattern_open_.track, bank = pattern_open_.slot / 8, slot = pattern_open_.slot % 8;
    bool moved = true;
    withAudioGuard([&]() {
        if (track == 2) {
            mini_acid_.setDrumBankIndex(bank);
            mini_acid_.setDrumPatternIndex(static_cast<int16_t>(slot));
        } else {
            moved = mini_acid_.tryManual303TargetSwitch(track, bank, slot);
        }
    });
    if (!moved) {
        UI::showToast(mini_acid_.hasUnsavedWorkingMelody(track) ? "SAVE MELODY FIRST"
                                                                : "SAVE STEPS FIRST", 1000);
        return;
    }
    goToPage(track == 0 ? WorkflowPages::kSynthA : track == 1 ? WorkflowPages::kSynthB
                                                              : WorkflowPages::kDrums);
}

void MiniAcidDisplay::handlePaging_() {
    if (!mini_acid_.isPageLoading()) return;

    const int target = mini_acid_.targetPageIndex();
    if (target < 0 || target >= kMaxPages) {
        mini_acid_.setTargetPage(-1);
        mini_acid_.setPageLoading(false);
        showToast("Invalid pattern page", 1500);
        return;
    }

    const auto result = SongPages::open(mini_acid_, target, audio_guard_);
    withAudioGuard([&]() {
        mini_acid_.setTargetPage(-1);
        mini_acid_.setPageLoading(false);
    });

    char message[32];
    switch (result) {
        case SongPages::OpenResult::Opened:
            std::snprintf(message, sizeof(message), "Pattern Page %d", target + 1);
            showToast(message, 900);
            break;
        case SongPages::OpenResult::Created:
            std::snprintf(message, sizeof(message), "New Pattern Page %d", target + 1);
            showToast(message, 1200);
            break;
        case SongPages::OpenResult::SaveFailed:
            showToast("Page save failed", 1800);
            break;
        case SongPages::OpenResult::ReadFailed:
            showToast("Page corrupt/unreadable", 1800);
            break;
        case SongPages::OpenResult::CreateFailed:
            showToast("New page save failed", 1800);
            break;
        case SongPages::OpenResult::Busy:
            showToast("Page busy, try again", 1200);
            break;
    }
}
