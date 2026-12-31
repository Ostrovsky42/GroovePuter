#include "drum_sequencer_page.h"
#include "../generation_access.h"
#include "../external_device_studio.h"
#include "sampler_page.h"
#include "../ui_common.h"
#include "src/state/generation_request_state.h"
#include "src/state/scene_revision.h"
#include "src/state/song_edit.h"
#include "src/state/undo_owner.h"
#include "src/state/undo_receipts.h"
#include "src/generation/migration/strong_rhythm_live_bridge.h"
#include "src/output/output_mode_runtime.h"
#include "src/midi/transport_clock_runtime.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <new>
#include <utility>
#include <vector>

#include "../ui_input.h"
#include "../help_dialog_frames.h"
#include "../components/bank_selection_bar.h"
#include "../components/label_option.h"
#include "../components/pattern_selection_bar.h"
#include "../components/track_selector.h"
#include "../arrangement_style.h"
#include "../components/drum_sequencer_grid.h"
#include "../components/drum_grid_view.h"
#include "../components/area_frame.h"
#include "../components/rhythm_browser_view.h"
#include "../retro_widgets.h"
#include "../amber_widgets.h"
#include "../retro_ui_theme.h"
#include "../amber_ui_theme.h"
#include "../ui_widgets.h"
#include "../ui_clipboard.h"
#include "../drum_clipboard.h"
#include "../drum_lanes.h"
#include "../../debug_log.h"
#include "../key_normalize.h"
#include "../live_control_editor_keys.h"
#include "src/performance/live_control_editor_ops.h"
#include "src/generation/migration/quantized_generation_commit.h"

namespace UI {
inline void drawDrumInputLockedFooter(IGfx& gfx,
                                      const char* left,
                                      const char* right) {
  const char* fixedLeft = "ARROWS:GRID Q-I:PAT";
  const char* fixedRight = "C1/2:BANK Alt[]:PAGE";
  const char* safeLeft = left;
  const char* safeRight = right;
  if (left && (std::strstr(left, "B:Bank") ||
               std::strstr(left, "1..8:Edit"))) {
    safeLeft = fixedLeft;
  }
  if (right && (std::strstr(right, "B:Bank") ||
                std::strstr(right, "1..8:Edit"))) {
    safeRight = fixedRight;
  }
  if (right && std::strstr(right, "DRUM Alt[]:PG")) safeRight = "Alt+R RHYTHMS";
  drawStandardFooter(gfx, safeLeft, safeRight);
}
}  // namespace UI

namespace {
bool g_suppressPatternLockedChildDraw = false;

bool isDrumOutputCycleKey(const UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN ||
      !event.alt || event.ctrl || event.meta) {
    return false;
  }
  const char key = event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(event.key)))
      : 0;
  return key == 'o' || event.scancode == GROOVEPUTER_O;
}

bool isDrumToneKey(const UIEvent& event) {
  return !event.alt && !event.ctrl && !event.meta &&
         (event.key == 'v' || event.key == 'V' || event.scancode == GROOVEPUTER_V);
}

// Alt+E (no Ctrl/Meta) opens DRUMS STEP SETTINGS on the grid tab.
bool isDrumStepSettingsChord(const UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN) return false;
  if (!event.alt || event.ctrl || event.meta) return false;
  return event.key == 'e' || event.key == 'E' ||
         event.scancode == GROOVEPUTER_E;
}
}

class DrumSequencerMainPage;

class PatternLockedDrumContainer : public Container {
 public:
  bool handleEvent(UIEvent& ui_event) override {
    return handleEventLegacy(ui_event);
  }

  void draw(IGfx& gfx) override {
    if (g_suppressPatternLockedChildDraw) return;
    Container::draw(gfx);
  }

  virtual bool handleEventLegacy(UIEvent& ui_event) {
    return Container::handleEvent(ui_event);
  }
};

// Rename only the implementations in the retained source. Local drum pages
// keep their established handlers; the public DrumSequencerPage owns the
// main-grid input lock because it already knows which tab is active.
#define drawStandardFooter drawDrumInputLockedFooter
#define Container PatternLockedDrumContainer
#define MultiPage DrumSequencerLegacyMultiPage
#define handleEvent handleEventLegacy
#define private private: friend class DrumSequencerPage; private
#include "drum_sequencer_page_legacy.h"
#undef private
#undef handleEvent
#undef MultiPage
#undef Container
#undef drawStandardFooter

// Mutes are audition-only; the session keeps and restores them.
bool DrumSequencerPage::toggleBrowserMute_(char key) {
  if (!RhythmAuditionSession::isMuteKey(key)) return false;
  if (!audition_.active()) {
    UI::showToast("TAB HEAR, THEN 1-0 MUTE", 1000);
    return true;
  }
  audition_.toggleMute(key, true);
  return true;
}

void DrumSequencerPage::stopBrowserPreview_() {
  audition_.stop();
}

void DrumSequencerPage::closeBrowser_() {
  stopBrowserPreview_();
  browserOpen_ = false;
  browserBuffers_.reset();
}

// The miniature, HEAR and APPLY use the same fixed seed for a given selection.
// While a bar is pending, the selection can be ahead of the audible rhythm.
bool DrumSequencerPage::materializeBrowserCandidate_() {
  if (!browserBuffers_) return false;
  return browser_.materialize(GroovePuterState::sceneRevisionSnapshot().currentRevision,
                              browserBuffers_->workspace, browserBuffers_->candidate);
}

// Draw-side cache for the miniature. Materializes the candidate only when the
// key (selection, variant, scene revision) differs from the last build; a
// failed materialization is cached as an empty miniature, so it is not retried
// every frame. Same identity as APPLY and hearing, so it shows what they write.
void DrumSequencerPage::refreshBrowserMiniature_() {
  if (!browserBuffers_) return;
  auto& mini = browserBuffers_->miniature;
  const uint32_t revision = GroovePuterState::sceneRevisionSnapshot().currentRevision;
  if (mini.valid && mini.index == browser_.index && mini.variant == browser_.variant &&
      mini.revision == revision) {
    return;
  }
  mini.valid = true;
  mini.index = browser_.index;
  mini.variant = browser_.variant;
  mini.revision = revision;
  std::memset(mini.hit, 0, sizeof(mini.hit));
  std::memset(mini.soft, 0, sizeof(mini.soft));
  if (!materializeBrowserCandidate_()) return;
  constexpr uint8_t kGhostVelocity = 64;
  const DrumPatternSet& drums = browserBuffers_->candidate.drums;
  for (int voice = 0; voice < DrumPatternSet::kVoices; ++voice) {
    for (int step = 0; step < DrumPattern::kSteps; ++step) {
      const DrumStep& cell = drums.voices[voice].steps[step];
      if (!cell.hit) continue;
      const uint16_t bit = static_cast<uint16_t>(1u << step);
      const int lane = GroovePuterUi::drumVoiceLane(voice);
      // A regular hit wins over a ghost note on the other percussion layer.
      if (cell.velocity >= kGhostVelocity) mini.soft[lane] &= ~bit;
      else if (!(mini.hit[lane] & bit)) mini.soft[lane] |= bit;
      mini.hit[lane] |= bit;
    }
  }
}

bool DrumSequencerPage::stageBrowserCandidate_() {
  if (!browserBuffers_ || !audition_.active()) return false;
  if (!materializeBrowserCandidate_()) {
    UI::showToast("RHYTHM UNAVAILABLE", 1000);
    stopBrowserPreview_();
    return false;
  }
  return audition_.stage(browserBuffers_->candidate.drums);
}

// APPLY: the selected rhythm replaces the 8 drum voices of the current drum
// pattern slot (the same slot the grid edits). Automation lanes and groove stay,
// exactly as the audition overlay keeps them. Apply the selection immediately,
// even when the next audition bar has not started yet.
// One canonical Pattern Undo step, through the same commitDrumPatternMutation
// path as grid edits. The audition overlay ends first; transport keeps running
// so the applied rhythm continues from the real track.
bool DrumSequencerPage::applyBrowserCandidate_() {
  auto main = getPagePtr(0);
  if (!main || !browserBuffers_) return false;
  auto* page = static_cast<DrumSequencerMainPage*>(main.get());
  if (!browser_.inGroup()) {
    UI::showToast("EMPTY GROUP: NOTHING TO APPLY", 1000);
    return false;
  }
  if (!materializeBrowserCandidate_()) {
    UI::showToast("RHYTHM UNAVAILABLE", 1000);
    return false;
  }
  // Mutes are audition-only; APPLY writes the full candidate, all 8 voices.
  audition_.endKeepingTransport();

  SceneManager& manager = page->mini_acid_.sceneManager();
  const int bank = manager.getCurrentBankIndex(0);
  const int slot = manager.getCurrentDrumPatternIndex();
  const DrumPatternSet& candidate = browserBuffers_->candidate.drums;
  bool sameAlready = false;
  const bool changed = page->commitDrumPatternMutation([&](DrumPatternSet& pattern) {
    // Same contract as a whole-pattern paste: retain Song's step flags.
    sameAlready = true;
    for (int v = 0; v < DrumPatternSet::kVoices; ++v) {
      for (int i = 0; i < DrumPattern::kSteps; ++i) {
        auto& dst = pattern.voices[v].steps[i];
        const DrumStep before = dst;
        GroovePuterUi::pasteDrumStep(dst, candidate.voices[v].steps[i], v, true);
        if (std::memcmp(&before, &dst, sizeof(dst))) sameAlready = false;
      }
    }
  });
  char toast[40];
  if (changed) {
    std::snprintf(toast, sizeof(toast), "ALL 7 LANES -> %c%d CTRL+Z",
                  bank == 1 ? 'B' : 'A', slot + 1);
  } else {
    std::snprintf(toast, sizeof(toast), "%s",
                  sameAlready ? "RHYTHM ALREADY ON DRUMS" : "APPLY: NO TARGET");
  }
  UI::showToast(toast, 1200);
  return changed || sameAlready;
}

// After the selection moved: restage what is heard, or stop hearing when the
// group is empty (the selection stays foreign).
void DrumSequencerPage::followBrowserMove_(RhythmBrowser::Selection::Move move) {
  if (!audition_.active()) return;
  if (move == RhythmBrowser::Selection::Move::Empty) stopBrowserPreview_();
  else (void)stageBrowserCandidate_();
}

void DrumSequencerPage::tick() {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  if (seqtrak::studio().anyOpen()) {
    auto main = getPagePtr(0);
    const bool playing = !main || static_cast<DrumSequencerMainPage*>(main.get())->mini_acid_.isPlaying();
    seqtrak::studio().tickActive(playing, millis());
    return;
  }
#endif
  if (!browserOpen_ || !audition_.active()) return;
  const DrumPatternSet* latest = browserBuffers_ ? &browserBuffers_->candidate.drums : nullptr;
  if (audition_.tick(latest)) {
    UI::showToast("RHYTHM STOPPED", 900);
  }
}

bool DrumSequencerPage::handleBrowserEvent_(UIEvent& event) {
  // Opt alone or Aa toggles the browser: the same tap that opened it closes it.
  if (event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      (event.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE ||
       event.app_event_type == GROOVEPUTER_APP_EVENT_CYCLE_GRID)) {
    closeBrowser_();
    return true;
  }
  // Alt+G = previous group (G = next group). Every other chord is not ours.
  const bool altGroupBack =
      event.event_type == GROOVEPUTER_KEY_DOWN && event.alt && !event.ctrl &&
      !event.meta &&
      (event.key == 'g' || event.key == 'G' || event.scancode == GROOVEPUTER_G);
  if (altGroupBack) {
    followBrowserMove_(browser_.changeGroup(-1));
    return true;
  }
  if (event.meta || event.alt || event.ctrl) return false;
  if (event.event_type != GROOVEPUTER_KEY_DOWN) return true;
  if (UIInput::isBack(event) || event.scancode == GROOVEPUTER_ESCAPE) {
    closeBrowser_();
    return true;
  }
  auto main = getPagePtr(0);
  if (!main) return true;
  auto* page = static_cast<DrumSequencerMainPage*>(main.get());
  if (UIInput::isTab(event) || event.key == ' ') {
    if (audition_.active()) {
      stopBrowserPreview_();
    } else {
      if (!browser_.inGroup()) {
        UI::showToast("EMPTY GROUP", 900);
        return true;
      }
      switch (audition_.begin(page->mini_acid_, page->audio_guard_, false)) {
        case RhythmAuditionSession::Begin::Started:
          (void)stageBrowserCandidate_();
          break;
        case RhythmAuditionSession::Begin::ExternalClock:
          UI::showToast("START EXTERNAL CLOCK", 1000);
          break;
        default:
          UI::showToast("RHYTHM BUSY / NO TARGET", 1200);
          break;
      }
    }
    return true;
  }
  if (UIInput::isUp(event) || UIInput::isDown(event)) {
    followBrowserMove_(browser_.step(UIInput::isUp(event) ? -1 : 1));
    return true;
  }
  if (event.key == 'g' || event.key == 'G') {
    followBrowserMove_(browser_.changeGroup(1));
    return true;
  }
  if (UIInput::isLeft(event) || UIInput::isRight(event)) {
    if (browser_.cycleVariant(UIInput::isLeft(event) ? -1 : 1) && audition_.active())
      (void)stageBrowserCandidate_();
    return true;
  }
  // Enter writes the selected rhythm into the drum track and returns to the
  // grid, where the result is visible and Ctrl+Z undoes it.
  if (UIInput::isConfirm(event)) {
    if (applyBrowserCandidate_()) closeBrowser_();
    return true;
  }
  if (toggleBrowserMute_(event.key)) return true;
  if ((event.key == 'm' || event.key == 'M') && audition_.active()) {
    audition_.setSolo(!audition_.soloRequested());
    return true;
  }
  return true;
}

void DrumSequencerPage::drawBrowser_(IGfx& gfx) {
  UI::publishPanel(UI::Panel::Rhythms);
  const auto p = UI::arrangementStyle();
  gfx.fillRect(0, Layout::CONTENT.y, gfx.width(), Layout::FOOTER.y - Layout::CONTENT.y, p.background);
  refreshBrowserMiniature_();
  const char* hear = audition_.stateLine();
  const bool pending = hear && std::strstr(hear, "NEXT BAR");
  int playhead = -1;
  int bank = 0;
  int slot = 0;
  if (auto main = getPagePtr(0)) {
    auto* page = static_cast<DrumSequencerMainPage*>(main.get());
    bank = page->mini_acid_.sceneManager().getCurrentBankIndex(0);
    slot = page->mini_acid_.sceneManager().getCurrentDrumPatternIndex();
    if (hear && !pending && page->mini_acid_.isPlaying())
      playhead = page->mini_acid_.currentStep();
  }

  gfx.drawRect(3, 17, 234, 100, p.divider);
  gfx.setTextColor(p.text);
  gfx.drawText(5, 21, RhythmBrowser::Selection::groupLabel(browser_.group));
  RhythmBrowser::Descriptor item{};
  char line[40];
  if (browser_.inGroup() && browser_.descriptor(item)) {
    char tempo[20] = {};
    if (item.bpmMin && item.bpmMax > item.bpmMin)
      std::snprintf(tempo, sizeof(tempo), "  %u-%u BPM", unsigned(item.bpmMin), unsigned(item.bpmMax));
    else if (item.bpmMin)
      std::snprintf(tempo, sizeof(tempo), "  %u BPM", unsigned(item.bpmMin));
    const char* info = tempo;
    if (item.variantCount > 1) {
      std::snprintf(line, sizeof(line), "L/R VAR %u/%u%s", unsigned(browser_.variant + 1),
                    unsigned(item.variantCount), tempo);
      info = line;
    }
    gfx.setTextColor(p.secondary);
    gfx.drawText(235 - gfx.textWidth(info), 21, info);
    const uint8_t next = browser_.neighbor(1);
    const uint8_t rows[] = {browser_.neighbor(-1), browser_.index, next, browser_.neighbor(1, next)};
    for (int i = 0; i < 4; ++i) {
      if ((i != 1 && rows[i] == browser_.index) || (i == 3 && rows[i] == rows[0])) continue;
      if (!RhythmBrowser::descriptorAt(rows[i], item)) continue;
      const int y = 39 + i * 15;
      if (i == 1) {
        gfx.fillRect(4, y - 3, 113, 13, p.cursor);
        if (UI::currentStyle == VisualStyle::MINIMAL)
          gfx.fillRect(4, y - 3, 3, 13, p.live);
      }
      gfx.setTextColor(i == 1 ? p.background : p.secondary);
      Widgets::drawClippedText(gfx, 7, y, 108, item.name);
    }
    if (browserBuffers_) {
      const auto& mini = browserBuffers_->miniature;
      for (int step = 0; step < 16; ++step) {
        const int x = 124 + step * 7;
        const unsigned bit = 1u << step;
        if (step == playhead) gfx.fillRect(x - 1, 36, 1, 57, p.live);
        for (int row = 0; row < GroovePuterUi::kDrumLaneCount; ++row) {
          const int y = 38 + row * 8;
          const bool soft = mini.soft[row] & bit;
          if (mini.hit[row] & bit)
            gfx.fillRect(x, y + (soft ? 1 : 0), 5, soft ? 2 : 4,
                         soft ? DrumGridView::editorHitInk(p.drums, 60) : p.drums);
          else
            gfx.fillRect(x + 2, y + 2, 1, 1, step % 4 ? p.rule : p.secondary);
        }
      }
    }
  } else {
    gfx.drawText(7, 54, "EMPTY");
  }
  gfx.fillRect(5, 33, 230, 1, p.rule);
  gfx.fillRect(5, 97, 230, 1, p.rule);
  std::snprintf(line, sizeof(line), hear ? "DR %c%d REPLACE ALL 7" : "REPLACE GP DR %c%d  ALL 7 LANES",
                bank == 1 ? 'B' : 'A', slot + 1);
  gfx.setTextColor(p.text);
  gfx.drawText(5, 104, line);
  if (hear) {
    gfx.setTextColor(pending ? p.warning : p.live);
    gfx.drawText(235 - gfx.textWidth(hear), 104, hear);
  }
  // The shell draws either the held-H hints or the normal info line.
  if (UI::isHintOverlayActive()) {
    if (pending) UI::publishShellFooter("ENTER APPLY NOW", "ESC CLOSE");
    else UI::publishShellFooter("ENTER APPLY", "ESC CLOSE");
  } else {
    UI::publishShellInfo(hear ? "TAB STOP  M SOLO" : "TAB HEAR  G GROUP",
                         pending ? "ENT APPLY NOW  ESC" : "ENT APPLY  ESC CLOSE");
  }
}

void DrumSequencerPage::onExit() {
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  seqtrak::drumPatterns().close();
#endif
  closeBrowser_();
  // STEP SETTINGS is an input mode of the grid; leaving DRUMS ends it.
  std::shared_ptr<Container> main = getPagePtr(0);
  if (main) static_cast<DrumSequencerMainPage*>(main.get())->step_settings_open_ = false;
}

void DrumSequencerPage::draw(IGfx& gfx) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  if (seqtrak::studio().anyOpen()) { seqtrak::studio().drawActive(gfx); return; }
#endif
  if (browserOpen_) {
    drawBrowser_(gfx);
    return;
  }
  // The retained Minimal draw path renders grid_component_ explicitly and then
  // calls Container::draw(), which would render the same child a second time.
  // Suppress only that inherited child pass while the main grid tab is active.
  const bool previous = g_suppressPatternLockedChildDraw;
  g_suppressPatternLockedChildDraw = (activePageIndex() == 0);
  DrumSequencerLegacyMultiPage::draw(gfx);
  g_suppressPatternLockedChildDraw = previous;
  if (activePageIndex() == 0) {
    const auto* page = static_cast<const DrumSequencerMainPage*>(activePage());
    if (page->step_settings_open_) {
      UI::publishPanel(UI::Panel::DrumStep);
      UI::publishShellInfo("UP/DN FIELD  L/R VALUE", "ENT/ESC CLOSE");
      return;
    }
    if (page->hasSelection() && (UI::currentStyle == VisualStyle::MINIMAL ||
                                 UI::currentStyle == VisualStyle::RETRO_CLASSIC)) {
      UI::publishShellFooter("CTRL+C COPY  CTRL+V PASTE", "ESC CLEAR");
      return; // The grid published the visible area and its top-left address.
    }
    const char* hint = "ALT+H HELP";
    const char* action = GroovePuterState::sceneDirty() ? "* ALT+R RHYTHMS" : "ALT+R RHYTHMS";
    char position[24];
    if (!page->patternRowFocused() && !page->bankRowFocused()) {
      const auto& engine = page->mini_acid_.currentDrumEngineName();
      const int voice = page->activeDrumVoice();
      const int step = page->activeDrumStep();
      const bool perc1 = page->activeDrumLane() == GroovePuterUi::kPerc1Lane;
      if (perc1 || voice == 5) {
        const auto& pat = page->mini_acid_.sceneManager().getCurrentDrumPattern();
        const char* name = page->toneName(voice, pat.voices[voice].steps[step]);
        const char* key = page->toneAvailable() ? "V " : "";
        if (perc1 && GroovePuterUi::drumLayered(pat, step))
          key = voice == 6 ? "V 2/2 " : "V 1/2 ";
        std::snprintf(position, sizeof(position), "%s%s %02d", key, name, step + 1);
        if (perc1) action = page->mini_acid_.isTrackActive(voice + 2)
                            ? "M MUTE  ALT+E EDIT" : "M UNMUTE  ALT+E EDIT";
      } else {
        const char* lane = voice == 7 && engine == "606" ? "CLP MIDI"
                                                          : drumVoiceKeyLabel(engine, voice) + 1;
        std::snprintf(position, sizeof(position), "%s  %02d", lane, step + 1);
      }
      hint = position;
    }
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
    if (seqtrak::DrumPatterns::offered()) hint = "Alt+T SEQTRAK";
#endif
    UI::publishShellInfo(action, hint);
    UI::publishShellFooter("Alt+R RHYTHMS", "Alt+H HELP");
  }
}

void DrumSequencerPage::openRhythmBrowser_() {
  browserBuffers_.reset(new (std::nothrow) BrowserBuffers{});
  if (!browserBuffers_) { UI::showToast("RHYTHM: NO MEMORY", 1200); return; }
  browserOpen_ = true;
  // The last position (rhythm, group, variant) is kept between openings; only
  // an out-of-range value (catalog changed) falls back to the start.
  browser_.normalize();
}

bool DrumSequencerPage::handleEvent(UIEvent& ui_event) {
#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
  if (seqtrak::studio().anyOpen()) {
    auto main = getPagePtr(0);
    if (!main) return true;
    auto* grid = static_cast<DrumSequencerMainPage*>(main.get());
    namespace Studio = GroovePuterUi::ExternalDeviceStudio;
    return Studio::handleTransition(ui_event, grid->mini_acid_, grid->audio_guard_, 0) ||
           Studio::handleEvent(ui_event, grid->mini_acid_, grid->audio_guard_, 0);
  }
#endif
  if (browserOpen_) return UIInput::seqtrakShortcut(ui_event) || handleBrowserEvent_(ui_event);
#ifdef GROOVEPUTER_SEQTRAK_DIAGNOSTIC
  if (UIInput::seqtrakShortcut(ui_event)) {
    using namespace GroovePuterUi;
    auto main = getPagePtr(0);
    auto* grid = main ? static_cast<DrumSequencerMainPage*>(main.get()) : nullptr;
    if (ui_event.repeat || !grid || grid->step_settings_open_) return true;
    // SOUND edits the whole kit, so there is no per-voice cursor on that tab.
    EditorOrigin origin{};
    if (activePageIndex() == 0)
      origin = EditorOrigin::atStep(2 + grid->activeDrumVoice(), grid->activeDrumStep(),
                                    EditorView::Drums);
    else if (activePageIndex() == 2)
      origin.track = EditorOrigin::Sampler;
    else {
      if (!ExternalDeviceStudio::offered()) return false;
      ExternalDeviceStudio::openHub(grid->mini_acid_, grid->audio_guard_, 0);
      return true;
    }
    return ExternalDeviceStudio::openLinked(grid->mini_acid_, grid->audio_guard_, origin);
  }
#endif
#if GROOVEPUTER_ENABLE_SAMPLER
  // Product sampler controls belong to the DRUMS workflow. Keep the retained
  // two-tab legacy constructor (GRID, SOUND) untouched and attach SAMPLES lazily
  // before the first Drum event; components inside SamplerPage remain lazy until
  // displayed.
  if (pageCount() == 2) {
    std::shared_ptr<Container> main = getPagePtr(0);
    if (main) {
      auto* mainPage = static_cast<DrumSequencerMainPage*>(main.get());
      addPage(std::make_shared<SamplerPage>(
          mainPage->mini_acid_, mainPage->audio_guard_));
    }
  }

#endif
  // STEP SETTINGS is modal: Opt and Aa are ignored while the window is open.
  const bool opensBrowser =
      ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      (ui_event.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE ||
       ui_event.app_event_type == GROOVEPUTER_APP_EVENT_CYCLE_GRID);
  if (opensBrowser && activePageIndex() == 0) {
    std::shared_ptr<Container> main = getPagePtr(0);
    auto* mainPage =
        main ? static_cast<DrumSequencerMainPage*>(main.get()) : nullptr;
    if (mainPage && mainPage->step_settings_open_) return true;
  }
  // Opt alone (firmware sends TOGGLE_SOURCE for a bare Opt tap) and Aa
  // (CYCLE_GRID) open the rhythm browser on the DRUMS grid, the same as Alt+R.
  if (opensBrowser && activePageIndex() == 0) {
    openRhythmBrowser_();
    return true;
  }
  // STEP SETTINGS is modal for keys and owns them before every other DRUMS
  // binding (Alt+O, G, Q-I, arrows). Undo/Paste are application events, not
  // keys, and still reach their handlers below.
  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN && activePageIndex() == 0) {
    std::shared_ptr<Container> main = getPagePtr(0);
    auto* mainPage =
        main ? static_cast<DrumSequencerMainPage*>(main.get()) : nullptr;
    if (mainPage && mainPage->step_settings_open_) {
      return mainPage->handleStepSettingsKey(ui_event);
    }
    if (mainPage && ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
        (ui_event.key == 'r' || ui_event.key == 'R' ||
         ui_event.scancode == GROOVEPUTER_R)) {
      openRhythmBrowser_();
      return true;
    }
    if (mainPage && !mainPage->patternRowFocused() && !mainPage->bankRowFocused()) {
      if (isDrumToneKey(ui_event)) {
        if (!ui_event.repeat) mainPage->cycleTone();
        return true;
      }
      if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
          (ui_event.key == 'm' || ui_event.key == 'M' || ui_event.scancode == GROOVEPUTER_M) &&
          mainPage->activeDrumLane() == GroovePuterUi::kPerc1Lane) {
        if (ui_event.repeat) return true;
        const int voice = mainPage->activeDrumVoice();
        const bool mute = mainPage->mini_acid_.isTrackActive(voice + 2);
        mainPage->withAudioGuard([&]() { mainPage->mini_acid_.setTrackMuted(voice + 2, mute); });
        const auto& pat = mainPage->mini_acid_.sceneManager().getCurrentDrumPattern();
        char label[24];
        std::snprintf(label, sizeof(label), "%s %s",
                      mainPage->toneName(voice, pat.voices[voice].steps[mainPage->activeDrumStep()]),
                      mute ? "MUTED" : "ON");
        UI::showToast(label, 750);
        return true;
      }
    }
    if (mainPage && isDrumStepSettingsChord(ui_event)) {
      mainPage->openStepSettings();
      return true;
    }
  }

  // Output ownership belongs to the logical DRUMS track, not to one sub-page.
  // Alt+O therefore works from GRID/SOUND/SAMPLES. A legacy project has no
  // fourth visible mode: the first explicit press canonicalizes it to LAYER.
  if (isDrumOutputCycleKey(ui_event)) {
    std::shared_ptr<Container> main = getPagePtr(0);
    if (!main) return true;
    auto* mainPage = static_cast<DrumSequencerMainPage*>(main.get());
    constexpr GroovePuterOutput::Track track = GroovePuterOutput::Track::Drums;
    const GroovePuterOutput::Mode next =
        GroovePuterOutput::hasExplicitMode(track)
            ? GroovePuterOutput::cycleMode(GroovePuterOutput::mode(track))
            : GroovePuterOutput::Mode::Layer;
    bool changed = false;
    mainPage->withAudioGuard([&]() {
      changed = GroovePuterOutput::applyModeWithLocalCleanup(
          mainPage->mini_acid_, track, next);
    });
    if (changed) GroovePuterState::markSceneMutated();
    char toast[40];
    std::snprintf(toast, sizeof(toast), "DRUMS OUT:%s",
                  GroovePuterOutput::modeName(next));
    UI::showToast(toast, 1200);
    return true;
  }

  // Global Drum Feel replaces the owning DrumSynthVoice when Character changes.
  // That object is read by AudioTask for every rendered sample, so the existing
  // page AudioGuard must stop the renderer at a block boundary before the legacy
  // handler performs setDrumEngine(). Other Feel rows keep their old realtime
  // path and global navigation must not acquire the guard.
  if (activePageIndex() == 1 &&
      ui_event.event_type == GROOVEPUTER_KEY_DOWN &&
      !UIInput::isGlobalNav(ui_event)) {
    std::shared_ptr<Container> feel = getPagePtr(1);
    std::shared_ptr<Container> main = getPagePtr(0);
    if (feel && main) {
      auto* feelPage = static_cast<GlobalDrumFeelPage*>(feel.get());
      auto* mainPage = static_cast<DrumSequencerMainPage*>(main.get());
      if (feelPage->selected_row_ == 0 && mainPage->audio_guard_) {
        bool handled = false;
        mainPage->audio_guard_([&]() {
          handled = handleEventLegacy(ui_event);
        });
        return handled;
      }
    }
  }

  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_UNDO) {
    std::shared_ptr<Container> main = getPagePtr(0);
    if (!main) return false;
    auto* page = static_cast<DrumSequencerMainPage*>(main.get());
    auto& owner = GroovePuterUndo::undoOwner();
    if (!owner.hasUndo()) return false;

    if (owner.kind() == GroovePuterUndo::UndoKind::Pattern) {
      GroovePuterUndo::DrumPatternUndoPayload retained{};
      if (!owner.read(GroovePuterUndo::UndoKind::Pattern, retained)) return false;
      const bool redo = owner.nextIsRedo();
      const GroovePuterUndo::UndoResult result =
owner.togglePrepared<GroovePuterUndo::DrumPatternUndoPayload>(
    GroovePuterUndo::UndoKind::Pattern,
    [&](const GroovePuterUndo::DrumPatternUndoPayload& receipt) {
      return GroovePuterUndo::drumPatternUndoTargetAvailable(
          page->mini_acid_.sceneManager(), receipt);
    },
    [&](GroovePuterUndo::DrumPatternUndoPayload& receipt) {
      const auto exchange = [&]() {
        GroovePuterUndo::exchangeDrumPatternUndo(
            page->mini_acid_.sceneManager(), receipt);
      };
      if (page->audio_guard_) page->audio_guard_(exchange); else exchange();
    });
      if (result == GroovePuterUndo::UndoResult::Restored) {
        UI::showToast(redo ? "REDO: DRUMS" : "UNDO: DRUMS  FN+CTRL+Z REDO", 900);
        return true;
      }
      if (result == GroovePuterUndo::UndoResult::TargetUnavailable) {
        UI::showToast("UNDO: RETURN PAGE", 1100);
        return true;
      }
      return result == GroovePuterUndo::UndoResult::Expired;
    }
    return false;
  }

  // Only the first tab is the DrumSequencerMainPage. All other drum tabs keep
  // their previous handlers and must not inherit the pattern-grid bindings.
  const bool phraseAuditionChord =
      ui_event.ctrl && ui_event.alt && !ui_event.meta &&
      (ui_event.key == 'g' || ui_event.key == 'G' ||
       ui_event.scancode == GROOVEPUTER_G);
  if (activePageIndex() != 0 ||
      ui_event.event_type != GROOVEPUTER_KEY_DOWN ||
      (UIInput::isGlobalNav(ui_event) && !phraseAuditionChord)) {
    return handleEventLegacy(ui_event);
  }

  std::shared_ptr<Container> active = getPagePtr(0);
  if (!active) return handleEventLegacy(ui_event);
  auto* page = static_cast<DrumSequencerMainPage*>(active.get());

  const int rotation = GroovePuterLiveControl::rotateChord(ui_event);
  if (rotation) {
    if (page->mini_acid_.songModeEnabled()) {
      UI::showToast("ROTATE: SONG OFF FIRST", 1000);
      return true;
    }
    if (page->mini_acid_.isPageLoading() ||
        GroovePuterRhythm::hasPendingQuantizedGeneration(page->mini_acid_)) {
      UI::showToast("ROTATE: GEN BUSY", 1000);
      return true;
    }
    if (page->patternRowFocused() || page->bankRowFocused()) {
      UI::showToast("ROTATE: FOCUS DRUM LANE", 1000);
      return true;
    }
    const int lane = page->activeDrumLane();
    bool prepared = false;
    bool differs = false;
    const bool changed = page->commitDrumPatternMutation([&](DrumPatternSet& pattern) {
      prepared = true;
      const auto rotate = [&](int voice) {
        const DrumPattern before = pattern.voices[voice];
        GroovePuterLiveControl::rotateDrumLane(pattern, voice, rotation);
        differs |= std::memcmp(&before, &pattern.voices[voice], sizeof(before)) != 0;
      };
      rotate(GroovePuterUi::drumLaneVoice(lane));
      if (lane == GroovePuterUi::kPerc1Lane) rotate(6);
    });
    if (changed) {
      if (page->has_selection_) page->clearSelection();
      UI::showToast(rotation < 0 ? "LANE -1 CTRL+Z" : "LANE +1 CTRL+Z", 900);
    } else {
      UI::showToast(prepared && !differs ? "ROTATE: NO CHANGE" : "ROTATE FAILED", 900);
    }
    return true;
  }

  // Single-cell Backspace is a manual persistent Drum edit. Intercept it before
  // the retained legacy handler so deletion uses the same bounded before-state
  // receipt as tap/Enter toggles. Selection delete and Ctrl+Backspace keep their
  // existing paths; this hardware follow-up is intentionally one-cell only.
  const bool singleCellBackspace = ui_event.key == '\b' || ui_event.key == 0x7F;
  if (singleCellBackspace && !ui_event.alt && !ui_event.ctrl && !page->has_selection_ &&
      !page->patternRowFocused() && !page->bankRowFocused()) {
    page->clearHit(page->activeDrumVoice(), page->activeDrumStep());
    return true;
  }

  const int nav = UIInput::navCode(ui_event);
  const bool gridArrow =
      nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT ||
      nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN;
  if (gridArrow && !ui_event.alt && !ui_event.meta) {
    const bool extendSelection = ui_event.ctrl;
    if (extendSelection && page->selection_locked_) {
      page->selection_locked_ = false;
    }

    page->focusGrid();
    if (page->selection_locked_ && page->has_selection_ && !extendSelection) {
      switch (nav) {
        case GROOVEPUTER_LEFT:  page->moveSelectionFrameBy(0, -1); break;
        case GROOVEPUTER_RIGHT: page->moveSelectionFrameBy(0, 1); break;
        case GROOVEPUTER_UP:    page->moveSelectionFrameBy(-1, 0); break;
        case GROOVEPUTER_DOWN:  page->moveSelectionFrameBy(1, 0); break;
        default: break;
      }
      return true;
    }

    if (extendSelection) page->updateSelection();

    if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
      int step = page->activeDrumStep();
      step += nav == GROOVEPUTER_RIGHT ? 1 : -1;
      step %= SEQ_STEPS;
      if (step < 0) step += SEQ_STEPS;
      page->drum_step_cursor_ = step;
    } else {
      const int delta = nav == GROOVEPUTER_DOWN ? 1 : -1;
      page->drum_lane_cursor_ = std::clamp(
          page->activeDrumLane() + delta, 0, GroovePuterUi::kDrumLaneCount - 1);
    }
    return true;
  }

  char key = ui_event.key;
  if (key == 0 && ui_event.scancode >= GROOVEPUTER_F1 &&
      ui_event.scancode <= GROOVEPUTER_F8) {
    key = static_cast<char>('1' + (ui_event.scancode - GROOVEPUTER_F1));
  }
  const char lowerKey = key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(key)))
      : 0;
  const bool keyG =
      lowerKey == 'g' || ui_event.scancode == GROOVEPUTER_G;
  const bool keyL =
      lowerKey == 'l' || ui_event.scancode == GROOVEPUTER_L;
  const bool keyP =
      lowerKey == 'p' || ui_event.scancode == GROOVEPUTER_P;

  static GroovePuterRhythm::PhraseAuditionListeningCase m1ListeningCase =
      GroovePuterRhythm::PhraseAuditionListeningCase::CurrentWired;

  // Ctrl+Alt+P is a global MIDI Player shortcut, so M1L owns the local L
  // chord instead. It reaches this Drum Sequencer handler before legacy input.
  if (keyL && ui_event.ctrl && ui_event.alt && !ui_event.meta) {
    using Case = GroovePuterRhythm::PhraseAuditionListeningCase;
    m1ListeningCase = m1ListeningCase == Case::CurrentWired
        ? Case::M1SparseControl
        : m1ListeningCase == Case::M1SparseControl
        ? Case::M1SparseWired
        : m1ListeningCase == Case::M1SparseWired
            ? Case::M1CallWired
            : Case::M1SparseControl;
    const char* label = m1ListeningCase == Case::M1SparseControl
        ? "M1L C SPARSE 1,1,1,1"
        : m1ListeningCase == Case::M1SparseWired
            ? "M1L W SPARSE 1,0,1,0"
            : "M1L W CALL 2,2,2,2";
    UI::showToast(label, 1800);
    return true;
  }

  // Cardputer ADV has no dedicated Shift key in the physical workflow. Use the
  // existing Ctrl+Alt modifier pair for the explicit Stage 12 audition/probe.
  // Plain G, Ctrl+G, Alt+G and Ctrl+Alt+G stay four separate contracts.
  if (keyG && ui_event.ctrl && ui_event.alt && !ui_event.meta) {
    if (UI::rejectLegacyGeneration()) return true;
    if (page->mini_acid_.songModeEnabled()) {
      UI::showToast("AUD: EXIT SONG", 1400);
      return true;
    }

    const int previousDrumBank = page->mini_acid_.currentDrumBankIndex();
    const int previousDrumPattern = page->mini_acid_.currentDrumPatternIndex();
    const int previousSynthBankA = page->mini_acid_.current303BankIndex(0);
    const int previousSynthBankB = page->mini_acid_.current303BankIndex(1);
    const int previousSynthPatternA = page->mini_acid_.current303PatternIndex(0);
    const int previousSynthPatternB = page->mini_acid_.current303PatternIndex(1);

    GroovePuterRhythm::PhraseAuditionResult audition{};
    page->withAudioGuard([&]() {
      audition = GroovePuterRhythm::regeneratePhraseAuditionWithProbe(
          page->mini_acid_, m1ListeningCase);

      // The bridge writes Bank B by temporarily selecting every reserved slot.
      // Rebase MiniAcid's pattern-mode return state to the exact pre-audition
      // selection before re-entering Song B.
      if (page->mini_acid_.songModeEnabled() &&
          (audition.status ==
               GroovePuterRhythm::PhraseAuditionStatus::AppliedEvolved ||
           audition.status == GroovePuterRhythm::PhraseAuditionStatus::
                                  AppliedVariationFallback)) {
        page->mini_acid_.setSongMode(false);
        page->mini_acid_.setDrumBankIndex(previousDrumBank);
        page->mini_acid_.setDrumPatternIndex(previousDrumPattern);
        page->mini_acid_.set303BankIndex(0, previousSynthBankA);
        page->mini_acid_.set303BankIndex(1, previousSynthBankB);
        page->mini_acid_.set303PatternIndex(0, previousSynthPatternA);
        page->mini_acid_.set303PatternIndex(1, previousSynthPatternB);
        page->mini_acid_.setSongMode(true);
      }
    });
    char toast[72];
    const char* listeningLabel = audition.listeningCase ==
            GroovePuterRhythm::PhraseAuditionListeningCase::M1SparseControl
        ? "M1L C SPARSE 1,1,1,1"
        : audition.listeningCase ==
                GroovePuterRhythm::PhraseAuditionListeningCase::M1SparseWired
            ? "M1L W SPARSE 1,0,1,0"
            : audition.listeningCase ==
                GroovePuterRhythm::PhraseAuditionListeningCase::M1CallWired
                ? "M1L W CALL 2,2,2,2"
                : "AUD";
    std::snprintf(
        toast,
        sizeof(toast),
        "%s %s",
        listeningLabel,
        GroovePuterRhythm::phraseAuditionStatusName(audition.status));
    UI::showToast(toast, 1800);
    return true;
  }

  // Whole-pattern plain G is a generation command, not a local edit. Preserve
  // the legacy pattern as fallback, then apply selected Stage7/14 RHYTHM + FEEL
  // to drums only. Cardputer may report G by scancode with key == 0.
  if (keyG && !ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    if (UI::rejectLegacyGeneration()) return true;
    SceneManager& manager = page->mini_acid_.sceneManager();
    GroovePuterUndo::DrumPatternUndoPayload before{};
    if (!GroovePuterUndo::captureCurrentDrumPatternUndo(manager, before)) {
      return true;
    }

    // Preserve the exact Stage12/strong-rhythm generator. PREPARE may touch the
    // live fixed pattern, so run it under the raw AudioGuard, capture the result,
    // then restore the before-state. Do NOT use DrumSequencerMainPage::
    // withAudioGuard() here: that legacy wrapper also calls markSceneMutated()
    // and would immediately expire the canonical receipt published below.
    DrumPatternSet after{};
    bool prepared = false;
    const auto prepareGeneration = [&]() {
      if (!GroovePuterUndo::drumPatternUndoTargetAvailable(manager, before)) {
        return;
      }

      GroovePuterRhythm::regenerateDrumsWithStrongRhythmMigration(
          page->mini_acid_);

      after = manager.currentScene().drumBanks[before.bankIndex]
                  .patterns[before.patternIndex];
      manager.currentScene().drumBanks[before.bankIndex]
          .patterns[before.patternIndex] = before.before;

      if (GroovePuterUndo::sameDrumPattern(before.before, after)) {
        return;
      }
      if (!GroovePuterUndo::drumPatternUndoTargetAvailable(manager, before)) {
        return;
      }
      prepared = true;
    };
    if (page->audio_guard_) page->audio_guard_(prepareGeneration);
    else prepareGeneration();
    if (!prepared) return true;

    GroovePuterUndo::undoOwner().commitPrepared(
        GroovePuterUndo::UndoKind::Pattern, before, [&]() {
          const auto apply = [&]() {
            manager.currentScene().drumBanks[before.bankIndex]
                .patterns[before.patternIndex] = after;
          };
          if (page->audio_guard_) page->audio_guard_(apply);
          else apply();
        });
    return true;
  }

  // P cycles the shared internal realization selector. The runtime keeps its
  // stable P1/P2/P3 contract, while the musician-facing projection is STYLE.
  // O remains blocked from the old sketch-level Synth B generator; I remains a
  // valid Q-I pattern-slot key.
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta && keyP) {
    const auto level = GroovePuterState::cycleGenerationLevel();
    UI::showToast(GroovePuterState::generationStyleName(level), 1200);
    return true;
  }
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta && lowerKey == 'o') {
    UI::showToast("LEGACY O GEN OFF", 1200);
    return true;
  }

  // Q-I changes the active Drum slot as runtime state. Optional chaining is a
  // separate persistent Song mutation owned by the canonical UndoOwner.
  if (!ui_event.ctrl && !ui_event.meta && !ui_event.alt) {
    int patternIdx = page->patternIndexFromKey(lowerKey);
    if (patternIdx < 0) {
      patternIdx = scancodeToPatternIndex(ui_event.scancode);
    }
    if (patternIdx >= 0) {
      if (page->mini_acid_.songModeEnabled()) return true;
      page->setDrumPatternCursor(patternIdx);
      page->focusGrid();
      const auto selectPattern = [&]() {
        page->mini_acid_.setDrumPatternIndex(patternIdx);
      };
      if (page->audio_guard_) page->audio_guard_(selectPattern);
      else selectPattern();

      if (page->chaining_mode_) {
        SceneManager& manager = page->mini_acid_.sceneManager();
        GroovePuterUndo::SongUndoPayload before{};
        if (GroovePuterUndo::captureCurrentSongUndo(manager, before)) {
          Song after = before.before;
          for (int row = 0; row < Song::kMaxPositions; ++row) {
            if (GroovePuterUndo::SongEdit::patternAt(
                    after, row, SongTrack::Drums) == -1) {
              GroovePuterUndo::SongEdit::setPattern(
                  after, row, SongTrack::Drums, patternIdx);
              break;
            }
          }
          if (!GroovePuterUndo::sameSong(before.before, after) &&
              GroovePuterUndo::songUndoTargetAvailable(manager, before)) {
            GroovePuterUndo::undoOwner().commitPrepared(
                GroovePuterUndo::UndoKind::Song, before, [&]() {
                  const auto apply = [&]() {
                    manager.currentScene().songs[before.songSlot] = after;
                  };
                  if (page->audio_guard_) page->audio_guard_(apply);
                  else apply();
                });
          }
        }
      }
      return true;
    }
  }

  if (ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
      (key == '1' || key == '2')) {
    const int bankIdx = page->bankIndexFromKey(key);
    page->bank_cursor_ = bankIdx;
    page->setBankIndex(bankIdx);
    page->focusGrid();
    UI::showToast(bankIdx == 0 ? "Bank A (Ctrl+1)" : "Bank B (Ctrl+2)", 800);
    return true;
  }

  return page->handleEventLegacy(ui_event);
}
