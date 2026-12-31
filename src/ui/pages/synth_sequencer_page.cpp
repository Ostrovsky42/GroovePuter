#include "src/input/external_step_owner.h"
#include "../generation_access.h"
#include "synth_sequencer_page.h"
#include "../phrase_notes_view.h"
#include "../components/melody_list_view.h"
#include "../components/melody_roll_canvas.h"
#include "../components/seqtrak_compact_roll.h"
#include "../external_device_studio.h"
#include "../editor_pattern_routes.h"
#include "../player_hub_navigation.h"

#if defined(ARDUINO)
#include <Arduino.h>
#else
#include "../../../platform_sdl/arduino_compat.h"
#endif

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>

#include "pattern_edit_page.h"
#include "tb303_params_page.h"
#include "synth_midi_page.h"
#include "../components/timing_window.h"
#include "../help_dialog_frames.h"
#include "../key_normalize.h"
#include "../live_control_editor_keys.h"
#include "../phrase_chord_focus.h"
#include "../project_key.h"
#include "src/audio/pattern_paging.h"
#include "src/phrase/melody_bar_vary.h"
#include "src/phrase/melody_bar_clipboard.h"
#include "src/phrase/shared_melody_bar_clipboard.h"
#include "src/dsp/generated_melody.h"
#include "src/midi/transport_clock_runtime.h"
#include "src/audio/audio_mutation_gate.h"
#include "src/state/generation_shape_state.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/state/scene_revision.h"
#include "src/state/dx_melody_edit.h"
#include "../phrase_notes_selection.h"
#include "../phrase_notes_delete_edit.h"
#include "../phrase_notes_duration_edit.h"
#include "../phrase_notes_insert_edit.h"
#include "../phrase_notes_clear_edit.h"
#include "../phrase_notes_join_edit.h"
#include "../phrase_selection_state.h"
#include "../phrase_source_toggle.h"
#include "src/dsp/slot_reuse.h"
#include "../phrase_notes_pitch_edit.h"
#include "../phrase_notes_viewport.h"
#include "src/phrase/runtime_phrase_timing.h"
#include "../phrase_instrument_controls.h"
#include "../screen_geometry.h"
#include "../ui_common.h"
#include "../arrangement_style.h"
#include "../ui_utils.h"
#include "../ui_input.h"
#include "../ui_theme.h"
#include "../undo_ux.h"
#include "../material_accept_ux.h"
#include "../material_development_ux.h"
#include "src/output/output_mode_runtime.h"
#include "src/state/scene_revision.h"
#include "src/state/dx_melody_edit.h"
#include "src/state/step_setting_marks.h"
#include "src/state/synth_pattern_edit.h"
#include "src/state/undo_owner.h"
#include "src/state/undo_receipts.h"

namespace {
constexpr int kNotesTabStripX = 190;
constexpr int kTabStripW = 38;
constexpr int kTabStripH = 11;
constexpr int kPatternNumbersX = 106;
constexpr int kPatternNumbersEndX = kPatternNumbersX + 8 * 10 - 1;
static_assert(kNotesTabStripX > kPatternNumbersEndX,
              "NOTES tab must stay after the pattern numbers");
static_assert(kNotesTabStripX + kTabStripW <= Layout::SCREEN_W,
              "NOTES tab must stay on screen");

inline IGfxColor synthTabColor(int voiceIndex) {
  return UI::arrangementStyle().synth(voiceIndex);
}

uint32_t audibleEndTick(
    const PhraseRuntime::RuntimeSynthEventBuffer& phrase, uint16_t index) {
  if (index >= phrase.count) return 0;
  const auto& event = phrase.events[index];
  uint32_t end = event.startTick +
      event.durationSubticks / PhraseRuntime::kSubticksPerTick;
  for (uint16_t i = 0; i < phrase.count; ++i) {
    const uint16_t other = phrase.events[i].startTick;
    if (other > event.startTick && other < end) end = other;
  }
  return end;
}

bool isNewMelodyKey(const UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN ||
      !event.alt || event.ctrl || event.meta) {
    return false;
  }
  const char key = event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(event.key)))
      : 0;
  return key == 'n' || event.scancode == GROOVEPUTER_N;
}

bool isSourceToggleKey(const UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN ||
      !event.alt || event.ctrl || event.meta) {
    return false;
  }
  const char key = event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(event.key)))
      : 0;
  return key == 'r' || event.scancode == GROOVEPUTER_R;
}

bool isOutputCycleKey(const UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN ||
      !event.alt || event.ctrl || event.meta) {
    return false;
  }
  const char key = event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(event.key)))
      : 0;
  return key == 'o' || event.scancode == GROOVEPUTER_O;
}

bool commitRuntimePhraseEditWithUndo(
    MiniAcid& miniAcid,
    const AudioGuard& audioGuard,
    int voiceIndex,
    const PhraseRuntime::RuntimeSynthEventBuffer& beforeBuffer,
    const PhraseRuntime::RuntimeSynthEventBuffer& afterBuffer) {
  if (voiceIndex == 2)
    return GroovePuterUndo::commitDxMelody(miniAcid.sceneManager().currentScene(),
                                           beforeBuffer, afterBuffer, audioGuard);
  if (voiceIndex < 0 || voiceIndex >= 2 ||
      !RuntimePhraseEdit::validate(beforeBuffer) ||
      !RuntimePhraseEdit::validate(afterBuffer)) {
    return false;
  }

  bool committed = false;
  const auto apply = [&]() {
    auto& live = miniAcid.currentPhraseBuffer(voiceIndex);
    if (!RuntimePhraseEdit::same(live, beforeBuffer)) return;

    GroovePuterUndo::RuntimePhraseUndoPayload receipt{};
    receipt.voiceIndex = static_cast<uint8_t>(voiceIndex);
    receipt.source = static_cast<uint8_t>(
        miniAcid.currentSequencedSource(voiceIndex));
    receipt.before = beforeBuffer;

    committed = GroovePuterUndo::undoOwner().commitRuntimePrepared(
        GroovePuterUndo::UndoKind::RuntimePhrase, receipt, [&]() {
          (void)RuntimePhraseEdit::commit(live, afterBuffer);
        });
  };
  if (audioGuard) audioGuard(apply);
  else apply();
  return committed;
}
}  // namespace

SynthSequencerPage::SynthSequencerPage(IGfx& gfx,
                                       MiniAcid& mini_acid,
                                       AudioGuard audio_guard,
                                       int voice_index)
    : mini_acid_(mini_acid),
      audio_guard_(audio_guard),
      voice_index_(voice_index),
      first_note_pitch_(PhraseNotesInsertEdit::kFallbackNote) {
  fallback_title_ = (voice_index_ == 0) ? "SYNTH A" : "SYNTH B";
  phrase_title_ = (voice_index_ == 0)
      ? "SYNTH A MELODY"
      : "SYNTH B MELODY";

  pattern_page_ = std::make_shared<PatternEditPage>(gfx, mini_acid, audio_guard, voice_index_);
  addPage(pattern_page_);
  if (isDx()) {
    fallback_title_ = "DX";
    phrase_title_ = "DX MELODY";
  }
  params_page_ = std::make_shared<TB303ParamsPage>(gfx, mini_acid, audio_guard, voice_index_);
  addPage(params_page_);
  midi_page_ = std::make_shared<SynthMidiPage>(gfx, mini_acid, audio_guard, voice_index_);
  addPage(midi_page_);
  setSynthTab(SynthTab::Notes);
}

void SynthSequencerPage::setSynthTab(SynthTab tab) {
  if (midi_page_ && tab != SynthTab::Midi) midi_page_->closeDetail();
  synth_tab_ = tab;
  switch (synth_tab_) {
    case SynthTab::Notes:
      setActivePageIndex(0);
      if (params_page_) params_page_->showMoreTab(false);
      break;
    case SynthTab::Knobs:
      setActivePageIndex(1);
      if (params_page_) params_page_->showMoreTab(false);
      break;
    case SynthTab::More:
      setActivePageIndex(1);
      if (params_page_) params_page_->showMoreTab(true);
      break;
    case SynthTab::Midi:
      setActivePageIndex(2);
      if (params_page_) params_page_->showMoreTab(false);
      break;
  }
}

void SynthSequencerPage::drawTabIndicator(IGfx& gfx) const {
  // Parameter editors own the entire mode line, including engine or CC route.
  if (synth_tab_ != SynthTab::Notes) return;
  if (isDx() && !note_settings_open_ && !pattern_page_->stepSettingsOpen() &&
      !range_ && !bar_preview_ && !pattern_page_->noteEntryActive() &&
      (usesMelody() || !pattern_page_->hasSelection())) {
    const auto& manager = mini_acid_.sceneManager();
    const auto& song = manager.currentScene().songs[mini_acid_.songPlaybackSlot()];
    const int row = manager.getSongPosition();
    const int playing = mini_acid_.isPlaying() ? mini_acid_.dxPlayingPattern()
        : row >= 0 && row < song.length ? song.positions[row].dx : 0;
    if (mini_acid_.songModeEnabled() && playing != editorSlot() + 1) {
      char address[24];
      if (playing) std::snprintf(address, sizeof address, "EDIT %c%d  SONG %c%d",
          'A' + editorSlot()/8, editorSlot()%8 + 1, 'A' + (playing-1)/8, (playing-1)%8 + 1);
      else std::snprintf(address, sizeof address, "EDIT %c%d  SONG --",
                         'A' + editorSlot()/8, editorSlot()%8 + 1);
      UI::publishShellInfo(address, "FN+6 ASSIGN");
    } else if (mini_acid_.pairPlayActive(voice_index_)) {
      char pair[24];
      std::snprintf(pair, sizeof pair, "DX %c%d+%d  %s", 'A' + editorSlot()/8,
                    editorSlot()%8 + 1, editorSlot()%8 + 2,
                    mini_acid_.pairPlayArmed(voice_index_) ? "WAIT" : "32 STEPS");
      UI::publishShellInfo(pair, "L:1 BAR");
    } else if (mini_acid_.dxLocalEnabled()) {
      UI::publishShellInfo(GroovePuterUi::editorPatternRoutes().dxChannel < 0
          ? "DX 303  NO MIDI" : "DX 303 + MIDI", "ALT+O");
    } else if (GroovePuterUi::editorPatternRoutes().dxChannel < 0) {
      UI::publishShellInfo("MIDI ONLY  NO ROUTE", "ALT+TAB MIDI");
    }
  }
  if (!repeatsAltVertical() &&
      (UI::currentStyle == VisualStyle::MINIMAL || UI::currentStyle == VisualStyle::RETRO_CLASSIC)) {
    const auto p = UI::arrangementStyle();
    constexpr char tabs[] = "NLM";
    const bool cyber = UI::currentStyle == VisualStyle::RETRO_CLASSIC;
    for (int i = 0; i < 3; ++i) {
      const int cx = 206 + 13 * i;
      if (!i) gfx.fillRect(cx - 6, 19, 11, 11, cyber ? p.synth(voice_index_) : p.chip);
      gfx.setTextColor(i ? p.secondary : cyber ? p.background : p.chipText);
      const char tab[] = {tabs[i], 0};
      gfx.drawText(cx - 3, 21, tab);
    }
    return;
  }

  constexpr char label[] = "[N]LM";
  const int x = kNotesTabStripX;
  const int y = Layout::CONTENT.y;
  // On the Melody the line under the strip carries BAR n/m: clear only the
  // label's own rows there.
  const int stripH = repeatsAltVertical() ? 9 : kTabStripH;
  gfx.fillRect(x, y, kTabStripW, stripH, IGfxColor::Black());
  gfx.setTextColor(synthTabColor(voice_index_));
  gfx.drawText(x + (kTabStripW - gfx.textWidth(label)) / 2,
               y + 1,
               label);
}

namespace {

constexpr uint16_t kBeatTicks = PhraseRuntime::kTicksPerBar / 4u;

void formatPhraseLength(uint16_t ticks, char* buf, size_t bufSize, uint16_t beatTicks=kBeatTicks) {
  const uint16_t kEighthOfBeatTicks = beatTicks / 8u;
  const char* approx = (ticks % kEighthOfBeatTicks) != 0u ? "~" : "";
  const unsigned eighths =
      (ticks + kEighthOfBeatTicks / 2u) / kEighthOfBeatTicks;
  if (eighths == 0u) {
    std::snprintf(buf, bufSize, "VERY SHORT");
    return;
  }

  static const char* const kFractions[8] = {
      "", "1/8", "1/4", "3/8", "1/2", "5/8", "3/4", "7/8"};
  const unsigned beats = eighths / 8u;
  const char* fraction = kFractions[eighths % 8u];

  if (beats > 0u && fraction[0] != '\0') {
    std::snprintf(buf, bufSize, "%s%u %s BEATS", approx, beats, fraction);
  } else if (beats > 0u) {
    std::snprintf(buf, bufSize, "%s%u BEAT%s", approx, beats,
                  beats == 1u ? "" : "S");
  } else {
    std::snprintf(buf, bufSize, "%s%s BEAT", approx, fraction);
  }
}

}  // namespace

#if defined(SEQTRAK_EDIT_SIMULATOR) || defined(GROOVEPUTER_SEQTRAK_DIAGNOSTIC)
#include "seqtrak_editor.inc"
#endif

void SynthSequencerPage::drawPhraseNotes(IGfx& gfx) {
  if (phrase_view_ == PhraseView::List) {
    drawPhraseList(gfx);
  } else {
    drawPhraseRoll(gfx);
  }
  if (note_settings_open_) {
    UI::drawStandardFooter(gfx, "UP/DN:FIELD L/R:VALUE", "ENT/ESC:CLOSE");
    if (phrase_view_ == PhraseView::List) drawNoteSettings(gfx, TimingWindow::kLocalTitleY);
  }
}

bool SynthSequencerPage::melodyRollVisible() const {
  if (synth_tab_ != SynthTab::Notes || phrase_view_ != PhraseView::Roll ||
      !usesMelody())
    return false;
  const auto state = isDx() ? MiniAcid::SongVoiceDisplayState::Pattern : mini_acid_.songVoiceDisplayState(voice_index_);
  if (state == MiniAcid::SongVoiceDisplayState::Awaiting ||
      state == MiniAcid::SongVoiceDisplayState::LoadFailed) return false;
  const auto* phrase = readableMelody();
  return phrase && phrase->lengthTicks;
}

void SynthSequencerPage::drawPhraseRoll(IGfx& gfx) {
  const auto& bounds = Layout::CONTENT;
  const auto skin = UI::arrangementStyle();
  const bool cyber = UI::currentStyle == VisualStyle::RETRO_CLASSIC;
  gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, skin.background);

  UI::publishPanel(UI::Panel::Steps);
  UI::publishShellFeelOverlay(false);

  const auto* melody = readableMelody();
  if (!melody || !melody->lengthTicks) {
    const bool isMelodyMaterial = melody || (!isDx() &&
        mini_acid_.activeMaterial(voice_index_).kind == GroovePuterMaterial::MaterialKind::Melody);
    gfx.setTextColor(skin.text);
    gfx.drawText(bounds.x + 4, bounds.y + 20,
                 isMelodyMaterial ? "MELODY UNREADABLE" : "NO MELODY");
    UI::drawStandardFooter(gfx, "CTRL+Z UNDO", "");
    return;
  }
  const auto& phrase = *melody;

  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  if (range_ && (range_->slot != editorSlot() ||
                 range_->generation != SceneManager::replaceGeneration() ||
                 !RuntimePhraseEdit::same(range_->before, phrase)))
    range_.reset();
  const uint16_t cursorTick = range_ ? range_->cursor() : PhraseNotesCursor::tick(phrase_cursor_);
  const uint8_t focusBar = cursorTick / PhraseRuntime::kTicksPerBar;
  const PhraseNotesViewport::Window viewport =
      PhraseNotesViewport::resolve(phrase.lengthTicks, focusBar);
  phrase_selection_ = PhraseSelectionState::resolve(phrase, phrase_selection_);
  if (!phrase_selection_.active) {
    phrase_selection_ = PhraseSelectionState::first(phrase);
  }
  const auto palette = UI::themePalette();
  const auto& key = mini_acid_.sceneManager().currentScene().generatorParams;
  const auto root = ProjectKey::pitchClass(key.scaleRoot);
  const bool pending = (!isDx() && mini_acid_.hasPendingMaterial(voice_index_));
  const bool queued = (!isDx() && mini_acid_.isGoQueued(voice_index_));
  const bool group = melodyBarSelected();
  const bool preview = range_ && range_->frozen;
  const bool moved = preview && (range_->dt || range_->dp);
  const int barStart = focusBar * PhraseRuntime::kTicksPerBar;
  const MelodyRange::Bounds box = range_ ? range_->source() :
      MelodyRange::Bounds{barStart, barStart + PhraseRuntime::kTicksPerBar, 0, 127};
  const int bank = isDx() ? editorSlot() / 8 : mini_acid_.current303BankIndex(voice_index_);
  const int slot = isDx() ? editorSlot() % 8 : mini_acid_.display303LocalPatternIndex(voice_index_);
  char address[28], keyLabel[18], where[24];
  if (isDx()) std::snprintf(address, sizeof(address), "GP DX MEL %c%d", 'A' + bank, slot + 1);
  else std::snprintf(address, sizeof(address), "GP S-%c MEL %c%d%s", 'A' + voice_index_,
                'A' + bank, slot + 1, (!isDx() && mini_acid_.hasUnsavedWorkingMelody(voice_index_)) ? "*" : "");
  std::snprintf(where, sizeof(where), "BAR %u/%u%s", unsigned(viewport.focusBar) + 1,
                unsigned(viewport.totalBars), group ? " ALL" : "");
  ProjectKey::format(root, static_cast<ProjectKey::ScaleTypeValue>(key.scale), keyLabel, sizeof(keyLabel));
  const bool hearingSaved = (!isDx() && mini_acid_.acceptedMelodyAuditionActive(voice_index_));
  const bool empty = phrase.count == 0;
  const int selected = range_ ? -1 : editTargetNote();
  const auto noteAt = [&](int i) { return PhraseNotesView::event(phrase, i); };
  const int anchor = range_ ? range_->cursorPitch() : empty ? first_note_pitch_ :
      selected >= 0 ? noteAt(selected).pitch : PhraseNotesInsertEdit::kFallbackNote;
  constexpr MelodyRollCanvas::GridArea roll{Layout::CONTENT.y + 19, 12, 6};
  constexpr MelodyRollCanvas::GridArea settings{roll.top, roll.rows, 4};
  static_assert(roll.bottom() <= Layout::PERFORMANCE_HUD.y);
  static_assert(settings.bottom() + 1 <= TimingWindow::kLocalTitleY);
  const auto area = note_settings_open_ ? settings : roll;
  const int zoom = std::min<int>(roll_zoom_bars_, std::max<int>(1, viewport.totalBars));
  const int step = cursorTick / 24;
  const auto geometry = MelodyRollPitchMap::build<roll.rows>(phrase.count, phrase.lengthTicks / 24,
      zoom, step, step, anchor, range_ || empty || selected >= 0,
      range_ ? -3 : empty ? MelodyRollPitchMap::kDraftTarget : selected, roll_view_, nullptr, noteAt);
  const MelodyRollGeometry::Window window{
      geometry.firstStep * PhraseNotesView::cell, zoom * PhraseNotesView::bar,
      phrase.lengthTicks * 80, PhraseNotesCursor::quantumTicks(phrase_cursor_.grid) * 80,
      cursorTick * 80, mini_acid_.isPlaying() ? int(isDx() ? mini_acid_.dxMelodyTick(phrase.lengthTicks) : mini_acid_.currentPhrasePlayTick(voice_index_)) * 80 : -1};
  const auto style = UI::melodyRollStyle(voice_index_);
  const MelodyRollCanvas::Frame frame{window, geometry.map, selected, int(root),
      {palette.text, palette.grid, palette.gridDim, palette.secondary, palette.panel},
      synthTabColor(voice_index_), skin.background, skin.cursor, skin.divider, area, skin.live,
      &style, range_ || empty || selected >= 0 ? anchor : -1};
  gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, palette.background);
  gfx.setTextColor(skin.synth(voice_index_));
  gfx.drawText(4, bounds.y + 1, address);
  gfx.setTextColor(palette.text);
  const int keyX = 8 + gfx.textWidth(address);
  if (range_) {
    char low[8], high[8], tag[20];
    const auto dest = range_->target();
    formatNoteName(dest.low, low, sizeof(low));
    formatNoteName(dest.high, high, sizeof(high));
    std::snprintf(tag, sizeof(tag), "%s-%s", low, high);
    gfx.drawText(keyX, bounds.y + 1, tag);
    const int cell = dest.begin % PhraseRuntime::kTicksPerBar / range_->quantum + 1;
    const int lastTick = dest.end - range_->quantum;
    std::snprintf(where, sizeof(where), "%s B%d.%02d-%d.%02d",
                  !preview ? "BLOCK" : range_->action == MelodyRange::Action::Move ? "MOVE" :
                  moved ? "PASTE" : "COPY", dest.begin / PhraseRuntime::kTicksPerBar + 1, cell,
                  lastTick / PhraseRuntime::kTicksPerBar + 1,
                  lastTick % PhraseRuntime::kTicksPerBar / range_->quantum + 1);
  } else if (bar_preview_) {
    gfx.drawText(keyX, bounds.y + 1, "BAR COPY");
  } else {
    const bool hint = !note_settings_open_ && !group;
    const char* label = keyX + gfx.textWidth(keyLabel) <= (hint ? 152 : kNotesTabStripX)
        ? keyLabel : keyLabel + 4;
    gfx.drawText(keyX, bounds.y + 1, label);
    if (hint) {
      gfx.setTextColor(skin.secondary);
      gfx.drawText(153, bounds.y + 1, "CTRL+B");
    }
  }
  gfx.setTextColor(palette.secondary);
  constexpr int infoY = Layout::CONTENT.y + 10;
  gfx.drawText(4, infoY, where);
  if (!note_settings_open_) {
    char hud[16];
    std::snprintf(hud, sizeof(hud), "SNAP %s Z%d", PhraseNotesCursor::gridLabel(phrase_cursor_.grid), zoom);
    UI::publishShellHudLabel(hud);
  }
  for (int i = 0; i < Bank<SynthPattern>::kPatterns; ++i) {
    const bool present = isDx() ? mini_acid_.sceneManager().currentScene().dxMelodies.active(bank * 8 + i) != nullptr
                                : mini_acid_.isMelodySlot(voice_index_, bank, i);
    const char digit[2] = {present || i == slot ? char('1' + i) : '.', 0};
    const int x = 184 + i * 6;
    if (i == slot) gfx.fillRect(x - 1, infoY, 7, 8, cyber ? skin.synth(voice_index_) : skin.chip);
    gfx.setTextColor(i == slot ? (cyber ? skin.background : skin.chipText)
                              : present ? skin.text : skin.secondary);
    gfx.drawText(x, infoY, digit);
  }

  MelodyRollCanvas::grid(gfx, frame);
  const auto drawRegion = [&](MelodyRange::Bounds b, bool dashed) {
    MelodyRollCanvas::region(gfx, frame, {b.begin * 80, b.end * 80, b.low, b.high,
                                          dashed, !range_});
  };
  if (range_ || group || bar_preview_) drawRegion(box, (preview && !moved) || bar_preview_);
  if (moved) {
    drawRegion(range_->target(), true);
    for (int i = 0; i < phrase.count; ++i) {
      if (!box.contains(phrase.events[i])) continue;
      const auto n = noteAt(i);
      MelodyRollCanvas::ghost(gfx, frame, n.start + range_->dt * 80, n.length,
                              n.pitch + range_->dp);
    }
  }
  if (empty && !range_) {
    // An outline distinguishes the pending first note from a sounding event.
    const int row = geometry.map.rowFor(anchor);
    const int x = window.x(window.cursor);
    const int end = window.x(window.cursor + window.quantum, true);
    if (row >= 0 && end > x)
      gfx.drawRect(x, area.top + row * area.height, end - x, area.height, frame.focus);
  }
  bool truncated = false;
  const auto marks = [&](int i, const PhraseNotesView::Note& n) {
    int end = n.start + n.length;
    for (int j = 0; j < phrase.count; ++j) {
      const int next = phrase.events[j].startTick * 80;
      if (next > n.start && next < end) end = next;
    }
    if (i == selected && end < n.start + n.length) truncated = true;
    const auto& e = phrase.events[i];
    return MelodyRollCanvas::Marks{end - n.start, bool(e.flags & PhraseRuntime::kEventAccent),
        !isDx() && bool(e.flags & PhraseRuntime::kEventSlide),
        GroovePuterUndo::StepSettingMarks::melodyNoteHasCustomSettings(e),
        (group || range_) && box.contains(e)};
  };
  const auto overflow = MelodyRollCanvas::draw(gfx, frame, phrase.count, noteAt, marks);
  if (range_ || ((group || bar_preview_) && !note_settings_open_))
    MelodyRollCanvas::cornerCursor(gfx, frame, anchor);
  MelodyRollCanvas::indicators(gfx, frame, overflow);

  const int detailX = std::max(52, 10 + gfx.textWidth(where));
  const int available = 182 - detailX;
  char detail[32];
  if (range_ || group || bar_preview_) {
    const int count = bar_preview_ && SharedMelodyBarClipboard::buffer()
        ? SharedMelodyBarClipboard::buffer()->count : box.count(phrase);
    std::snprintf(detail, sizeof(detail), "%d NOTE%s", count, count == 1 ? "" : "S");
  } else if (selected >= 0) {
    const auto& e = phrase.events[selected];
    char name[8], length[8];
    formatNoteName(e.note, name, sizeof(name));
    constexpr int stepTicks = PhraseRuntime::kTicksPerBar / 16;
    const int ticks = e.durationSubticks / PhraseRuntime::kSubticksPerTick;
    const int tenths = std::max(1, (ticks * 10 + stepTicks / 2) / stepTicks);
    if (tenths >= 100 || tenths % 10 == 0)
      std::snprintf(length, sizeof(length), "%d", (tenths + 5) / 10);
    else
      std::snprintf(length, sizeof(length), "%d.%d", tenths / 10, tenths % 10);
    const bool accent = e.flags & PhraseRuntime::kEventAccent;
    const bool slide = !isDx() && (e.flags & PhraseRuntime::kEventSlide);
    const char* flags = accent && slide ? " A+S" : accent ? " ACC" : slide ? " SLD" : "";
    std::snprintf(detail, sizeof(detail), "%s L%s V%u%s", name, length, unsigned(e.velocity), flags);
    if (truncated && !note_settings_open_ && gfx.textWidth(detail) + gfx.textWidth(" CUT") <= available)
      std::strcat(detail, " CUT");
  } else {
    const auto quantum = PhraseNotesCursor::quantumTicks(phrase_cursor_.grid);
    const unsigned cell = (cursorTick % PhraseRuntime::kTicksPerBar) / quantum;
    char name[8] = "";
    if (empty) formatNoteName(first_note_pitch_, name, sizeof(name));
    std::snprintf(detail, sizeof(detail), "STEP %u%s%s", cell + 1, empty ? " " : "", name);
    const int room = available - gfx.textWidth(detail);
    if (gfx.textWidth("  ENTER ADD") <= room) std::strcat(detail, "  ENTER ADD");
    else if (gfx.textWidth(" ENTER ADD") <= room) std::strcat(detail, " ENTER ADD");
  }
  const int local = mini_acid_.localPitchForDisplay(voice_index_, anchor);
  const bool limit = (empty || selected >= 0) && !group && local != anchor;
  if (limit) {
    char written[8], heard[8];
    formatNoteName(anchor, written, sizeof(written));
    formatNoteName(local, heard, sizeof(heard));
    std::snprintf(detail, sizeof(detail), "MIDI %s GP %s", written, heard);
  }
  gfx.setTextColor(limit ? palette.warning : palette.text);
  gfx.drawText(detailX, infoY, detail);

  if (note_settings_open_) {
    drawNoteSettings(gfx, TimingWindow::kLocalTitleY);
    if (truncated) {
      const char* notice = "STOPPED BY NEXT";
      gfx.setTextColor(palette.warning);
      gfx.drawText(bounds.w - 4 - gfx.textWidth(notice), TimingWindow::kLocalTitleY, notice);
    }
    return;
  }
  if (range_ || bar_preview_) {
    UI::publishShellInfo(bar_preview_ ? "CTRL+L/R BAR  CTRL+V PASTE" :
                         preview ? "ARROWS AIM  CTRL+V APPLY" : "ARROWS CTRL+C COPY CTRL+X MOVE",
                         "ESC OFF");
    return;
  }
  const bool unsaved = !isDx() && mini_acid_.hasUnsavedWorkingMelody(voice_index_);
  const char* action = hearingSaved ? "SAVED AUDIO / WORKING SHOWN" :
                       queued ? "GO QUEUED  ESC CANCEL" :
                       pending ? "NEXT READY  ENTER GO  ESC CANCEL" :
                       group ? "ALT+E SET  BS CLEAR  ESC OFF" :
                       unsaved ? "ALT+ENT SAVE  ALT+BS DISCARD" :
                       hold_active_ ? "" :
                       empty ? "U/D PITCH  ALT+H HELP" :
                       selected >= 0 ? "ALT+L/R LEN  BS DEL  D VARY" :
                                       "D VARY  V LIST  ALT+H HELP";
  UI::publishShellInfo(action, hearingSaved || queued || pending ? "" : "OPT STEPS");
  const bool canCompare = !mini_acid_.isPlaying() && !mini_acid_.songModeEnabled() &&
      !pending && !queued && !GroovePuterMidi::externalClockOwnsTransport() &&
      unsaved && mini_acid_.isMelodySlot(voice_index_, bank, slot);
  UI::drawStandardFooter(gfx, empty ? "L/R MOVE  U/D PITCH" : "L/R PICK  U/D PITCH",
                         canCompare ? "ALT+I COMPARE" :
                         !isDx() && !empty ? "ALT+F ANSWER" : "ALT+J ZOOM");
}

void SynthSequencerPage::drawPhraseList(IGfx& gfx) {
  const auto& bounds = Layout::CONTENT;
  const auto skin = UI::arrangementStyle();
  UI::publishPanel(UI::Panel::Steps);
  gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, skin.background);
  UI::publishShellFeelOverlay(false);

  const auto* melody = readableMelody();
  if (!melody) {
    const bool isMelodyMaterial =
        mini_acid_.activeMaterial(voice_index_).kind ==
        GroovePuterMaterial::MaterialKind::Melody;
    gfx.setTextColor(skin.text);
    gfx.drawText(bounds.x + 4, bounds.y + 20,
                 isMelodyMaterial ? "MELODY UNREADABLE" : "NO MELODY");
    UI::drawStandardFooter(gfx, "CTRL+Z UNDO", "");
    return;
  }
  const auto& phrase = *melody;

  phrase_selection_ = PhraseSelectionState::resolve(phrase, phrase_selection_);
  if (!phrase_selection_.active) {
    phrase_selection_ = PhraseSelectionState::first(phrase);
  }
  gfx.setTextColor(skin.synth(voice_index_));
  char address[32];
  if (isDx()) std::snprintf(address, sizeof(address), "GP DX %c%d", 'A' + editorSlot()/8, editorSlot()%8 + 1);
  else std::snprintf(address, sizeof(address), "GP %c %c%d%s", 'A' + voice_index_,
                'A' + mini_acid_.current303BankIndex(voice_index_),
                mini_acid_.display303LocalPatternIndex(voice_index_) + 1,
                (!isDx() && mini_acid_.hasUnsavedWorkingMelody(voice_index_)) ? "*" : "");
  gfx.drawText(bounds.x + 4, bounds.y, address);
  gfx.setTextColor(skin.secondary);
  gfx.drawText(bounds.x + 60, bounds.y, (!isDx() && mini_acid_.acceptedMelodyAuditionActive(voice_index_))
               ? "SAVED AUDIO / WORKING SHOWN" : "NOTES");

  uint16_t order[PhraseRuntime::kMaxSynthEvents];
  PhraseNotesView::order(order, phrase.count, [&](uint16_t a, uint16_t b) {
    return PhraseSelectionState::precedes(phrase, a, b);
  });

  uint16_t selectedRow = 0;
  for (uint16_t row = 0; row < phrase.count; ++row) {
    if (order[row] == phrase_selection_.eventIndex) selectedRow = row;
  }

  const auto layout = MelodyListView::layout(bounds);
  phrase_list_top_ = PhraseNotesView::scroll(phrase_list_top_, selectedRow, phrase.count);
  const int play = mini_acid_.isPlaying() && phrase.lengthTicks
                       ? int(isDx() ? mini_acid_.dxMelodyTick(phrase.lengthTicks) : mini_acid_.currentPhrasePlayTick(voice_index_)) * 80 : -1;
  MelodyListView::draw(gfx, layout, order, phrase_list_top_, phrase_selection_.eventIndex,
                 phrase.count, phrase.lengthTicks*80, skin.synth(voice_index_), true, melodyBarSelected(),
                 PhraseNotesCursor::focusBar(phrase_cursor_)*PhraseNotesView::bar,
                 [&](int i){ return PhraseNotesView::event(phrase,i); },
                 [&](int i){ return (phrase.events[i].flags & PhraseRuntime::kEventAccent)!=0; }, play, &skin);

  char status[64];
  if (phrase_selection_.active) {
    const auto& event = phrase.events[phrase_selection_.eventIndex];
    char name[8];
    formatNoteName(event.note, name, sizeof(name));
    char length[24];
    formatPhraseLength(
        static_cast<uint16_t>(event.durationSubticks /
                              PhraseRuntime::kSubticksPerTick),
        length, sizeof(length));
    std::snprintf(status, sizeof(status), "%s  %s  V%u", name, length, unsigned(event.velocity));
    gfx.setTextColor(skin.text);
  } else {
    std::snprintf(status, sizeof(status), "NO NOTES YET");
    gfx.setTextColor(skin.secondary);
  }
  gfx.drawText(bounds.x + 4, layout.status, status);

  gfx.setTextColor(skin.secondary);
  std::snprintf(status, sizeof(status), "NOTE %u/%u",
                phrase_selection_.active ? unsigned(selectedRow) + 1 : 0, unsigned(phrase.count));
  gfx.drawText(bounds.x + 4, layout.detail, status);

  UI::publishShellInfo("U/D PICK  L/R PITCH", "V ROLL  OPT STEPS");
  UI::drawStandardFooter(gfx,
                         "SPACE LISTEN/STOP  L/R HIGHER LOWER",
                         "U/D PICK NOTE  ALT+L/R SHORTER LONGER");
}

// A range is local to the current roll. Do not let a later ordinary paste
// resurrect the previously copied bar or send that bar to the linked editor.
void SynthSequencerPage::freezeMelodyRange(bool move) {
  auto& r = *range_;
  if (!r.source().count(r.before)) {
    UI::showToast("EMPTY BLOCK", 900);
    return;
  }
  SharedMelodyBarClipboard::clear(SharedMelodyBarClipboard::Kind::Range);
  r.action = move ? MelodyRange::Action::Move : MelodyRange::Action::Copy;
  r.frozen = true;
}

bool SynthSequencerPage::applyMelodyRange(MelodyRange::Action action, int dt, int dp, bool byKey) {
  using namespace MelodyRange;
  auto& r = *range_;
  std::unique_ptr<Buffer> after(new (std::nothrow) Buffer);
  if (!after) {
    UI::showToast("NO MEMORY", 900);
    return true;
  }
  const auto& key = mini_acid_.sceneManager().currentScene().generatorParams;
  const auto map = [&](int n) {
    return byKey ? ProjectKey::step(n, dp, ProjectKey::pitchClass(key.scaleRoot),
                                    static_cast<ProjectKey::ScaleTypeValue>(key.scale))
                 : n + dp;
  };
  const auto result = byKey ? transpose(r.before, r.source(), map, *after)
                            : prepare(r.before, r.source(), action, dt, dp, *after);
  if (result != Result::Ready) {
    UI::showToast(result == Result::Empty ? "EMPTY BLOCK" :
                  result == Result::Outside ? "OUTSIDE MELODY" :
                  result == Result::Same ? "SAME POSITION" :
                  result == Result::Full ? "MELODY FULL" :
                  result == Result::ChordFull ? "CHORD FULL" :
                  result == Result::Conflict ? "NOTE OVERLAP" : "BLOCK INVALID", 1000);
    return true;
  }
  if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_, r.before, *after)) {
    UI::showToast("BLOCK NOT WRITTEN", 1000);
    return true;
  }
  const bool transpose = !r.frozen && action == Action::Move;
  // A shifted box may now cover unedited neighbours. Drop it in that case
  // so another press cannot silently recruit those notes.
  auto shifted = r.source();
  shifted.low = map(shifted.low);
  shifted.high = map(shifted.high);
  if (transpose && shifted.fits(after->lengthTicks) && shifted.count(*after) == r.source().count(r.before)) {
    r.before = *after;
    r.tipPitch = map(r.tipPitch);
    r.pitch = map(r.pitch);
  } else {
    phrase_cursor_.cell = (r.source().begin + dt) / r.quantum;
    range_.reset();
    chord_focus_event_ = -1;
  }
  UI::showToast(action == Action::Erase ? "BLOCK DELETED  CTRL+Z" :
                action == Action::Copy ? "BLOCK PASTED  CTRL+Z" :
                transpose ? "BLOCK PITCH  CTRL+Z" : "BLOCK MOVED  CTRL+Z", 900);
  return true;
}

bool SynthSequencerPage::handleMelodyRange(UIEvent& e) {
  using namespace MelodyRange;
  const bool down = e.event_type == GROOVEPUTER_KEY_DOWN;
  const bool ctrl = down && e.ctrl && !e.alt && !e.meta && !e.shift;
  const char k = asciiLower(e.key);
  const bool toggle = ctrl && (k == 'b' || e.scancode == GROOVEPUTER_B);
  // The Cardputer HID path sends Shift as a glyph, not a modifier.
  // Alt+J therefore also reaches the existing Shift+J zoom command.
  const bool zoom = down && !e.ctrl && !e.meta && (e.shift != e.alt) &&
                    (k == 'j' || e.scancode == GROOVEPUTER_J);
  if (bar_preview_ && down) {
    const bool cancel = k == 27 || k == '`' || e.scancode == GROOVEPUTER_ESCAPE;
    if (cancel) {
      bar_preview_ = melody_bar_selected_ = false;
      return true;
    }
    if (!UIInput::isLeft(e) && !UIInput::isRight(e) && k != ' ' && !zoom)
      bar_preview_ = false;
  }
  if (!range_ && !toggle) return false;
  if (synth_tab_ != SynthTab::Notes || phrase_view_ != PhraseView::Roll ||
      note_settings_open_ || !usesMelody()) {
    range_.reset();
    return false;
  }
  const auto* live = readableMelody();
  if (!live || (range_ && (range_->slot != editorSlot() ||
                          range_->generation != SceneManager::replaceGeneration() ||
                          !RuntimePhraseEdit::same(range_->before, *live)))) {
    range_.reset();
    UI::showToast("MELODY CHANGED  BLOCK OFF", 1000);
    return true;
  }
  if (toggle && e.repeat) return true;
  if (!range_) {
    if (!RuntimePhraseEdit::validate(*live)) return true;
    phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, live->lengthTicks);
    const int target = editTargetNote();
    const int pitch = target >= 0 ? live->events[target].note :
        roll_view_.valid ? roll_view_.lowPitch + 6 : first_note_pitch_;
    const int tick = PhraseNotesCursor::tick(phrase_cursor_);
    range_.reset(new (std::nothrow) Session{*live, editorSlot(), tick, pitch, tick, pitch,
                                          PhraseNotesCursor::quantumTicks(phrase_cursor_.grid),
                                          SceneManager::replaceGeneration()});
    if (!range_) UI::showToast("NO MEMORY", 900);
    else {
      bar_preview_ = false;
      melody_bar_selected_ = hold_active_ = false;
      roll_view_.scroll = 0;
    }
    return true;
  }
  if (GroovePuterUndoUx::isUndoEvent(e) || (ctrl && (k == 'a' || e.scancode == GROOVEPUTER_A))) {
    range_.reset();
    return false;
  }
  if (!down) {
    if (e.event_type != GROOVEPUTER_APPLICATION_EVENT) return false;
    if (e.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE && !e.y) return false;
    return e.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE ||
           e.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_MOD ||
           e.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_CLEAR ||
           e.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_NUDGE ||
           e.app_event_type == GROOVEPUTER_APP_EVENT_CYCLE_GRID ||
           e.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE;
  }
  const bool plain = !e.alt && !e.ctrl && !e.meta && !e.shift;
  if (toggle || (plain && (k == 27 || k == '`' || e.scancode == GROOVEPUTER_ESCAPE))) {
    range_.reset();
    return true;
  }
  if (zoom || (plain && (k == ' ' || k == '[' || k == ']'))) return false;

  auto& r = *range_;
  if (!r.frozen && ctrl && (k == 'c' || k == 3 || e.scancode == GROOVEPUTER_C ||
                            k == 'x' || k == 24 || e.scancode == GROOVEPUTER_X)) {
    if (!e.repeat) freezeMelodyRange(k == 'x' || k == 24 || e.scancode == GROOVEPUTER_X);
    return true;
  }
  const int nav = UIInput::navCode(e);
  const int dx = (nav == GROOVEPUTER_RIGHT) - (nav == GROOVEPUTER_LEFT);
  const int dy = (nav == GROOVEPUTER_UP) - (nav == GROOVEPUTER_DOWN);
  if ((plain || ctrl) && (dx || dy)) {
    const int ticks = dx * (ctrl ? PhraseRuntime::kTicksPerBar : r.quantum);
    if (r.frozen) {
      if (r.target().shifted(ticks, dy).fits(r.before.lengthTicks)) {
        r.dt += ticks;
        r.dp += dy;
      } else UI::showToast("BLOCK AT EDGE", 750);
    } else if (ctrl && dy) {
      return applyMelodyRange(Action::Move, 0, dy);
    } else {
      r.tip = std::clamp(r.tip + ticks, 0, int(r.before.lengthTicks) - r.quantum);
      r.tipPitch = std::clamp(r.tipPitch + dy, 0, 127);
    }
    return true;
  }
  if (e.repeat) return true;
  if (!r.frozen) {
    if (plain && (k == '\b' || k == 127)) return applyMelodyRange(Action::Erase, 0, 0);
    const int shift = UIInput::melodyPitch(e, false);
    if (plain && shift) return applyMelodyRange(Action::Move, 0, shift, shift == 1 || shift == -1);
  } else if (ctrl && (k == 'v' || k == 22 || e.scancode == GROOVEPUTER_V)) {
    return applyMelodyRange(r.action, r.dt, r.dp);
  }
  UI::showToast("ESC EXITS BLOCK", 800);
  return true;
}

// Ctrl+A selects all notes in the focused bar, Ctrl+C copies the focused bar,
// Ctrl+V replaces the focused bar with it, Ctrl+D copies the focused bar into
// the next bar when that bar is empty.
// Every write goes through the undoable runtime phrase commit.
bool SynthSequencerPage::handleMelodyBarKey(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN || !ui_event.ctrl || ui_event.alt) {
    return false;
  }
  const char lower = ui_event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(ui_event.key)))
      : 0;
  const bool isSelectAll = lower == 'a' || lower == 0x01 || ui_event.scancode == GROOVEPUTER_A;
  // Plain Ctrl+C copies the focused bar; Ctrl+Fn+C copies the whole melody. Fn with any
  // other key is not a melody-bar key.
  const bool isCopy = !ui_event.meta &&
      (lower == 'c' || lower == 0x03 || ui_event.scancode == GROOVEPUTER_C);
  const bool isPaste = lower == 'v' || lower == 0x16 || ui_event.scancode == GROOVEPUTER_V;
  const bool isDup = lower == 'd' || lower == 0x04 || ui_event.scancode == GROOVEPUTER_D;
  // Ctrl+Fn+C copies the whole melody (the clipboard then says MELODY). Ctrl+V pastes
  // whatever the clipboard holds: one bar at the focused bar, or the whole melody
  // from the cursor step.
  const bool isWholeCopy = ui_event.meta &&
      (lower == 'c' || lower == 0x03 || ui_event.scancode == GROOVEPUTER_C);
  if (ui_event.meta && !isWholeCopy) return false;
  if (!isSelectAll && !isCopy && !isPaste && !isDup && !isWholeCopy) return false;

  const auto& phrase = editorPhrase();
  const int bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const int bars = PhraseInstrumentControls::lengthBars(phrase.lengthTicks);
  char msg[32];

  bar_preview_ = false;
  if (isSelectAll) {
    const int count = countEventsInFocusBar();
    if (count == 0) {
      melody_bar_selected_ = false;
      std::snprintf(msg, sizeof(msg), "BAR %d EMPTY", bar + 1);
      UI::showToast(msg, 900);
      return true;
    }
    melody_bar_selected_ = !melody_bar_selected_;
    if (melody_bar_selected_) {
      std::snprintf(msg, sizeof(msg), "BAR %d SELECTED (%d)", bar + 1, count);
    } else {
      std::snprintf(msg, sizeof(msg), "BAR SELECTION OFF");
    }
    UI::showToast(msg, 900);
    return true;
  }

  if (isPaste && SharedMelodyBarClipboard::holdsSteps()) {
    std::snprintf(msg, sizeof(msg), "STEPS > MEL BAR %d: ALT+R", bar + 1);
    UI::showToast(msg, 1400);
    return true;
  }
  if (isCopy || isWholeCopy) SharedMelodyBarClipboard::clear();
  if (isWholeCopy) {
    if (phrase.count == 0) {
      UI::showToast("MELODY EMPTY", 900);
      return true;
    }
    if (!SharedMelodyBarClipboard::storeMelodyFromLocal(phrase)) {
      SharedMelodyBarClipboard::clear();  // a failed store never leaves the old kind behind
      UI::showToast("CANNOT COPY MELODY", 1000);
      return true;
    }
    std::snprintf(msg, sizeof(msg), "COPIED MELODY %d BARS %d NOTES",
                  int(phrase.lengthTicks / PhraseRuntime::kTicksPerBar), int(phrase.count));
    UI::showToast(msg, 900);
    return true;
  }

  if (isPaste && SharedMelodyBarClipboard::holdsMelody()) {
    const auto* clip = SharedMelodyBarClipboard::buffer();
    std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
    if (!clip || !after) {
      UI::showToast("NO MEMORY", 900);
      return true;
    }
    MelodyBarClipboard::PasteStats stats{};
    const uint32_t cursorTick = PhraseNotesCursor::tick(phrase_cursor_);
    const auto pasted = MelodyBarClipboard::preparePasteWhole(phrase, cursorTick, *clip, *after, stats);
    if (pasted != MelodyBarClipboard::Result::Ready) {
      UI::showToast(pasted == MelodyBarClipboard::Result::Full ? "MELODY FULL"
                                                               : "PASTE MELODY: NOT POSSIBLE", 1000);
      return true;
    }
    if (RuntimePhraseEdit::same(phrase, *after)) {
      UI::showToast("PASTE MELODY: NO CHANGE", 900);
      return true;
    }
    if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_, phrase, *after)) {
      UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
      return true;
    }
    // Local counts only: S = notes shortened (cut at the loop end, the span end or the span
    // start, or trimmed to a later same-pitch note), D = 0 (repeats are kept).
    char melodyMsg[64];
    MelodyBarClipboard::formatWholePasteToast(melodyMsg, sizeof(melodyMsg), stats);
    UI::showToast(melodyMsg, 1200);
    return true;
  }

  if (isCopy) {
    std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> slice(
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
    if (!slice) {
      UI::showToast("NO MEMORY", 900);
      return true;
    }
    if (MelodyBarClipboard::copy(phrase, bar, *slice) != MelodyBarClipboard::Result::Ready) {
      UI::showToast("CANNOT COPY: NOTE ACROSS BAR", 1200);
      return true;
    }
    if (!SharedMelodyBarClipboard::takeLocalBar(std::move(slice))) {
      SharedMelodyBarClipboard::clear();
      UI::showToast("CANNOT COPY BAR", 1000);
      return true;
    }
    bar_preview_ = phrase_view_ == PhraseView::Roll;
    std::snprintf(msg, sizeof(msg), "COPIED BAR %d", bar + 1);
    UI::showToast(msg, 800);
    return true;
  }

  if (isPaste) {
    const bool fromSeqtrak =
        SharedMelodyBarClipboard::origin() == SharedMelodyBarClipboard::Origin::SeqtrakMelody;
    const auto* clip = SharedMelodyBarClipboard::buffer();
    if (!clip) {
      UI::showToast("BAR CLIPBOARD EMPTY", 900);
      return true;
    }
    std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
        new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
    if (!after) {
      UI::showToast("NO MEMORY", 900);
      return true;
    }
    const auto pasted = MelodyBarClipboard::preparePaste(phrase, bar, *clip, *after);
    if (pasted != MelodyBarClipboard::Result::Ready || RuntimePhraseEdit::same(phrase, *after)) {
      UI::showToast(pasted == MelodyBarClipboard::Result::CrossingBoundary ?
                    "NOTE ACROSS BAR" : pasted == MelodyBarClipboard::Result::Full ?
                    "PATTERN FULL" : "PASTE BAR: NO CHANGE", 900);
      return true;
    }
    if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_, phrase, *after)) {
      UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
      return true;
    }
    std::snprintf(msg, sizeof(msg),
                  fromSeqtrak ? "PASTED SEQ BAR %d  CTRL+Z" : "PASTED BAR %d  CTRL+Z",
                  bar + 1);
    UI::showToast(msg, 1000);
    return true;
  }

  // Ctrl+D: duplicate the focused bar into the next one.
  const int target = bar + 1;
  if (target >= bars) {
    UI::showToast("NO NEXT BAR  L ADDS ONE", 1100);
    return true;
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> source(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!source || !after) {
    UI::showToast("NO MEMORY", 900);
    return true;
  }
  if (MelodyBarClipboard::copy(phrase, bar, *source) != MelodyBarClipboard::Result::Ready) {
    UI::showToast("CANNOT COPY BAR", 1000);
    return true;
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> next(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!next || MelodyBarClipboard::copy(phrase, target, *next) != MelodyBarClipboard::Result::Ready) {
    UI::showToast("CANNOT READ NEXT BAR", 1000);
    return true;
  }
  if (next->count != 0) {
    std::snprintf(msg, sizeof(msg), "BAR %d NOT EMPTY", target + 1);
    UI::showToast(msg, 1000);
    return true;
  }
  if (MelodyBarClipboard::preparePaste(phrase, target, *source, *after) !=
          MelodyBarClipboard::Result::Ready || RuntimePhraseEdit::same(phrase, *after)) {
    UI::showToast("DUPLICATE: NO CHANGE", 900);
    return true;
  }
  if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_, phrase, *after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
    return true;
  }
  std::snprintf(msg, sizeof(msg), "BAR %d -> BAR %d  CTRL+Z", bar + 1, target + 1);
  UI::showToast(msg, 1000);
  return true;
}

// D auditions one variation of the original bar at a time. Keep the working
// phrase outside the bar live, even if edits there changed the event indices.
bool SynthSequencerPage::varyMelodyBar() {
  using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
  const auto& phrase = editorPhrase();
  const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  char msg[32];
  if (!MelodyBarVary::barHasEvents(phrase, bar)) {
    std::snprintf(msg, sizeof(msg), "BAR %d EMPTY", bar + 1);
    UI::showToast(msg, 900);
    return true;
  }

  std::unique_ptr<Buffer> before(new (std::nothrow) Buffer(phrase));
  std::unique_ptr<Buffer> variant(new (std::nothrow) Buffer());
  if (!before || !variant) {
    UI::showToast("NO MEMORY", 900);
    return true;
  }
  const auto& key = mini_acid_.sceneManager().currentScene().generatorParams;
  const uint8_t root = ProjectKey::pitchClass(key.scaleRoot);
  const auto scale = static_cast<ProjectKey::ScaleTypeValue>(key.scale);
  const bool guardDownbeat = mini_acid_.genreManager().generativeMode() == GenerativeMode::FunkSoul;
  const auto sameOwner = [&]() {
    return vary_slot_ == editorSlot() &&
           vary_project_ == PatternPagingService::currentProjectName() &&
           vary_generation_ == SceneManager::replaceGeneration() &&
           usesMelody();
  };
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;
  const auto nextInBar = [&](const Buffer& buf, uint16_t i) {
    while (i < buf.count && (buf.events[i].startTick < lo || buf.events[i].startTick >= hi)) ++i;
    return i;
  };
  const auto matches = [&](uint8_t kind) {
    MelodyBarVary::varyBarInto(*variant, *vary_original_, bar, kind, root, scale, guardDownbeat);
    uint16_t i = nextInBar(*before, 0), j = nextInBar(*variant, 0);
    while (i < before->count && j < variant->count) {
      if (std::memcmp(&before->events[i], &variant->events[j], sizeof(before->events[i])) != 0) {
        return false;
      }
      i = nextInBar(*before, i + 1);
      j = nextInBar(*variant, j + 1);
    }
    return i == before->count && j == variant->count;
  };

  // Runtime Undo toggles a single pair. Only those two stages can be live.
  // Recognising arbitrary other variations would mistake a manual edit for D.
  uint8_t stage = MelodyBarVary::Original;
  if (vary_original_ && vary_bar_ == bar && sameOwner()) {
    if (matches(vary_stage_)) {
      stage = vary_stage_;
    } else if (GroovePuterUndo::undoOwner().nextIsRedo() && matches(vary_previous_stage_)) {
      stage = vary_previous_stage_;
    }
  }
  if (!vary_original_) {
    vary_original_.reset(new (std::nothrow) Buffer());
    if (!vary_original_) {
      UI::showToast("NO MEMORY", 900);
      return true;
    }
  }

  // Rebuild the input before varying. A neighbouring note may now sustain
  // into this bar and block an earlier attack, or leave more room for one.
  *variant = *before;
  if (stage != MelodyBarVary::Original) {
    uint16_t j = nextInBar(*vary_original_, 0);
    for (uint16_t i = nextInBar(*variant, 0); i < variant->count; i = nextInBar(*variant, i + 1)) {
      variant->events[i] = vary_original_->events[j];
      j = nextInBar(*vary_original_, j + 1);
    }
  }
  vary_original_.swap(variant);
  vary_bar_ = bar;
  vary_slot_ = editorSlot();
  vary_project_ = PatternPagingService::currentProjectName();
  vary_generation_ = SceneManager::replaceGeneration();

  for (uint8_t offset = 1; offset <= MelodyBarVary::kVariants; ++offset) {
    const uint8_t next = (stage + offset) % MelodyBarVary::kVariants;
    MelodyBarVary::varyBarInto(*variant, *vary_original_, bar, next, root, scale, guardDownbeat);
    if (RuntimePhraseEdit::same(*variant, *before) ||
        (next != MelodyBarVary::Original && RuntimePhraseEdit::same(*variant, *vary_original_)) ||
        !RuntimePhraseEdit::validate(*variant)) continue;
    // Check the slot under the same guard as the commit. Identical phrases
    // in two slots would otherwise pass the before-image check.
    bool committed = false;
    audio_guard_([&]() {
      if (!sameOwner()) return;
      committed = commitRuntimePhraseEditWithUndo(
          mini_acid_, AudioGuard{}, voice_index_, *before, *variant);
    });
    if (!committed) {
      vary_original_.reset();
      UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
      return true;
    }
    vary_previous_stage_ = stage;
    vary_stage_ = next;
    if (next == MelodyBarVary::Original) {
      std::snprintf(msg, sizeof(msg), "BAR %d VARY ORIGINAL", bar + 1);
    } else {
      std::snprintf(msg, sizeof(msg), "BAR %d VARY %d/%d %s", bar + 1, next,
                    static_cast<int>(MelodyBarVary::kVariants) - 1, MelodyBarVary::name(next));
    }
    UI::showToast(msg, 1000);
    return true;
  }
  vary_original_.reset();
  UI::showToast("NO CHANGE", 900);
  return true;
}

bool SynthSequencerPage::handleMelodySlotKey(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN || ui_event.alt ||
      ui_event.ctrl || ui_event.meta) {
    return false;
  }
  if (!isDx() && mini_acid_.songModeEnabled()) return false;

  const char lower = ui_event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(ui_event.key)))
      : 0;
  if (isDx()) {
    if (lower != 'b' && ui_event.scancode != GROOVEPUTER_B &&
        qwertyToPatternIndex(lower) < 0 && scancodeToPatternIndex(ui_event.scancode) < 0) return false;
    const int previous = editorSlot();
    pattern_page_->syncSongPatternContext();
    const bool handled = MultiPage::handleEvent(ui_event);
    if (previous != editorSlot()) resetDxSelection();
    return handled;
  }
  int bank = mini_acid_.current303BankIndex(voice_index_);
  int pattern = mini_acid_.display303LocalPatternIndex(voice_index_);
  if (lower == 'b' || ui_event.scancode == GROOVEPUTER_B) {
    bank = (bank + 1) % kBankCount;
  } else {
    int target = qwertyToPatternIndex(lower);
    if (target < 0) target = scancodeToPatternIndex(ui_event.scancode);
    if (target < 0) return false;
    pattern = target;
  }
  // STEPS keeps its regular navigation unless the destination is a Melody.
  // Load that slot before moving, so a failed read leaves the old part intact.
  if (mini_acid_.currentSequencedSource(voice_index_) == MiniAcid::SequencedSource::Pattern) {
    if (!mini_acid_.isMelodySlot(voice_index_, bank, pattern)) return false;
    if (mini_acid_.hasModifiedWorking303Pattern(voice_index_)) {
      UI::showToast("SAVE STEPS FIRST", 1200);
      return true;
    }
  }
  return switchToMelodySlot(bank, pattern);
}

// Ctrl+Left/Right on MELODY: the cursor jumps to the previous/next bar.
bool SynthSequencerPage::jumpPhraseBar(int direction) {
  melody_bar_selected_ = false;
  const auto& phrase = editorPhrase();
  phrase_cursor_ = PhraseInstrumentControls::jumpBar(
      phrase_cursor_, direction, phrase.lengthTicks);
  char toast[32];
  std::snprintf(toast, sizeof(toast), "MELODY BAR %u/%u",
                static_cast<unsigned>(PhraseNotesCursor::focusBar(phrase_cursor_) + 1),
                static_cast<unsigned>(
                    PhraseInstrumentControls::lengthBars(phrase.lengthTicks)));
  UI::showToast(toast, 900);
  return true;
}

bool SynthSequencerPage::switchToMelodySlot(int bank, int pattern) {
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> melody(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!melody) {
    UI::showToast("MELODY LOAD FAILED", 1200);
    return true;
  }

  using Result = MiniAcid::MelodySlotResult;
  switch (mini_acid_.prepareMelodySlot(voice_index_, bank, pattern, *melody)) {
    case Result::AlreadyCurrent:
      return true;
    case Result::NoMelody:
      return selectStepsSlot(bank, pattern);
    case Result::Unsaved:
      UI::showToast("ALT+ENTER SAVE", 1200);
      return true;
    case Result::LoadFailed:
    case Result::Unavailable:
      UI::showToast("MELODY LOAD FAILED", 1200);
      return true;
    case Result::Ready:
      break;
  }

  bool activated = false;
  const auto apply = [&]() {
    activated = mini_acid_.activateMelodySlot(voice_index_, bank, pattern, *melody);
  };
  if (audio_guard_) audio_guard_(apply);
  else apply();
  if (activated) vary_original_.reset();
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  phrase_cursor_ = PhraseNotesCursor::clamp(
      phrase_cursor_, editorPhrase().lengthTicks);

  char toast[20];
  std::snprintf(toast, sizeof(toast), "MELODY %c%d",
                static_cast<char>('A' + bank), pattern + 1);
  UI::showToast(activated ? toast : "MELODY LOAD FAILED", 900);
  return true;
}

// Adds one sound at the cursor (or the next free cell after a selected sound) and moves the cursor
// on. pitch < 0 continues the melody; an external keyboard passes the played pitch and velocity.
bool SynthSequencerPage::insertAtCursor(int pitch, uint8_t velocity) {
  const auto& phrase = editorPhrase();
  phrase_cursor_ = PhraseNotesCursor::clamp(
      phrase_cursor_, phrase.lengthTicks);

  const uint16_t step = RuntimePhraseEdit::gridTicks(phrase_cursor_.grid);
  uint16_t target = PhraseNotesCursor::tick(phrase_cursor_);
  const PhraseNotesSelection::Selection anchor =
      PhraseNotesSelection::deriveInCell(phrase, target, step);
  if (anchor.active && step > 0) {
    // After the whole selected sound: a held (longer) note's tail cells are
    // not free, or the next key would start inside it.
    const auto& selected = phrase.events[anchor.eventIndex];
    const uint32_t endTick =
        (static_cast<uint32_t>(selected.startTick) * PhraseRuntime::kSubticksPerTick +
         selected.durationSubticks + PhraseRuntime::kSubticksPerTick - 1u) /
        PhraseRuntime::kSubticksPerTick;
    const uint32_t afterEnd = (endTick + step - 1u) / step * step;
    target = static_cast<uint16_t>(std::min<uint32_t>(
        std::max<uint32_t>(selected.startTick + step, afterEnd), UINT16_MAX));
    while (target < phrase.lengthTicks) {
      bool occupied = false;
      for (uint16_t i = 0; i < phrase.count; ++i) {
        if (phrase.events[i].startTick / step == target / step) {
          occupied = true;
          break;
        }
      }
      if (!occupied) break;
      target = static_cast<uint16_t>(target + step);
    }
    if (target >= phrase.lengthTicks) {
      target = PhraseNotesCursor::tick(phrase_cursor_);
    }
  }

  if (pitch < 0 && !phrase.count) pitch = first_note_pitch_;
  PhraseNotesInsertEdit::Prepared prepared{};
  const auto result = PhraseNotesInsertEdit::prepare(
      phrase, target, phrase_cursor_.grid, prepared, pitch, velocity);
  if (result != PhraseNotesInsertEdit::Result::Ready) {
    const char* why = "ADD FAILED";
    if (result == PhraseNotesInsertEdit::Result::Occupied) {
      why = "NOTE ALREADY HERE";
    } else if (result == PhraseNotesInsertEdit::Result::Full) {
      why = "MELODY FULL";
    }
    UI::showToast(why, 900);
    return true;
  }

  const bool committed = commitRuntimePhraseEditWithUndo(
      mini_acid_, audio_guard_, voice_index_, prepared.before, prepared.after);

  if (committed && step > 0) {
    phrase_cursor_.cell = static_cast<uint8_t>(target / step);
    phrase_cursor_ = PhraseNotesCursor::clamp(
        phrase_cursor_, phrase.lengthTicks);
  }
  UI::showToast(committed ? "NOTE ADDED" : "CHANGED MEANWHILE, TRY AGAIN", 900);
  return true;
}

bool SynthSequencerPage::repeatsAltVertical() const {
  return synth_tab_ == SynthTab::Notes &&
         usesMelody();
}

const char* SynthSequencerPage::helpAnchor() const {
  return repeatsAltVertical() ? "--- MELODY" : nullptr;
}

SynthSequencerPage::~SynthSequencerPage() {
  StepCapture::forget(this);
}

bool SynthSequencerPage::handleExternalNote(uint8_t note, uint8_t velocity) {
  if (velocity && (synth_tab_ != SynthTab::Notes ||
      !usesMelody())) {
    return false;
  }
  const auto guarded = [&](auto&& body) {
    if (audio_guard_) audio_guard_(body);
    else body();
  };
  if (velocity == 0) {
    if (external_audition_note_ != static_cast<int16_t>(note)) return false;
    if (!isDx()) guarded([&]() { mini_acid_.liveNoteOff(voice_index_, note); });
    external_audition_note_ = -1;
    StepCapture::forget(this);
    hold_active_ = false;
    return true;
  }
  // A chord is keys held together: the previous key must still be down.
  const bool previousHeld = external_audition_note_ >= 0;
  if (external_audition_note_ >= 0) {
    const uint8_t previous = static_cast<uint8_t>(external_audition_note_);
    if (!isDx()) guarded([&]() { mini_acid_.liveNoteOff(voice_index_, previous); });
    external_audition_note_ = -1;
  }
  // Keys pressed together arrive as NoteOns a few ms apart: they become one
  // chord on the first key's cell instead of an arpeggio across cells. A key
  // played after the previous one was released is the next step, however fast.
  const uint32_t now = millis();
  if (!(previousHeld && last_recorded_note_ >= 0 &&
        PhraseChordFocus::sameChordOnset(last_recorded_ms_, now) &&
        joinRecordedChord(note, velocity))) {
    const uint16_t countBefore = editorPhrase().count;
    insertAtCursor(note, velocity);
    const bool inserted =
        editorPhrase().count > countBefore;
    rememberRecordedNote(note);
    // A chord joined above keeps the first key's hold; a new note starts one.
    // Only a note this key just added may grow: its Undo receipt is the one
    // a held note's growth relies on (see extendHeldNote).
    hold_active_ = inserted && last_recorded_note_ >= 0;
    hold_press_ms_ = now;
    hold_grown_cells_ = 0;
  }
  last_recorded_ms_ = now;
  if (!isDx()) guarded([&]() { mini_acid_.liveNoteOn(voice_index_, note, velocity); });
  external_audition_note_ = static_cast<int16_t>(note);
  StepCapture::forget(this);
  if (StepCapture::offered && static_cast<unsigned>(voice_index_) < std::size(StepCapture::slots)) {
    StepCapture::slots[voice_index_] = {this, [](void* page, uint8_t pitch) {
      static_cast<SynthSequencerPage*>(page)->handleExternalNote(pitch, 0);
    }, *StepCapture::offered};
  }
  return true;
}

void SynthSequencerPage::rememberRecordedNote(uint8_t note) {
  const auto& phrase = editorPhrase();
  const uint16_t cell = PhraseNotesCursor::tick(phrase_cursor_);
  const uint16_t cellTicks = PhraseNotesCursor::quantumTicks(phrase_cursor_.grid);
  last_recorded_note_ = -1;
  for (uint16_t i = 0; i < phrase.count; ++i) {
    const auto& event = phrase.events[i];
    if (event.note == note && event.startTick >= cell &&
        event.startTick < cell + cellTicks) {
      last_recorded_note_ = static_cast<int16_t>(note);
      last_recorded_start_ = event.startTick;
      return;
    }
  }
}

bool SynthSequencerPage::joinRecordedChord(uint8_t note, uint8_t velocity) {
  const auto& phrase = editorPhrase();
  int base = -1;
  for (uint16_t i = 0; i < phrase.count; ++i) {
    if (phrase.events[i].startTick == last_recorded_start_ &&
        phrase.events[i].note == static_cast<uint8_t>(last_recorded_note_)) {
      base = i;
      break;
    }
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) return false;
  int added = -1;
  const auto result =
      PhraseChordFocus::prepareAddNote(phrase, base, note, velocity, *after, added);
  if (result == PhraseChordFocus::AddResult::AlreadyInChord) return true;
  if (result != PhraseChordFocus::AddResult::Ready) {
    if (result == PhraseChordFocus::AddResult::Full) {
      UI::showToast("MELODY FULL", 1200);
      return true;
    }
    return false;
  }
  if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       phrase, *after)) {
    return false;
  }
  UI::showToast("CHORD NOTE ADDED", 700);
  return true;
}

// Pitch button of the external keyboard on the MELODY notes tab: the cursor goes one cell left/right
// through the same path as the arrow keys.
bool SynthSequencerPage::handleExternalNudge(int direction) {
  if (synth_tab_ != SynthTab::Notes ||
      !usesMelody()) {
    return false;
  }
  UIEvent arrow{};
  arrow.event_type = GROOVEPUTER_KEY_DOWN;
  arrow.scancode = direction < 0 ? GROOVEPUTER_LEFT : GROOVEPUTER_RIGHT;
  return handlePhraseNotesEvent(arrow);
}

// Mod button of the external keyboard on the MELODY notes tab: delete the sound under the cursor
// through the Backspace path (the same edit, toast and Undo).
bool SynthSequencerPage::handleExternalMod() {
  if (synth_tab_ != SynthTab::Notes ||
      !usesMelody()) {
    return false;
  }
  UIEvent backspace{};
  backspace.event_type = GROOVEPUTER_KEY_DOWN;
  backspace.key = '\b';
  return handlePhraseNotesEvent(backspace);
}

// Selecting a slot never creates material. Alt+N starts an empty Melody,
// Alt+R copies the selected pattern and Alt+Enter accepts a deliberate edit.
bool SynthSequencerPage::selectStepsSlot(int bank, int pattern) {
  bool moved = false;
  const auto apply = [&]() {
    moved = mini_acid_.tryManual303TargetSwitch(voice_index_, bank, pattern);
    if (moved) {
      mini_acid_.publishActiveMaterial(voice_index_, editorSlot(),
                                       GroovePuterMaterial::MaterialKind::Pattern);
    }
  };
  if (audio_guard_) audio_guard_(apply);
  else apply();
  if (!moved) {
    UI::showToast("SLOT BUSY  ALT+ENTER SAVE", 1400);
    return true;
  }
  vary_original_.reset();
  hold_active_ = false;
  pattern_page_->resetInputModes();
  pattern_page_->clearSelection();
  pattern_page_->setContext(pattern_page_->activePatternStep());
  char toast[32];
  std::snprintf(toast, sizeof(toast), "STEPS %c%c  ALT+N NEW MELODY",
                'A' + bank, '1' + pattern);
  UI::showToast(toast, 1400);
  return true;
}

bool SynthSequencerPage::newEmptyMelody() {
  if (isDx()) return selectDxSource(true);
  const bool onMelody = usesMelody();
  if (mini_acid_.hasUnsavedWorkingMelody(voice_index_)) {
    UI::showToast(onMelody ? "ALT+ENTER SAVE OR ALT+BKSP FIRST"
                            : "ALT+R RETURN TO DRAFT", 1400);
    return true;
  }
  if (!onMelody) {
    const bool hasMelody =
        mini_acid_.retainedWorkingMelody(voice_index_) != nullptr ||
        mini_acid_.isMelodySlot(voice_index_,
                                mini_acid_.current303BankIndex(voice_index_),
                                mini_acid_.display303LocalPatternIndex(voice_index_));
    // No Melody: build the empty one directly so Undo's "before" is no Melody,
    // not a copy of the steps. An existing Melody is only switched to.
    const bool failed = hasMelody
        ? PhraseSourceToggle::toggle(mini_acid_, audio_guard_, voice_index_) ==
              PhraseSourceToggle::Result::Rejected
        : !PhraseSourceToggle::newEmptyMelody(mini_acid_, audio_guard_, voice_index_);
    if (failed ||
        !usesMelody()) {
      UI::showToast("MELODY FAILED", 1500);
      return true;
    }
  }
  if (mini_acid_.currentPhraseBuffer(voice_index_).count > 0) {
    PhraseNotesClearEdit::Prepared prepared{};
    if (PhraseNotesClearEdit::prepare(editorPhrase(),
                                      prepared) !=
            PhraseNotesClearEdit::Result::Ready ||
        !commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                         prepared.before, prepared.after)) {
      UI::showToast("MELODY FAILED", 1500);
      return true;
    }
  }
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  phrase_cursor_ = PhraseNotesCursor::clamp(
      phrase_cursor_, editorPhrase().lengthTicks);
  phrase_view_ = PhraseView::Roll;
  first_note_pitch_ = PhraseNotesInsertEdit::kFallbackNote;
  roll_view_.invalidate();
  vary_original_.reset();
  char toast[40];
  std::snprintf(toast, sizeof(toast), "NEW MELODY %c%d  ALT+ENTER SAVE",
                static_cast<char>('A' + mini_acid_.current303BankIndex(voice_index_)),
                mini_acid_.display303LocalPatternIndex(voice_index_) + 1);
  UI::showToast(toast, 1600);
  return true;
}

int SynthSequencerPage::chordFocusInCell() const {
  const auto& phrase = editorPhrase();
  // List view: the selected row is the authority. A cell cannot tell apart
  // two notes starting on the same tick, a row can; every edit (Backspace,
  // Alt+Left/Right, pitch, Alt+A, C, H) then acts on exactly the chosen note.
  if (phrase_view_ == PhraseView::List) {
    const PhraseSelectionState::State listed =
        PhraseSelectionState::resolve(phrase, phrase_selection_);
    return listed.active ? static_cast<int>(listed.eventIndex) : -1;
  }
  const uint16_t cell = PhraseNotesCursor::tick(phrase_cursor_);
  const uint16_t cellTicks = PhraseNotesCursor::quantumTicks(phrase_cursor_.grid);
  return PhraseChordFocus::valid(phrase, cell, cellTicks, chord_focus_event_)
             ? chord_focus_event_
             : -1;
}

// C on MELODY: the next note of the chord in the cursor cell, low to high.
bool SynthSequencerPage::cycleChordFocus() {
  const auto& phrase = editorPhrase();
  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  uint8_t position = 0;
  uint8_t total = 0;
  const int next = PhraseChordFocus::next(
      phrase, PhraseNotesCursor::tick(phrase_cursor_),
      PhraseNotesCursor::quantumTicks(phrase_cursor_.grid), chordFocusInCell(),
      &position, &total);
  if (next < 0) {
    UI::showToast(total == 0 ? "NO NOTE  A ADDS A CHORD NOTE" : "ONE NOTE  A ADDS ONE",
                  1200);
    return true;
  }
  chord_focus_event_ = static_cast<int16_t>(next);
  phrase_selection_ = PhraseSelectionState::at(phrase, static_cast<uint16_t>(next));
  char name[8];
  formatNoteName(phrase.events[next].note, name, sizeof(name));
  char toast[28];
  std::snprintf(toast, sizeof(toast), "CHORD %u/%u %s",
                static_cast<unsigned>(position + 1), static_cast<unsigned>(total),
                name);
  UI::showToast(toast, 900);
  return true;
}

// A on MELODY: a chord tone a third above the chord at the cursor, focused so
// Up/Down set its pitch straight away.
bool SynthSequencerPage::addChordTone() {
  const auto& phrase = editorPhrase();
  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  int base = chordFocusInCell();
  if (base < 0) {
    const PhraseNotesSelection::Selection inCell = PhraseNotesSelection::deriveInCell(
        phrase, PhraseNotesCursor::tick(phrase_cursor_),
        PhraseNotesCursor::quantumTicks(phrase_cursor_.grid));
    const uint16_t cell = PhraseNotesCursor::tick(phrase_cursor_);
    if (inCell.active && phrase.events[inCell.eventIndex].startTick >= cell) {
      base = inCell.eventIndex;
    }
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("EDIT FAILED", 1000);
    return true;
  }
  int added = -1;
  const auto& key = mini_acid_.sceneManager().currentScene().generatorParams;
  switch (PhraseChordFocus::prepareAddTone(
      phrase, base, *after, added, static_cast<uint8_t>((key.scaleRoot % 12 + 12) % 12),
      static_cast<GroovePuterRhythm::ScaleTypeValue>(key.scale))) {
    case PhraseChordFocus::AddResult::NoTarget:
      UI::showToast("NO NOTE STARTS HERE", 1000);
      return true;
    case PhraseChordFocus::AddResult::Full:
      UI::showToast("MELODY FULL", 1200);
      return true;
    case PhraseChordFocus::AddResult::PitchLimit:
      UI::showToast("PITCH LIMIT", 900);
      return true;
    case PhraseChordFocus::AddResult::Invalid:
    case PhraseChordFocus::AddResult::AlreadyInChord:
    case PhraseChordFocus::AddResult::NoChord:
    case PhraseChordFocus::AddResult::Blocked:
      UI::showToast("EDIT FAILED", 1000);
      return true;
    case PhraseChordFocus::AddResult::Ready:
      break;
  }
  const bool wasSingle = after->count == phrase.count + 2u;
  const uint8_t rootNote = base >= 0 ? phrase.events[base].note : 0;
  if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       phrase, *after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
    return true;
  }
  chord_focus_event_ = static_cast<int16_t>(added);
  const auto& now = editorPhrase();
  phrase_selection_ = PhraseSelectionState::at(now, static_cast<uint16_t>(added));
  char name[8];
  formatNoteName(now.events[added].note, name, sizeof(name));
  char toast[48];
  if (wasSingle) {
    char low[8], mid[8];
    formatNoteName(rootNote, low, sizeof(low));
    formatNoteName(now.events[added - 1].note, mid, sizeof(mid));
    // A root outside the key gives a chord that sounds off (E in C Dorian
    // makes E G Bb); say so instead of moving the note behind the user's back.
    const bool rootInKey = ProjectKey::inScale(
        rootNote, ProjectKey::pitchClass(key.scaleRoot),
        static_cast<ProjectKey::ScaleTypeValue>(key.scale));
    if (rootInKey) {
      std::snprintf(toast, sizeof(toast), "CHORD %s %s %s  ALT+C ARP", low, mid, name);
    } else {
      std::snprintf(toast, sizeof(toast), "CHORD %s %s %s  %s OFF KEY", low, mid,
                    name, low);
    }
  } else {
    std::snprintf(toast, sizeof(toast), "CHORD + %s  UP/DN PITCH", name);
  }
  UI::showToast(toast, 1400);
  return true;
}

bool SynthSequencerPage::arpeggiateChord() {
  const auto& phrase = editorPhrase();
  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("EDIT FAILED", 1000);
    return true;
  }
  uint16_t steps = 0;
  const auto result = PhraseChordFocus::prepareArpeggio(
      phrase, PhraseNotesCursor::tick(phrase_cursor_),
      PhraseNotesCursor::quantumTicks(phrase_cursor_.grid),
      RuntimePhraseEdit::gridTicks(phrase_cursor_.grid), *after, steps);
  if (result != PhraseChordFocus::AddResult::Ready) {
    const char* why = "EDIT FAILED";
    if (result == PhraseChordFocus::AddResult::NoChord) why = "NO CHORD HERE  H MAKES ONE";
    char needs[32];
    if (result == PhraseChordFocus::AddResult::Blocked) {
      std::snprintf(needs, sizeof(needs), "ARP NEEDS %u FREE STEPS",
                    static_cast<unsigned>(steps));
      why = needs;
    }
    else if (result == PhraseChordFocus::AddResult::Full) why = "MELODY FULL";
    UI::showToast(why, 1400);
    return true;
  }
  if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       phrase, *after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
    return true;
  }
  chord_focus_event_ = -1;
  char toast[32];
  std::snprintf(toast, sizeof(toast), "ARP %u NOTES  CTRL+Z UNDO",
                static_cast<unsigned>(steps));
  UI::showToast(toast, 1400);
  return true;
}

bool SynthSequencerPage::clearMelody() {
  if (synth_tab_ != SynthTab::Notes ||
      !usesMelody()) {
    return false;
  }
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  PhraseNotesClearEdit::Prepared prepared{};
  const auto result =
      PhraseNotesClearEdit::prepare(editorPhrase(), prepared);
  if (result != PhraseNotesClearEdit::Result::Ready) {
    UI::showToast(result == PhraseNotesClearEdit::Result::NothingToClear ? "MELODY IS EMPTY"
                                                                           : "CLEAR FAILED",
                  900);
    return true;
  }
  const bool committed = commitRuntimePhraseEditWithUndo(
      mini_acid_, audio_guard_, voice_index_, prepared.before, prepared.after);
  UI::showToast(committed ? "MELODY CLEARED  CTRL+Z UNDO" : "CHANGED MEANWHILE, TRY AGAIN", 1400);
  return true;
}

bool SynthSequencerPage::handlePhraseNotesEvent(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN || ui_event.meta) {
    return false;
  }

  const int nav = UIInput::navCode(ui_event);
  const auto& phrase = editorPhrase();
  const char lower = ui_event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(ui_event.key)))
      : 0;
  // Ctrl is reserved for bar navigation and copy/paste here; the only Ctrl
  // key handled below is Ctrl+G, the grid-step cycle (see the G branch).
  const bool ctrlGridStep =
      ui_event.ctrl && !ui_event.alt && (lower == 'g' || ui_event.scancode == GROOVEPUTER_G);
  if (ui_event.ctrl && !ctrlGridStep) {
    return false;
  }

  if (lower == 'l' || ui_event.scancode == GROOVEPUTER_L) {
    const int direction = ui_event.alt ? -1 : +1;
    const auto outcome = PhraseInstrumentControls::applyLengthChangeDetailed(
        phrase, direction, [&](uint8_t bars) {
          if (isDx()) {
            auto after = std::unique_ptr<DxMelodyBank::Buffer>(new (std::nothrow) DxMelodyBank::Buffer(phrase));
            if (!after) return false;
            after->lengthTicks = bars * PhraseRuntime::kTicksPerBar;
            return commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_, phrase, *after);
          }
          bool committed = false;
          const auto apply = [&]() {
            committed = mini_acid_.setPhraseLength(voice_index_, bars);
          };
          if (audio_guard_) audio_guard_(apply);
          else apply();
          return committed;
        });
    const auto& after = editorPhrase();
    phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, after.lengthTicks);
    char toast[32];
    if (outcome.result == PhraseInstrumentControls::LengthChangeResult::Changed) {
      std::snprintf(toast, sizeof(toast), "MELODY LENGTH %uB",
                    static_cast<unsigned>(
                        PhraseInstrumentControls::lengthBars(after.lengthTicks)));
      UI::showToast(toast, 1000);
    } else if (outcome.result ==
               PhraseInstrumentControls::LengthChangeResult::WouldTruncateEvent) {
      std::snprintf(toast, sizeof(toast), "NOTES BEYOND %uB",
                    static_cast<unsigned>(outcome.targetBars));
      UI::showToast(toast, 1400);
    } else if (outcome.result ==
               PhraseInstrumentControls::LengthChangeResult::Unchanged) {
      UI::showToast(direction > 0 ? "MAX 8 BARS" : "MIN 1 BAR", 1000);
    } else {
      UI::showToast("LENGTH FAILED", 1000);
    }
    return true;
  }

  // [ / ] are not taken here: as on every page they switch the workflow page
  // (owner, 0.9.17). Melodies are picked with Q..I and B; bars with
  // Ctrl+Left/Right.
  const bool isEscape = (ui_event.scancode == GROOVEPUTER_ESCAPE) ||
                        (ui_event.key == 0x1B) || (ui_event.key == '`');
  if (isEscape && !ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      melody_bar_selected_) {
    melody_bar_selected_ = false;
    UI::showToast("BAR SELECTION OFF", 800);
    return true;
  }

  const bool isBackspace = ui_event.key == '\b' || ui_event.key == 0x7F;

  if (ui_event.key == '\n' && !ui_event.alt) {
    melody_bar_selected_ = false;
    return insertAtCursor(-1, PhraseNotesInsertEdit::kInsertVelocity);
  }

  if (isBackspace && !ui_event.alt) {
    phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
    PhraseNotesDeleteEdit::Prepared prepared{};
    const bool barSel = melodyBarSelected();
    const uint8_t focusBar = PhraseNotesCursor::focusBar(phrase_cursor_);
    const int chordNote = chordFocusInCell();
    const auto result = barSel
        ? PhraseNotesDeleteEdit::prepareBar(phrase, focusBar, prepared)
        : (chordNote >= 0
               ? PhraseNotesDeleteEdit::prepareSelected(
                     phrase, static_cast<uint16_t>(chordNote), prepared)
               : (editTargetNote() >= 0
                      ? PhraseNotesDeleteEdit::prepareSelected(
                            phrase, static_cast<uint16_t>(editTargetNote()), prepared)
                      : PhraseNotesDeleteEdit::prepare(
                            phrase, PhraseNotesCursor::tick(phrase_cursor_), prepared)));
    chord_focus_event_ = -1;  // indices after it shift
    if (barSel) melody_bar_selected_ = false;
    if (result != PhraseNotesDeleteEdit::Result::Ready) {
      UI::showToast(
          result == PhraseNotesDeleteEdit::Result::NoTarget
              ? "NO NOTE"
              : "DELETE FAILED",
          900);
      return true;
    }

    const bool committed = commitRuntimePhraseEditWithUndo(
        mini_acid_, audio_guard_, voice_index_, prepared.before, prepared.after);

    if (barSel && committed) {
      char msg[32];
      std::snprintf(msg, sizeof(msg), "BAR %u CLEARED  CTRL+Z",
                    static_cast<unsigned>(focusBar) + 1u);
      UI::showToast(msg, 1000);
    } else {
      UI::showToast(committed ? "NOTE DELETED" : "CHANGED MEANWHILE, TRY AGAIN", 900);
    }
    return true;
  }

  // Same letters as STEPS: Alt+A accent, Alt+S slide, Alt+E note settings.
  // Alt+C arpeggiates the chord (C works on chords; Alt+H is global help).
  if (ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 'a' || ui_event.scancode == GROOVEPUTER_A)) {
    return toggleAccent();
  }
  if (ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 's' || ui_event.scancode == GROOVEPUTER_S)) {
    return toggleSlide();
  }
  if (ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 'e' || ui_event.scancode == GROOVEPUTER_E)) {
    openNoteSettings();
    return true;
  }
  if (ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 'c' || ui_event.scancode == GROOVEPUTER_C)) {
    return arpeggiateChord();
  }
  // Alt+G: generate a whole phrase straight into this Melody (plain G is grid).
  if (ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 'g' || ui_event.scancode == GROOVEPUTER_G)) {
    return generateMelodyPhrase();
  }

  if (phrase_view_ == PhraseView::Roll && !ui_event.ctrl && !ui_event.meta &&
      ui_event.shift != ui_event.alt && (lower == 'j' || ui_event.scancode == GROOVEPUTER_J)) {
    if (!ui_event.repeat) {
      const int bars = PhraseNotesViewport::barsForLength(phrase.lengthTicks);
      roll_zoom_bars_ = roll_zoom_bars_ < std::min(4, bars) ? roll_zoom_bars_ * 2 : 1;
    }
    return true;
  }

  if (ui_event.alt) {
    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
      roll_view_.scroll += nav == GROOVEPUTER_UP ? 1 : -1;
      return true;
    }
    if (nav != GROOVEPUTER_LEFT && nav != GROOVEPUTER_RIGHT) {
      return false;
    }

    phrase_cursor_ = PhraseNotesCursor::clamp(
        phrase_cursor_, phrase.lengthTicks);
    PhraseNotesDurationEdit::Prepared prepared{};
    const int direction = nav == GROOVEPUTER_RIGHT ? 1 : -1;
    const bool barSel = melodyBarSelected();
    const uint8_t focusBar = PhraseNotesCursor::focusBar(phrase_cursor_);
    const PhraseNotesSelection::Selection before =
        PhraseNotesSelection::deriveInCell(
            phrase, PhraseNotesCursor::tick(phrase_cursor_),
            PhraseNotesCursor::quantumTicks(phrase_cursor_.grid));
    const uint32_t audibleBefore =
        before.active ? audibleEndTick(phrase, before.eventIndex) : 0;
    const int chordNote = chordFocusInCell();
    // The target is the note in the cell, so an off-grid note (moved by TIME) is
    // still found; the exact tick is only the fallback for "no note".
    const int durationTarget = chordNote >= 0 ? chordNote : editTargetNote();
    const auto result = barSel
        ? PhraseNotesDurationEdit::prepareBar(
              phrase, focusBar, phrase_cursor_.grid, direction, prepared)
        : (durationTarget >= 0
               ? PhraseNotesDurationEdit::prepareSelected(
                     phrase, static_cast<uint16_t>(durationTarget),
                     phrase_cursor_.grid, direction, prepared)
               : PhraseNotesDurationEdit::prepare(
                     phrase,
                     PhraseNotesCursor::tick(phrase_cursor_),
                     phrase_cursor_.grid,
                     direction,
                     prepared));
    if (result != PhraseNotesDurationEdit::Result::Ready) {
      UI::showToast(
          result == PhraseNotesDurationEdit::Result::NoTarget
              ? "NO NOTE"
              : "LEN LIMIT",
          900);
      return true;
    }

    const bool committed = commitRuntimePhraseEditWithUndo(
        mini_acid_, audio_guard_, voice_index_, prepared.before, prepared.after);

    if (!committed) {
      UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 900);
      return true;
    }

    if (barSel) {
      UI::showToast(direction > 0 ? "BAR LONGER" : "BAR SHORTER", 900);
      return true;
    }

    const auto& after = editorPhrase();
    const PhraseNotesSelection::Selection nowSelected =
        PhraseNotesSelection::deriveInCell(
            after, PhraseNotesCursor::tick(phrase_cursor_),
            PhraseNotesCursor::quantumTicks(phrase_cursor_.grid));
    const bool audibleChanged =
        !nowSelected.active ||
        audibleEndTick(after, nowSelected.eventIndex) != audibleBefore;
    if (direction > 0 && !audibleChanged) {
      UI::showToast("NEXT NOTE BLOCKS LENGTH  J JOIN", 1600);
    } else {
      UI::showToast(direction > 0 ? "NOTE LONGER" : "NOTE SHORTER", 900);
    }
    return true;
  }

  using UIInput::MelodyNav;
  const auto command = UIInput::melodyNav(ui_event, phrase_view_ == PhraseView::List);
  const bool move = command == MelodyNav::Previous || command == MelodyNav::Next;
  if (phrase_view_ != PhraseView::List && move) {
    melody_bar_selected_ = false;
    chord_focus_event_ = -1;
    phrase_cursor_ = PhraseNotesCursor::move(
        phrase_cursor_, nav == GROOVEPUTER_RIGHT ? 1 : -1, phrase.lengthTicks);
    const uint16_t insertTick = PhraseNotesCursor::tick(phrase_cursor_);
    phrase_selection_ = PhraseSelectionState::withInsertTick(
        phrase_selection_, insertTick);
    const PhraseNotesSelection::Selection underCursor =
        PhraseNotesSelection::deriveInCell(
            phrase, insertTick,
            PhraseNotesCursor::quantumTicks(phrase_cursor_.grid));
    if (underCursor.active) {
      const uint16_t retainedInsertTick = phrase_selection_.insertTick;
      phrase_selection_ = PhraseSelectionState::at(phrase, underCursor.eventIndex);
      phrase_selection_.insertTick = retainedInsertTick;
    }
    return true;
  }

  if (command == MelodyNav::ToggleView && phrase_view_ == PhraseView::Roll) {
    const int target = editTargetNote();
    if (target >= 0) phrase_selection_ = PhraseSelectionState::at(phrase, target);
    phrase_view_ = PhraseView::List;
    return true;
  }

  if (phrase_view_ == PhraseView::List && (move || command == MelodyNav::ToggleView)) {
    if (move) {
      melody_bar_selected_ = false;
      phrase_selection_ = PhraseSelectionState::step(
          phrase, phrase_selection_, command == MelodyNav::Next ? 1 : -1);
    } else {
      phrase_selection_ = PhraseSelectionState::resolve(phrase, phrase_selection_);
      phrase_view_ = PhraseView::Roll;
    }
    // The onset alone is ambiguous for a chord. Keep the exact list row.
    chord_focus_event_ = phrase_selection_.active ? int16_t(phrase_selection_.eventIndex) : -1;
    if (phrase_selection_.active && phrase_selection_.eventIndex < phrase.count) {
      const uint16_t cellTicks = PhraseNotesCursor::quantumTicks(phrase_cursor_.grid);
      if (cellTicks > 0) {
        phrase_cursor_.cell = static_cast<uint8_t>(
            phrase.events[phrase_selection_.eventIndex].startTick / cellTicks);
        phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
      }
    }
    return true;
  }

  if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (ui_event.key == 'j' || ui_event.key == 'J')) {
    phrase_cursor_ = PhraseNotesCursor::clamp(
        phrase_cursor_, phrase.lengthTicks);
    PhraseNotesJoinEdit::Prepared prepared{};
    const auto result = PhraseNotesJoinEdit::prepare(
        phrase, PhraseNotesCursor::tick(phrase_cursor_),
        phrase_cursor_.grid, prepared);
    if (result != PhraseNotesJoinEdit::Result::Ready) {
      const char* why = "CANNOT JOIN";
      if (result == PhraseNotesJoinEdit::Result::NoTarget) why = "NO NOTE HERE";
      else if (result == PhraseNotesJoinEdit::Result::NoNext) why = "NOTHING AFTER IT";
      else if (result == PhraseNotesJoinEdit::Result::Ambiguous) {
        why = "TWO NOTES START THERE";
      }
      UI::showToast(why, 1200);
      return true;
    }

    const bool committed = commitRuntimePhraseEditWithUndo(
        mini_acid_, audio_guard_, voice_index_, prepared.before, prepared.after);
    if (!committed) {
      UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
      return true;
    }
    const auto& joined = editorPhrase();
    const PhraseNotesSelection::Selection stillSelected =
        PhraseNotesSelection::deriveInCell(
            joined, PhraseNotesCursor::tick(phrase_cursor_),
            PhraseNotesCursor::quantumTicks(phrase_cursor_.grid));
    bool stillCut = false;
    if (stillSelected.active) {
      const auto& event = joined.events[stillSelected.eventIndex];
      const uint32_t stored = event.startTick +
          event.durationSubticks / PhraseRuntime::kSubticksPerTick;
      stillCut = audibleEndTick(joined, stillSelected.eventIndex) < stored;
    }
    UI::showToast(stillCut ? "JOINED  ONE MORE NOTE AFTER" : "JOINED WITH NEXT",
                  stillCut ? 1600 : 1000);
    return true;
  }

  // Chords: H (harmony) builds or grows the chord, C picks its next note.
  if (command == MelodyNav::NextChordNote) {
    return cycleChordFocus();
  }
  if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 'h' || ui_event.scancode == GROOVEPUTER_H)) {
    return addChordTone();
  }
  const int pitch = UIInput::melodyPitch(ui_event, phrase_view_ == PhraseView::List);
  if (pitch) return shiftPitch(pitch>0 ? 1 : -1, std::abs(pitch)==12 ? PitchStep::Octave : PitchStep::Key);

  // G generates here as on every page; the grid step is Aa (Ctrl+G on SDL).
  if (!ui_event.alt && !ui_event.meta &&
      (lower == 'g' || ui_event.scancode == GROOVEPUTER_G)) {
    return ui_event.ctrl ? cycleMelodyGrid() : generateMelodyPhrase();
  }

  // K: the key's tonic up a semitone; M: the next scale. Shared with G.
  if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 'k' || ui_event.scancode == GROOVEPUTER_K)) {
    return changeProjectKey(true);
  }
  if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 'm' || ui_event.scancode == GROOVEPUTER_M)) {
    return changeProjectKey(false);
  }
  return false;
}

// Up/Down move the note to the next note of the project key, so a melody
// stays in tune; Ctrl+Up/Down (chromatic) moves it by one semitone.
int SynthSequencerPage::editTargetNote() const {
  const auto& phrase = editorPhrase();
  const int focus = chordFocusInCell();
  if (focus >= 0) return focus;
  const PhraseNotesCursor::State cursor =
      PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  // An onset inside the cell takes precedence over a previous note's tail.
  const PhraseNotesSelection::Selection inCell = PhraseNotesSelection::deriveInCell(
      phrase, PhraseNotesCursor::tick(cursor),
      PhraseNotesCursor::quantumTicks(cursor.grid));
  return inCell.active ? static_cast<int>(inCell.eventIndex) : -1;
}

int SynthSequencerPage::countEventsInFocusBar() const {
  const auto* melody = readableMelody();
  if (!melody) return 0;
  const auto& phrase = *melody;
  const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;
  int count = 0;
  for (uint16_t i = 0; i < phrase.count; ++i) {
    if (phrase.events[i].startTick >= lo && phrase.events[i].startTick < hi) {
      ++count;
    }
  }
  return count;
}

int SynthSequencerPage::firstEventInFocusBar() const {
  const auto* melody = readableMelody();
  if (!melody) return -1;
  const auto& phrase = *melody;
  const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;
  for (uint16_t i = 0; i < phrase.count; ++i) {
    if (phrase.events[i].startTick >= lo && phrase.events[i].startTick < hi) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

bool SynthSequencerPage::melodyBarSelected() const {
  return melody_bar_selected_ && countEventsInFocusBar() > 0;
}

bool SynthSequencerPage::shiftPitch(int direction, PitchStep stepKind) {
  const auto& phrase = editorPhrase();
  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  const auto& key = mini_acid_.sceneManager().currentScene().generatorParams;
  const auto mapNote = [&](uint8_t n) -> int {
    if (stepKind == PitchStep::Octave) return static_cast<int>(n) + 12 * direction;
    if (stepKind == PitchStep::Key) {
      return ProjectKey::step(
          n, direction, ProjectKey::pitchClass(key.scaleRoot),
          static_cast<ProjectKey::ScaleTypeValue>(key.scale));
    }
    return static_cast<int>(n) + direction;
  };

  if (!phrase.count && phrase_view_ == PhraseView::Roll) {
    const int next = mapNote(first_note_pitch_);
    if (next >= 0 && next <= 127) first_note_pitch_ = static_cast<uint8_t>(next);
    else UI::showToast("PITCH LIMIT", 900);
    return true;
  }

  if (melodyBarSelected()) {
    const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
    PhraseNotesPitchEdit::Prepared prepared{};
    const auto result =
        PhraseNotesPitchEdit::prepareBarMapped(phrase, bar, mapNote, prepared);
    if (result != PhraseNotesPitchEdit::Result::Ready) {
      UI::showToast(result == PhraseNotesPitchEdit::Result::NoTarget
                        ? "NO NOTE"
                        : "PITCH LIMIT",
                    900);
      return true;
    }
    if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                         prepared.before, prepared.after)) {
      UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 900);
      return true;
    }
    char toast[28];
    std::snprintf(toast, sizeof(toast), "BAR %u %s %s",
                  static_cast<unsigned>(bar) + 1u,
                  stepKind == PitchStep::Octave ? "OCTAVE" : "PITCH",
                  direction > 0 ? "+1" : "-1");
    UI::showToast(toast, 800);
    return true;
  }

  const int target = editTargetNote();
  if (target < 0) {
    UI::showToast("NO NOTE", 900);
    return true;
  }
  const int note = phrase.events[target].note;
  const int next = mapNote(static_cast<uint8_t>(note));
  PhraseNotesPitchEdit::Prepared prepared{};
  const auto result = (next < 0 || next > 127)
      ? PhraseNotesPitchEdit::Result::Rejected
      : PhraseNotesPitchEdit::prepareSelectedBy(
            phrase, static_cast<uint16_t>(target), next - note, prepared);
  if (result != PhraseNotesPitchEdit::Result::Ready) {
    UI::showToast(result == PhraseNotesPitchEdit::Result::NoTarget
                      ? "NO NOTE"
                      : "PITCH LIMIT",
                  900);
    return true;
  }
  if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       prepared.before, prepared.after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 900);
    return true;
  }
  char name[8];
  formatNoteName(static_cast<uint8_t>(next), name, sizeof(name));
  char toast[24];
  std::snprintf(toast, sizeof(toast), "NOTE %s", name);
  UI::showToast(toast, 700);
  return true;
}

// Aa on the Cardputer, Ctrl+G: the Melody grid step 1/16 -> 1/8 -> ...
bool SynthSequencerPage::cycleMelodyGrid() {
  phrase_cursor_ = PhraseNotesCursor::changeGrid(
      phrase_cursor_, 1, editorPhrase().lengthTicks);
  char toast[24];
  std::snprintf(toast, sizeof(toast), "STEP %s",
                PhraseNotesCursor::gridLabel(phrase_cursor_.grid));
  UI::showToast(toast, 900);
  return true;
}

void SynthSequencerPage::drawAnswer(IGfx& gfx) {
  const auto& a = *mini_acid_.answerFor(voice_index_);
  const auto& b = Layout::CONTENT;
  const auto skin = UI::arrangementStyle();
  UI::publishPanel(UI::Panel::Steps);
  UI::publishShellFeelOverlay(false);
  gfx.fillRect(b.x, b.y, b.w, b.h, skin.background);
  constexpr const char* names[] = {"RESOLVE", "CONTINUE", "RETURN"};
  char line[40];
  std::snprintf(line, sizeof(line), "ANSWER %u/%u   %s", a.selected + 1, a.count,
                names[a.direction[a.selected]]);
  gfx.setTextColor(skin.synth(voice_index_));
  gfx.drawText(b.x+4, b.y+2, line);
  gfx.setTextColor(skin.text);
  const bool ready = a.ready();
  const char* status = ready ? "HEARD   ENTER: KEEP BAR 2" :
      a.silent ? "WAIT   PROBABILITY 0%" :
      mini_acid_.answerMuted(voice_index_) ? "WAIT   TRACK MUTED" :
      "WAIT   LISTEN FOR BAR 2";
  gfx.drawText(b.x+4, b.y+17, status);
  const auto& phrase = *a.choices[a.selected];
  int lo = 127, hi = 0;
  for (unsigned i = 0; i < phrase.count; ++i) {
    lo = std::min(lo, int(phrase.events[i].note));
    hi = std::max(hi, int(phrase.events[i].note));
  }
  const int width = b.w - 10;
  const int y = b.y + 32, height = b.h - 36;
  gfx.drawLine(b.x + b.w/2, y, b.x + b.w/2, y+height, skin.text);
  for (unsigned i = 0; i < phrase.count; ++i) {
    const auto& e = phrase.events[i];
    gfx.fillRect(b.x+5+e.startTick*width/768, y+(hi-e.note)*(height-3)/std::max(1,hi-lo),
                 std::max(2, e.durationSubticks*width/(16*768)), 3,
                 e.startTick < 384 ? skin.text : skin.synth(voice_index_));
  }
  UI::publishShellInfo(a.count > 1 ? "L/R CHANGE" : "ONE DISTINCT ANSWER", "ESC CANCEL");
  UI::drawStandardFooter(gfx, ready ? "ENTER KEEP" : "WAIT FOR ATTACK", "ESC CANCEL");
}

bool SynthSequencerPage::handleAnswer(const UIEvent& e) {
  auto* a = mini_acid_.answerFor(voice_index_);
  if (!a) {
    if (synth_tab_ != SynthTab::Notes || e.event_type != GROOVEPUTER_KEY_DOWN ||
        !e.alt || e.ctrl || e.shift || e.meta ||
        !(e.key == 'f' || e.key == 'F' || e.scancode == GROOVEPUTER_F) || !usesMelody())
      return false;
    if (e.repeat) return true;
    if (hold_active_ || range_ || bar_preview_ || note_settings_open_ || melody_bar_selected_) {
      UI::showToast("FINISH EDIT FIRST", 950);
      return true;
    }
    audio_guard_([&] {
      if (const char* why = mini_acid_.beginAnswer(voice_index_)) UI::showToast(why, 1200);
      else UI::showToast("", 0);
    });
    return true;
  }
  if (e.event_type != GROOVEPUTER_KEY_DOWN) return false;
  if (e.repeat) return true;
  const auto permit = mini_acid_.answerEnterPermit();
  const bool stop = e.key == ' ' && !e.alt && !e.ctrl && !e.meta;
  audio_guard_([&] {
    if (stop || !mini_acid_.answerCurrent(voice_index_) ||
        e.key == 27 || e.key == '`' || e.scancode == GROOVEPUTER_ESCAPE) {
      mini_acid_.finishAnswer(voice_index_, false);
      if (stop && mini_acid_.isPlaying() && !GroovePuterMidi::externalClockOwnsTransport())
        mini_acid_.stop();
      return;
    }
    if (e.alt || e.ctrl || e.meta || e.shift) return;
    if (UIInput::isLeft(e) || UIInput::isRight(e)) {
      a->move(UIInput::isRight(e) ? 1 : -1);
      return;
    }
    if (!UIInput::isConfirm(e) || !mini_acid_.allowAnswerEnter(permit, false) ||
        a->sounding != a->version ||
        a->active != a->selected) return;
    const auto& chosen = *a->choices[a->selected];
    if (!commitRuntimePhraseEditWithUndo(mini_acid_, {}, voice_index_, editorPhrase(), chosen)) {
      UI::showToast("CANNOT KEEP / CHECK UNDO", 1200);
      return;
    }
    unsigned first = chosen.count / 2;
    for (unsigned i = first+1; i < chosen.count; ++i)
      if (chosen.events[i].startTick < chosen.events[first].startTick) first = i;
    phrase_selection_ = PhraseSelectionState::at(chosen, first);
    chord_focus_event_ = first;
    phrase_cursor_.cell = phrase_selection_.startTick / PhraseNotesCursor::quantumTicks(phrase_cursor_.grid);
    phrase_selection_.insertTick = PhraseNotesCursor::tick(phrase_cursor_);
    roll_view_.invalidate();
    mini_acid_.finishAnswer(voice_index_, true);
  });
  return true;
}

void SynthSequencerPage::draw(IGfx& gfx) {
  if (mini_acid_.answerFor(voice_index_)) {
    drawAnswer(gfx);
    return;
  }
  if (GroovePuterUi::ExternalDeviceStudio::anyOpen()) {
    GroovePuterUi::ExternalDeviceStudio::draw(gfx);
    return;
  }
  const auto displayState = isDx() ? MiniAcid::SongVoiceDisplayState::Pattern : mini_acid_.songVoiceDisplayState(voice_index_);
  // Awaiting Song material is silent even while the previous Melody remains
  // retained. Let the Pattern child render its WAIT/FAIL view, never that buffer.
  const bool awaiting = displayState == MiniAcid::SongVoiceDisplayState::Awaiting ||
                        displayState == MiniAcid::SongVoiceDisplayState::LoadFailed;
  if (synth_tab_ == SynthTab::Notes && !awaiting &&
      usesMelody()) {
    if (hold_active_) UI::publishShellRecording();
    drawPhraseNotes(gfx);
    drawTabIndicator(gfx);
    return;
  }
  MultiPage::draw(gfx);
  drawTabIndicator(gfx);
}

bool SynthSequencerPage::replaceMelodyFor(
    MiniAcid& mini_acid,
    const AudioGuard& audio_guard,
    int voice,
    const PhraseRuntime::RuntimeSynthEventBuffer& melody) {
  if (voice < 0 || voice > 1 || !RuntimePhraseEdit::validate(melody)) return false;
  if (mini_acid.currentSequencedSource(voice) != MiniAcid::SequencedSource::Phrase) {
    const auto result = PhraseSourceToggle::toggle(mini_acid, audio_guard, voice);
    if (result == PhraseSourceToggle::Result::Rejected ||
        mini_acid.currentSequencedSource(voice) != MiniAcid::SequencedSource::Phrase) {
      return false;
    }
  }
  return commitRuntimePhraseEditWithUndo(mini_acid, audio_guard, voice,
                                         mini_acid.currentPhraseBuffer(voice),
                                         melody);
}

// One Undo step for "put this Melody into the voice", from either source. The
// voice's Working Melody is made ready WITHOUT a receipt of its own (MAKE PHRASE
// engine call, or the slot's saved Melody), then ONE receipt is published whose
// "before" is the state the user came from: from STEPS with no Melody, the
// clean empty buffer + source STEPS (as PhraseSourceToggle::makePhrase writes
// it), so Ctrl+Z returns to STEPS. replaceMelodyFor() cannot do this from STEPS:
// its toggle() publishes the MAKE PHRASE receipt and the commit then replaces it
// with "before = a copy of the steps".
SynthSequencerPage::ReplaceOneUndoResult SynthSequencerPage::replaceMelodyOneUndo(
    MiniAcid& mini_acid, const AudioGuard& audio_guard, int voice,
    const PhraseRuntime::RuntimeSynthEventBuffer& melody) {
  using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
  if (voice < 0 || voice > 1 || !RuntimePhraseEdit::validate(melody)) {
    return ReplaceOneUndoResult::Rejected;
  }
  const auto source = mini_acid.currentSequencedSource(voice);
  const bool onPhrase = source == MiniAcid::SequencedSource::Phrase;

  GroovePuterUndo::RuntimePhraseUndoPayload receipt{};
  receipt.voiceIndex = static_cast<uint8_t>(voice);
  receipt.source = static_cast<uint8_t>(source);

  std::unique_ptr<Buffer> saved;  // the slot's saved Melody, when STEPS shows a Melody slot
  const bool retained = mini_acid.retainedWorkingMelody(voice) != nullptr;
  const int bank = mini_acid.current303BankIndex(voice);
  const int pattern = mini_acid.display303LocalPatternIndex(voice);
  const bool melodySlot = !onPhrase && !retained &&
                          mini_acid.isMelodySlot(voice, bank, pattern);
  if (onPhrase || retained) {
    receipt.before = mini_acid.currentPhraseBuffer(voice);
  } else if (melodySlot) {
    saved.reset(new (std::nothrow) Buffer());
    if (!saved) return ReplaceOneUndoResult::NoMemory;
    if (!mini_acid.loadCurrentSlotMelody(voice, *saved)) {
      return ReplaceOneUndoResult::Rejected;
    }
    receipt.before = *saved;
  } else {
    receipt.before = Buffer{};  // no Melody held: the clean empty "before"
  }

  ReplaceOneUndoResult result = ReplaceOneUndoResult::Rejected;
  const auto apply = [&]() {
    if (!onPhrase) {
      bool ready = false;
      if (retained) {
        mini_acid.setSequencedSource(voice, MiniAcid::SequencedSource::Phrase);
        ready = true;
      } else if (melodySlot) {
        ready = mini_acid.activateMelodySlot(voice, bank, pattern, *saved);
      } else {
        ready = mini_acid.makePhrase(voice, false);
      }
      if (!ready || mini_acid.currentSequencedSource(voice) !=
                        MiniAcid::SequencedSource::Phrase) {
        if (ready) mini_acid.setSequencedSource(voice, source);
        return;
      }
    }
    auto& live = mini_acid.currentPhraseBuffer(voice);
    const bool committed = GroovePuterUndo::undoOwner().commitRuntimePrepared(
        GroovePuterUndo::UndoKind::RuntimePhrase, receipt, [&]() {
          (void)RuntimePhraseEdit::commit(live, melody);
        });
    if (committed) {
      result = ReplaceOneUndoResult::Done;
    } else if (!onPhrase) {
      mini_acid.setSequencedSource(voice, source);  // no receipt: back to STEPS
    }
  };
  if (audio_guard) audio_guard(apply);
  else apply();
  return result;
}

bool SynthSequencerPage::voiceHasUnsavedEdits(const MiniAcid& mini_acid, int voice) {
  if (voice < 0 || voice > 1) return true;
  return mini_acid.hasUnsavedWorkingMelody(voice) ||
         mini_acid.hasModifiedWorking303Pattern(voice);
}

int SynthSequencerPage::freeGrabSlot(const MiniAcid& mini_acid) {
  const Scene& scene = mini_acid.sceneManager().currentScene();
  const int page = mini_acid.currentPageIndex();
  for (int slot = 0; slot < kPatternsPerPage; ++slot) {
    if (SlotReuse::slotIsFree(scene, page, slot) &&
        SlotReuse::holders(mini_acid, scene, slot) == 0) return slot;
  }
  return -1;
}

SynthSequencerPage::GrabSlotResult SynthSequencerPage::grabIntoFreeSlot(
    MiniAcid& mini_acid, const AudioGuard& audio_guard, int voice,
    const PhraseRuntime::RuntimeSynthEventBuffer& melody,
    int& bankOut, int& patternOut) {
  if (voice < 0 || voice > 1 || !RuntimePhraseEdit::validate(melody)) {
    return GrabSlotResult::MelodyFailed;
  }
  if (voiceHasUnsavedEdits(mini_acid, voice)) return GrabSlotResult::Unsaved;

  const int slot = freeGrabSlot(mini_acid);
  if (slot < 0) return GrabSlotResult::NoFreeSlot;
  const int bank = slot / Bank<SynthPattern>::kPatterns;
  const int pattern = slot % Bank<SynthPattern>::kPatterns;

  // GRAB explicitly creates a Melody in a free slot.
  const bool wasMelody = mini_acid.currentSequencedSource(voice) ==
                         MiniAcid::SequencedSource::Phrase;
  if (wasMelody &&
      PhraseSourceToggle::toggle(mini_acid, audio_guard, voice) ==
          PhraseSourceToggle::Result::Rejected) {
    return GrabSlotResult::MoveFailed;
  }
  bool moved = false;
  const auto move = [&]() {
    moved = mini_acid.tryManual303TargetSwitch(voice, bank, pattern);
  };
  if (audio_guard) audio_guard(move);
  else move();
  if (!moved) {
    if (wasMelody) PhraseSourceToggle::toggle(mini_acid, audio_guard, voice);
    return GrabSlotResult::MoveFailed;
  }
  if (!replaceMelodyFor(mini_acid, audio_guard, voice, melody)) {
    return GrabSlotResult::MelodyFailed;
  }
  bankOut = bank;
  patternOut = pattern;
  return mini_acid.acceptMaterialWorking(voice) == MiniAcid::AcceptResult::Accepted
      ? GrabSlotResult::Saved
      : GrabSlotResult::AcceptFailed;
}

bool SynthSequencerPage::generateMelodyFor(MiniAcid& mini_acid,
                                           const AudioGuard& audio_guard,
                                           int voice) {
  if (voice < 0 || voice > 2) return false;
  if (UI::rejectLegacyGeneration()) return true;
  const auto& scene = mini_acid.sceneManager().currentScene();
  const auto* dx = voice == 2 ? scene.dxMelodies.active(scene.dx.selected) : nullptr;
  if (voice == 2 && !dx) return false;
  if (!dx && mini_acid.currentSequencedSource(voice) != MiniAcid::SequencedSource::Phrase) {
    const auto result = PhraseSourceToggle::toggle(mini_acid, audio_guard, voice);
    if (result == PhraseSourceToggle::Result::Rejected ||
        mini_acid.currentSequencedSource(voice) != MiniAcid::SequencedSource::Phrase) {
      UI::showToast("MELODY FAILED", 1500);
      return true;
    }
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("NO MEMORY FOR MELODY", 1200);
    return true;
  }
  // Each press is a new phrase; the same count on the same settings repeats.
  static uint32_t presses[3]{};
  // G uses the melody's own length (set with L) once the melody has content or
  // was resized; an untouched empty melody keeps the GENRE length.
  const auto& current = dx ? *dx : mini_acid.currentPhraseBuffer(voice);
  const bool sized = current.count > 0 ||
                     PhraseInstrumentControls::lengthBars(current.lengthTicks) > 1;
  const uint8_t bars = sized ? PhraseInstrumentControls::lengthBars(current.lengthTicks)
                             : GroovePuterState::requestedPhraseBars();
  const auto status = GeneratedMelody::generate(mini_acid, dx ? 1 : voice, bars,
                                                ++presses[voice], *after);
  if (status != GeneratedMelody::Status::Ready) {
    UI::showToast(GeneratedMelody::statusText(status), 1400);
    return true;
  }
  if (!commitRuntimePhraseEditWithUndo(mini_acid, audio_guard, voice,
                                       current,
                                       *after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
    return true;
  }
  char toast[40];
  if (dx) std::snprintf(toast, sizeof(toast), "DX MELODY %uB  G AGAIN  CTRL+Z", unsigned(bars));
  else std::snprintf(toast, sizeof(toast), "MELODY %c %uB  G AGAIN  CTRL+Z",
                static_cast<char>('A' + voice), static_cast<unsigned>(bars));
  UI::showToast(toast, 1600);
  return true;
}

// G (and Alt+G) on the Melody.
bool SynthSequencerPage::generateMelodyPhrase() {
  if (UI::rejectLegacyGeneration()) return true;
  melody_bar_selected_ = false;
  const bool handled = generateMelodyFor(mini_acid_, audio_guard_, voice_index_);
  chord_focus_event_ = -1;
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  phrase_cursor_ = PhraseNotesCursor::clamp(
      phrase_cursor_, editorPhrase().lengthTicks);
  return handled;
}

// Alt+A, as on STEPS: accent on the note being edited (or all notes in the
// focused bar when Ctrl+A bar selection is active).
bool SynthSequencerPage::toggleAccent() {
  const auto& phrase = editorPhrase();
  const bool barSel = melodyBarSelected();
  const int target = barSel ? firstEventInFocusBar() : editTargetNote();
  if (target < 0) {
    UI::showToast("NO NOTE", 900);
    return true;
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("EDIT FAILED", 1000);
    return true;
  }
  const bool targetOn =
      (phrase.events[target].flags & PhraseRuntime::kEventAccent) == 0;
  const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;
  const auto result = RuntimePhraseEdit::prepare(
      phrase, *after, [&](PhraseRuntime::RuntimeSynthEventBuffer& candidate) {
        if (barSel) {
          for (uint16_t i = 0; i < candidate.count; ++i) {
            if (candidate.events[i].startTick >= lo &&
                candidate.events[i].startTick < hi) {
              if (targetOn) candidate.events[i].flags |= PhraseRuntime::kEventAccent;
              else candidate.events[i].flags &= ~PhraseRuntime::kEventAccent;
            }
          }
        } else {
          candidate.events[target].flags ^= PhraseRuntime::kEventAccent;
        }
      });
  if (result != RuntimePhraseEdit::PrepareResult::Ready ||
      !commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       phrase, *after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
    return true;
  }
  if (barSel) {
    UI::showToast(targetOn ? "BAR ACCENT ON" : "BAR ACCENT OFF", 800);
  } else {
    UI::showToast(targetOn ? "ACCENT ON" : "ACCENT OFF", 800);
  }
  return true;
}

// Alt+S, as on STEPS: slide/glide on the note being edited (or all notes in
// the focused bar when Ctrl+A bar selection is active).
bool SynthSequencerPage::toggleSlide() {
  if (isDx()) { UI::showToast("DX: NO SLIDE", 800); return true; }
  const auto& phrase = editorPhrase();
  const bool barSel = melodyBarSelected();
  const int target = barSel ? firstEventInFocusBar() : editTargetNote();
  if (target < 0) {
    UI::showToast("NO NOTE", 900);
    return true;
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("EDIT FAILED", 1000);
    return true;
  }
  const bool targetOn =
      (phrase.events[target].flags & PhraseRuntime::kEventSlide) == 0;
  const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;
  const auto result = RuntimePhraseEdit::prepare(
      phrase, *after, [&](PhraseRuntime::RuntimeSynthEventBuffer& candidate) {
        if (barSel) {
          for (uint16_t i = 0; i < candidate.count; ++i) {
            if (candidate.events[i].startTick >= lo &&
                candidate.events[i].startTick < hi) {
              if (targetOn) candidate.events[i].flags |= PhraseRuntime::kEventSlide;
              else candidate.events[i].flags &= ~PhraseRuntime::kEventSlide;
            }
          }
        } else {
          candidate.events[target].flags ^= PhraseRuntime::kEventSlide;
        }
      });
  if (result != RuntimePhraseEdit::PrepareResult::Ready ||
      !commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       phrase, *after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
    return true;
  }
  if (barSel) {
    UI::showToast(targetOn ? "BAR SLIDE ON" : "BAR SLIDE OFF", 800);
  } else {
    UI::showToast(targetOn ? "SLIDE ON" : "SLIDE OFF", 800);
  }
  return true;
}

namespace {
constexpr int kNoteSettingsFields = 6;  // VEL PROB SLIDE CHANCE TIME LENGTH
constexpr int kNoteSettingsStepFields = 4;  // fields 0..3 are STEPS-shared
constexpr int kNoteTimeField = 4;
constexpr int kNoteLengthField = 5;
constexpr int kNoteCellTicks = 24;  // one 1/16 cell (PhraseRuntime::kTicksPerBar / 16)
constexpr int kNoteVelMin = 1;
constexpr int kNoteVelMax = 127;
constexpr int kNoteVelStep = 5;
constexpr int kNoteProbMin = 0;
constexpr int kNoteProbMax = 100;
constexpr int kNoteProbStep = 5;
}  // namespace

void SynthSequencerPage::openNoteSettings() {
  const bool barSel = melodyBarSelected();
  const int target = barSel ? firstEventInFocusBar() : editTargetNote();
  if (target < 0) {
    UI::showToast("NO NOTE", 900);
    return;
  }
  note_settings_open_ = true;
  note_settings_field_ = 0;
}

void SynthSequencerPage::adjustNoteSetting(int field, int direction) {
  if (field < 0 || field >= kNoteSettingsStepFields) return;
  const auto& phrase = editorPhrase();
  const bool barSel = melodyBarSelected();
  const int first = barSel ? firstEventInFocusBar() : editTargetNote();
  if (first < 0 || first >= static_cast<int>(phrase.count)) {
    note_settings_open_ = false;
    return;
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("EDIT FAILED", 900);
    return;
  }
  const PhraseRuntime::RuntimeSynthEvent anchor = phrase.events[first];
  const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;

  const auto applyToEvent = [&](PhraseRuntime::RuntimeSynthEvent& ev) {
    switch (field) {
      case 0:
        ev.velocity = static_cast<uint8_t>(
            GroovePuterUndo::StepSettingMarks::stepOnGrid(
                anchor.velocity, direction, kNoteVelStep,
                kNoteVelMin, kNoteVelMax));
        break;
      case 1:
        ev.probability = static_cast<uint8_t>(
            GroovePuterUndo::StepSettingMarks::stepOnGrid(
                anchor.probability, direction, kNoteProbStep,
                kNoteProbMin, kNoteProbMax));
        break;
      case 2:
        if ((anchor.flags & PhraseRuntime::kEventSlide) == 0) {
          ev.flags |= PhraseRuntime::kEventSlide;
        } else {
          ev.flags &= ~PhraseRuntime::kEventSlide;
        }
        break;
      default:
        if ((anchor.flags & PhraseRuntime::kEventGhost) == 0) {
          ev.flags |= PhraseRuntime::kEventGhost;
        } else {
          ev.flags &= ~PhraseRuntime::kEventGhost;
        }
        break;
    }
  };

  const auto result = RuntimePhraseEdit::prepare(
      phrase, *after, [&](PhraseRuntime::RuntimeSynthEventBuffer& candidate) {
        if (barSel) {
          for (uint16_t i = 0; i < candidate.count; ++i) {
            if (candidate.events[i].startTick >= lo &&
                candidate.events[i].startTick < hi) {
              applyToEvent(candidate.events[i]);
            }
          }
        } else {
          applyToEvent(candidate.events[first]);
        }
      });
  if (result == RuntimePhraseEdit::PrepareResult::NoChange) return;
  if (result != RuntimePhraseEdit::PrepareResult::Ready ||
      !commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       phrase, *after)) {
    UI::showToast("NOTE EDIT FAILED", 800);
  }
}

void SynthSequencerPage::resetNoteSetting(int field) {
  if (field < -1 || field >= kNoteSettingsStepFields) return;
  const auto& phrase = editorPhrase();
  const bool barSel = melodyBarSelected();
  const int first = barSel ? firstEventInFocusBar() : editTargetNote();
  if (first < 0 || first >= static_cast<int>(phrase.count)) {
    note_settings_open_ = false;
    return;
  }
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("EDIT FAILED", 900);
    return;
  }
  const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;

  const auto resetEvent = [&](PhraseRuntime::RuntimeSynthEvent& ev) {
    if (field == 0 || field < 0) {
      ev.velocity = GroovePuterUndo::StepSettingMarks::kDefaultVelocity;
    }
    if (field == 1 || field < 0) {
      ev.probability = GroovePuterUndo::StepSettingMarks::kDefaultProbability;
    }
    if (field == 2 || field < 0) {
      ev.flags &= ~PhraseRuntime::kEventSlide;
    }
    if (field == 3 || field < 0) {
      ev.flags &= ~PhraseRuntime::kEventGhost;
    }
  };

  const auto result = RuntimePhraseEdit::prepare(
      phrase, *after, [&](PhraseRuntime::RuntimeSynthEventBuffer& candidate) {
        if (barSel) {
          for (uint16_t i = 0; i < candidate.count; ++i) {
            if (candidate.events[i].startTick >= lo &&
                candidate.events[i].startTick < hi) {
              resetEvent(candidate.events[i]);
            }
          }
        } else {
          resetEvent(candidate.events[first]);
        }
      });
  if (result == RuntimePhraseEdit::PrepareResult::NoChange) return;
  if (result != RuntimePhraseEdit::PrepareResult::Ready ||
      !commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       phrase, *after)) {
    UI::showToast("NOTE EDIT FAILED", 800);
  }
}

// True when the target note shares its 1/16 cell with another note (a real chord).
bool SynthSequencerPage::timingTargetInChord(int target) const {
  const auto& phrase = editorPhrase();
  if (target < 0 || target >= static_cast<int>(phrase.count)) return false;
  const uint16_t quantum = PhraseNotesCursor::quantumTicks(phrase_cursor_.grid);
  if (quantum == 0) return false;
  const uint16_t start = phrase.events[target].startTick;
  const uint16_t cell = static_cast<uint16_t>((start / quantum) * quantum);
  int inCell = 0;
  for (uint16_t i = 0; i < phrase.count; ++i) {
    const uint16_t s = phrase.events[i].startTick;
    if (s >= cell && s < cell + quantum) ++inCell;
  }
  return inCell > 1;
}

// TIME (field 4) and LENGTH (field 5) in the Alt+E window. Ticks are the local
// phrase ticks (24 per 1/16 cell); plain Left/Right moves 2, Ctrl 1, Alt one cell.
// Only the selected note moves (a chord voice moves alone); a refusal shows a toast.
void SynthSequencerPage::adjustNoteTiming(int field, int direction, int ticks) {
  if (field != kNoteTimeField && field != kNoteLengthField) return;
  if (melodyBarSelected()) {
    UI::showToast("SELECT ONE NOTE FOR TIME/LENGTH", 1000);
    return;
  }
  const auto& phrase = editorPhrase();
  const int target = editTargetNote();
  if (target < 0 || target >= static_cast<int>(phrase.count)) {
    note_settings_open_ = false;
    return;
  }
  const bool chord = timingTargetInChord(target);
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("EDIT FAILED", 900);
    return;
  }
  *after = phrase;
  uint16_t newIndex = static_cast<uint16_t>(target);
  RuntimePhraseTiming::Result result = RuntimePhraseTiming::Result::NoChange;
  if (field == kNoteTimeField) {
    result = RuntimePhraseTiming::moveByTicks(*after, static_cast<uint16_t>(target),
                                              direction * ticks, newIndex);
  } else {
    result = RuntimePhraseTiming::lengthByTicks(*after, static_cast<uint16_t>(target),
                                                direction * ticks, newIndex);
  }
  finishNoteTiming(phrase, *after, newIndex, result, chord);
}

// Backspace on TIME snaps to the nearest 1/16 line; on LENGTH it sets one cell.
void SynthSequencerPage::resetNoteTiming(int field) {
  if (field != kNoteTimeField && field != kNoteLengthField) return;
  if (melodyBarSelected()) {
    UI::showToast("SELECT ONE NOTE FOR TIME/LENGTH", 1000);
    return;
  }
  const auto& phrase = editorPhrase();
  const int target = editTargetNote();
  if (target < 0 || target >= static_cast<int>(phrase.count)) {
    note_settings_open_ = false;
    return;
  }
  const bool chord = timingTargetInChord(target);
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) {
    UI::showToast("EDIT FAILED", 900);
    return;
  }
  *after = phrase;
  uint16_t newIndex = static_cast<uint16_t>(target);
  RuntimePhraseTiming::Result result = RuntimePhraseTiming::Result::NoChange;
  if (field == kNoteTimeField) {
    result = RuntimePhraseTiming::snapToGrid(*after, static_cast<uint16_t>(target), newIndex);
  } else {
    result = RuntimePhraseTiming::setLengthTicks(*after, static_cast<uint16_t>(target),
                                                 kNoteCellTicks, newIndex);
  }
  finishNoteTiming(phrase, *after, newIndex, result, chord);
}

// Commits one undoable step for a timing edit and moves the cursor and chord focus
// to the moved note. Refusals keep the phrase unchanged and say why.
void SynthSequencerPage::finishNoteTiming(
    const PhraseRuntime::RuntimeSynthEventBuffer& phrase,
    PhraseRuntime::RuntimeSynthEventBuffer& after, uint16_t newIndex,
    RuntimePhraseTiming::Result result, bool chord) {
  using R = RuntimePhraseTiming::Result;
  if (result == R::NoChange) return;
  const char* why = nullptr;
  switch (result) {
    case R::AtStart: why = "TICK 0"; break;
    case R::AtEnd: why = "MELODY END"; break;
    case R::TooShort: why = "ONE TICK MINIMUM"; break;
    case R::ChordFull: why = "CHORD FULL"; break;
    case R::Overlap: why = "SAME-PITCH OVERLAP"; break;
    case R::NoTarget:
    case R::Rejected: why = "NOTE EDIT FAILED"; break;
    default: break;
  }
  if (why) {
    if (chord) {
      char msg[40];
      std::snprintf(msg, sizeof(msg), "CHORD NOTE ONLY: %s", why);
      UI::showToast(msg, 1000);
    } else {
      UI::showToast(why, 1000);
    }
    return;
  }
  if (!commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_,
                                       phrase, after)) {
    UI::showToast("NOTE EDIT FAILED", 800);
    return;
  }
  const uint16_t quantum = PhraseNotesCursor::quantumTicks(phrase_cursor_.grid);
  const uint16_t start = after.events[newIndex].startTick;
  phrase_cursor_.cell = static_cast<uint8_t>(quantum > 0 ? start / quantum : 0);
  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, after.lengthTicks);
  // The moved note keeps the focus wherever it lands; the chord helper drops it
  // again when the cursor leaves a cell that does not hold it.
  chord_focus_event_ = static_cast<int16_t>(newIndex);
  const uint16_t retainedInsertTick = phrase_selection_.insertTick;
  phrase_selection_ = PhraseSelectionState::at(after, newIndex);
  phrase_selection_.insertTick = retainedInsertTick;
}

bool SynthSequencerPage::handleNoteSettingsKey(const UIEvent& ui_event) {
  const char lower = ui_event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(ui_event.key)))
      : 0;
  const bool esc = ui_event.key == 0x1B ||
                   ui_event.scancode == GROOVEPUTER_ESCAPE;
  const bool enter = ui_event.key == '\n' || ui_event.key == '\r';
  const bool altE = ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
                    (lower == 'e' || ui_event.scancode == GROOVEPUTER_E);
  if (esc || enter || altE) {
    note_settings_open_ = false;
    return true;
  }
  if (ui_event.key == '\b' || ui_event.key == 0x7F) {
    // Backspace resets the field to its default, Ctrl+Backspace all fields
    // (TIME and LENGTH are not part of the all-fields reset).
    if (!ui_event.ctrl && note_settings_field_ >= kNoteSettingsStepFields) {
      resetNoteTiming(note_settings_field_);
    } else {
      resetNoteSetting(ui_event.ctrl ? -1 : note_settings_field_);
    }
    return true;
  }
  const int nav = UIInput::navCode(ui_event);
  if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
    const int delta = nav == GROOVEPUTER_UP ? kNoteSettingsFields - 1 : 1;
    do {
      note_settings_field_ = (note_settings_field_ + delta) % kNoteSettingsFields;
    } while (isDx() && note_settings_field_ == 2);
  } else if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT ||
             ui_event.key == '-' || ui_event.key == '=' || ui_event.key == '+') {
    const int direction =
        (nav == GROOVEPUTER_LEFT || ui_event.key == '-') ? -1 : 1;
    if (note_settings_field_ >= kNoteSettingsStepFields) {
      const int ticks = ui_event.alt ? kNoteCellTicks : (ui_event.ctrl ? 1 : 2);
      adjustNoteTiming(note_settings_field_, direction, ticks);
    } else {
      adjustNoteSetting(note_settings_field_, direction);
    }
  }
  // Modal: every other key is swallowed so a stray press cannot edit the roll.
  return true;
}

void SynthSequencerPage::drawNoteSettings(IGfx& gfx, int top) const {
  if (!note_settings_open_) return;
  const auto* melody = readableMelody();
  if (!melody) return;
  const auto& phrase = *melody;
  const bool barSel = melodyBarSelected();
  const int first = barSel ? firstEventInFocusBar() : editTargetNote();
  if (first < 0 || first >= static_cast<int>(phrase.count)) return;

  const UI::ThemePalette p = UI::themePalette();
  const int x0 = TimingWindow::kLocalX;
  const int rowY = top + TimingWindow::kLocalRowY0 - TimingWindow::kLocalTitleY;
  gfx.fillRect(x0, top, TimingWindow::kLocalW,
               rowY + TimingWindow::kLocalRows * TimingWindow::kLocalRowH - top, p.panel);

  const PhraseRuntime::RuntimeSynthEvent& anchor = phrase.events[first];
  const uint8_t bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;

  int count = 1;
  bool mixed[kNoteSettingsFields] = {};
  if (barSel) {
    count = countEventsInFocusBar();
    for (uint16_t i = 0; i < phrase.count; ++i) {
      if (phrase.events[i].startTick < lo || phrase.events[i].startTick >= hi) {
        continue;
      }
      for (int f = 0; f < kNoteSettingsStepFields; ++f) {
        if (GroovePuterUndo::StepSettingMarks::melodyFieldDiffers(
                anchor, phrase.events[i], f)) {
          mixed[f] = true;
        }
      }
    }
  }

  // Title line: the note's bar and pitch (or the bar and its note count for a group).
  char line[32];
  if (barSel) {
    std::snprintf(line, sizeof(line), "BAR %u x%d", static_cast<unsigned>(bar) + 1u, count);
  } else {
    char name[8];
    formatNoteName(anchor.note, name, sizeof(name));
    std::snprintf(line, sizeof(line), "B%u %s",
                  static_cast<unsigned>(anchor.startTick / PhraseRuntime::kTicksPerBar) + 1u,
                  name);
  }
  gfx.setTextColor(p.accent);
  gfx.drawText(x0 + 2, top, line);

  char values[kNoteSettingsFields][12];
  std::snprintf(values[0], sizeof(values[0]), "%d", static_cast<int>(anchor.velocity));
  std::snprintf(values[1], sizeof(values[1]), "%d%%", static_cast<int>(anchor.probability));
  const bool slide = (anchor.flags & PhraseRuntime::kEventSlide) != 0;
  std::snprintf(values[2], sizeof(values[2]), "%s", slide ? "ON" : "OFF");
  const bool ghost = (anchor.flags & PhraseRuntime::kEventGhost) != 0;
  if (ghost && anchor.probability < GroovePuterUndo::StepSettingMarks::kDefaultProbability) {
    std::snprintf(values[3], sizeof(values[3]), "80%% =%d%%",
                  GroovePuterUndo::StepSettingMarks::effectiveChancePercent(
                      anchor.probability, true));
  } else {
    std::snprintf(values[3], sizeof(values[3]), "%s", ghost ? "80%" : "100%");
  }
  // TIME: 1-based step of the nearest 1/16 line plus the signed offset (e.g. "5 +3").
  // LENGTH: whole cells plus ticks. A group (Ctrl+A bar) shows "--": it is refused.
  if (barSel) {
    std::snprintf(values[kNoteTimeField], sizeof(values[kNoteTimeField]), "--");
    std::snprintf(values[kNoteLengthField], sizeof(values[kNoteLengthField]), "--");
  } else {
    const int start = static_cast<int>(anchor.startTick);
    const int nearest = (start + kNoteCellTicks / 2) / kNoteCellTicks;
    std::snprintf(values[kNoteTimeField], sizeof(values[kNoteTimeField]), "%d %+d",
                  nearest + 1, start - nearest * kNoteCellTicks);
    const int lenTicks = static_cast<int>(anchor.durationSubticks / PhraseRuntime::kSubticksPerTick);
    const int cells = lenTicks / kNoteCellTicks;
    const int rest = lenTicks % kNoteCellTicks;
    if (rest == 0) {
      std::snprintf(values[kNoteLengthField], sizeof(values[kNoteLengthField]), "%dc", cells);
    } else {
      std::snprintf(values[kNoteLengthField], sizeof(values[kNoteLengthField]), "%dc %dt",
                    cells, rest);
    }
  }
  for (int i = 0; i < kNoteSettingsFields; ++i) {
    if (mixed[i]) std::snprintf(values[i], sizeof(values[i]), "MIXED");
  }

  // Two rows of three fields: VEL PROB SLIDE / CHANCE TIME LENGTH. The selected field is
  // filled; a field whose label and value do not both fit drops its label.
  static const char* const kLabels[kNoteSettingsFields] = {
      "VEL", "PROB", "SLIDE", "CHANCE", "TIME", "LENGTH"};
  for (int i = 0; i < kNoteSettingsFields; ++i) {
    if (isDx() && i == 2) continue;  // No local slide or receiver-mode controls.
    const int col = i % TimingWindow::kLocalCols;
    const int row = i / TimingWindow::kLocalCols;
    const int cx = x0 + col * TimingWindow::kLocalCellW;
    const int ry = rowY + row * TimingWindow::kLocalRowH;
    const int cw = TimingWindow::kLocalCellW - 1;
    const bool sel = i == note_settings_field_;
    const int valueW = textWidth(gfx, values[i]);
    const bool withLabel = textWidth(gfx, kLabels[i]) + valueW + 4 <= cw;
    if (sel) gfx.fillRect(cx, ry, cw, TimingWindow::kLocalRowH, p.focus);
    // Labels are dim, values bright (or accent when customised), so the two read apart.
    if (sel) {
      gfx.setTextColor(p.invert);
    } else {
      gfx.setTextColor(COLOR_LABEL);
    }
    if (withLabel) gfx.drawText(cx + 1, ry, kLabels[i]);
    const bool custom = mixed[i] ||
        (i == kNoteTimeField && !barSel && (anchor.startTick % kNoteCellTicks) != 0) ||
        (i == kNoteLengthField && !barSel &&
         anchor.durationSubticks != kNoteCellTicks * PhraseRuntime::kSubticksPerTick) ||
        (i != kNoteTimeField && i != kNoteLengthField &&
         GroovePuterUndo::StepSettingMarks::melodyFieldCustom(anchor, i));
    if (!sel) gfx.setTextColor(custom ? p.accent : COLOR_WHITE);
    gfx.drawText(cx + cw - 1 - valueW, ry, values[i]);
  }

  // The window's keys go to the shell info line (the roll and list publish theirs first).
  UI::publishShellInfo("UP/DN FIELD L/R VALUE", "ENT/ESC CLOSE");
}

bool SynthSequencerPage::changeProjectKey(bool tonic) {
  auto& params = mini_acid_.sceneManager().currentScene().generatorParams;
  const auto apply = [&]() {
    if (tonic) {
      params.scaleRoot = ProjectKey::pitchClass(params.scaleRoot + 1);
    } else {
      params.scale = static_cast<ScaleType>(ProjectKey::nextScale(
          static_cast<ProjectKey::ScaleTypeValue>(params.scale)));
    }
  };
  if (audio_guard_) audio_guard_(apply);
  else apply();
  GroovePuterState::markSceneMutated();
  char label[16];
  ProjectKey::format(ProjectKey::pitchClass(params.scaleRoot),
                     static_cast<ProjectKey::ScaleTypeValue>(params.scale),
                     label, sizeof(label));
  char toast[40];
  std::snprintf(toast, sizeof(toast), "%s  NOTES STAY", label);
  UI::showToast(toast, 1400);
  return true;
}

// Alt+R on NOTES, or the Cardputer Opt key from any tab: STEPS <-> MELODY.
bool SynthSequencerPage::toggleSource() {
  range_.reset();
  bar_preview_ = false;
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  if (synth_tab_ != SynthTab::Notes) setSynthTab(SynthTab::Notes);
  if (isDx()) return selectDxSource(false);
  const auto result = PhraseSourceToggle::switchSource(mini_acid_, audio_guard_, voice_index_);
  if (result == PhraseSourceToggle::Result::MadePhrase) {
    vary_original_.reset();
    UI::showToast("MELODY <- STEPS", 1500);
  } else if (result == PhraseSourceToggle::Result::Rejected) {
    UI::showToast("MELODY FAILED", 1500);
  } else {
    UI::showToast(usesMelody()
                      ? "SOURCE: MELODY"
                      : "SOURCE: STEPS",
                  1000);
  }
  return true;
}

bool SynthSequencerPage::usesMelody() const {
  return isDx() ? mini_acid_.sceneManager().currentScene().dxMelodyActive()
                : mini_acid_.currentSequencedSource(voice_index_) == MiniAcid::SequencedSource::Phrase;
}

int SynthSequencerPage::editorSlot() const {
  return isDx() ? mini_acid_.sceneManager().currentScene().dx.selected
                : mini_acid_.display303PatternIndex(voice_index_);
}

const DxMelodyBank::Buffer* SynthSequencerPage::readableMelody() const {
  return isDx() ? mini_acid_.sceneManager().currentScene().dxMelodies.active(editorSlot())
                : mini_acid_.readableWorkingMelody(voice_index_);
}

// Called by note tools only after the source has been resolved.
const DxMelodyBank::Buffer& SynthSequencerPage::editorPhrase() const {
  return isDx() ? *readableMelody() : mini_acid_.currentPhraseBuffer(voice_index_);
}

bool SynthSequencerPage::selectDxSource(bool empty) {
  auto& scene = mini_acid_.sceneManager().currentScene();
  const int slot = scene.dx.selected;
  if (slot >= 16) return false;
  auto& bank = scene.dxMelodies;
  auto& held = bank.slots[slot];
  const bool enable = empty || !scene.dxMelodyActive();
  if (!held) {
    // Opt projects STEPS only once. Returning to either source preserves edits.
    std::shared_ptr<DxMelodyBank::Buffer> fresh(new (std::nothrow) DxMelodyBank::Buffer());
    if (!fresh) { UI::showToast("NO MEMORY FOR MELODY", 1200); return true; }
    if (!empty) {
      for (unsigned i = 0; i < 16; ++i) {
        const auto& step = scene.dx.patterns[slot].steps[i];
        if (!step.note) continue;
        fresh->events[fresh->count++] = {static_cast<uint16_t>(24 * i),
            static_cast<uint16_t>(step.gate * PhraseRuntime::kSubticksPerTick),
            step.note, step.velocity};
      }
    }
    audio_guard_([&] { held.swap(fresh); });
  }
  if (scene.dxMelodyActive() != enable) {
    audio_guard_([&] { mini_acid_.setDxMelodyActive(enable); });
    GroovePuterState::markSceneMutated();
  }
  resetDxSelection();
  if (empty) phrase_view_ = PhraseView::Roll;
  if (empty && held->count) return clearMelody();
  UI::showToast(enable ? "SOURCE: MELODY" : "SOURCE: STEPS", 900);
  return true;
}

void SynthSequencerPage::resetDxSelection() {
  range_.reset();
  bar_preview_ = false;
  hold_active_ = false;
  last_recorded_note_ = external_audition_note_ = -1;
  StepCapture::forget(this);
  pattern_page_->resetInputModes();
  phrase_cursor_ = {};
  first_note_pitch_ = PhraseNotesInsertEdit::kFallbackNote;
  phrase_selection_ = {};
  roll_view_.invalidate();
  note_settings_open_ = melody_bar_selected_ = false;
  chord_focus_event_ = -1;
  pattern_page_->clearSelection();
  phrase_list_top_ = 0;
  vary_original_.reset();
}

// One shortcut contract for all three voices. Key repeat must not turn one
// held Tab into a round trip or swallow a quick second press of a different key.
bool SynthSequencerPage::handleSynthNavigation(UIEvent& event) {
  if (event.event_type != GROOVEPUTER_KEY_DOWN || event.meta) return false;
  if (UIInput::isTab(event)) {
    if (event.repeat || event.ctrl) return true;
    if (event.alt) {
      setSynthTab(synth_tab_ == SynthTab::Midi ? SynthTab::Knobs : SynthTab::Midi);
    } else {
      setSynthTab(synth_tab_ == SynthTab::Notes || synth_tab_ == SynthTab::Midi
                  ? SynthTab::Knobs : SynthTab::Notes);
    }
    return true;
  }
  if (synth_tab_ == SynthTab::Notes || event.ctrl || event.alt) return false;
  if (synth_tab_ == SynthTab::More && params_page_->chooserOpen()) return false;
  if (UIInput::isBack(event) || event.key == 0x7f || event.scancode == GROOVEPUTER_ESCAPE) {
    if (event.repeat) return true;
    if (synth_tab_ == SynthTab::Midi && midi_page_->inDetail()) {
      midi_page_->closeDetail();
    } else {
      const bool escape = event.key == 27 || event.scancode == GROOVEPUTER_ESCAPE;
      setSynthTab(synth_tab_ == SynthTab::More || (synth_tab_ == SynthTab::Midi && !escape)
                  ? SynthTab::Knobs : SynthTab::Notes);
    }
    return true;
  }
  if (!isDx() && synth_tab_ == SynthTab::Knobs && UIInput::isConfirm(event)) {
    if (!event.repeat) setSynthTab(SynthTab::More);
    return true;
  }
  return false;
}

bool SynthSequencerPage::handleDxEvent(UIEvent& event) {
  const bool key = event.event_type == GROOVEPUTER_KEY_DOWN;
  const bool app = event.event_type == GROOVEPUTER_APPLICATION_EVENT;
  if (mini_acid_.isPageLoading()) return false;
  if (pattern_page_->stepSettingsOpen()) return MultiPage::handleEvent(event);
  if (note_settings_open_) return !key || handleNoteSettingsKey(event);
  if (handleMelodyRange(event)) return true;
  if (app && event.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE) return toggleSource();
  if (handleSynthNavigation(event)) return true;
  if (isOutputCycleKey(event)) {
    if (event.repeat) return true;
    const bool enable = !mini_acid_.dxLocalEnabled();
    auto apply = [&] { mini_acid_.setDxLocalEnabled(enable); };
    if (audio_guard_) audio_guard_(apply); else apply();
    UI::showToast(mini_acid_.dxLocalEnabled() ? "DX 303 ON" :
                  (enable ? "NO MEMORY" : "DX 303 OFF"), 900);
    return true;
  }
  if (synth_tab_ == SynthTab::Midi) return midi_page_->handleEvent(event);
  if (synth_tab_ == SynthTab::Knobs) {
    if (isSourceToggleKey(event)) return toggleSource();
    return MultiPage::handleEvent(event);
  }
  const bool melody = usesMelody();
  if ((melody || GroovePuterUndo::undoOwner().kind() == GroovePuterUndo::UndoKind::DxMelody) &&
      GroovePuterUndoUx::isUndoEvent(event)) {
    const bool redo = GroovePuterUndo::undoOwner().nextIsRedo();
    const auto result = GroovePuterUndo::toggleDxMelodyUndo(
        mini_acid_.sceneManager().currentScene(), audio_guard_);
    UI::showToast(result == GroovePuterUndo::UndoResult::Restored
        ? (redo ? "REDO: MELODY" : "UNDO: MELODY  FN+CTRL+Z REDO") : "NO DX MELODY UNDO", 900);
    return true;
  }
  if (melody && app) {
    switch (event.app_event_type) {
      case GROOVEPUTER_APP_EVENT_CYCLE_GRID: return cycleMelodyGrid();
      case GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE: return handleExternalNote(event.x, event.y);
      case GROOVEPUTER_APP_EVENT_EXTERNAL_NUDGE: return handleExternalNudge(event.x);
      case GROOVEPUTER_APP_EVENT_EXTERNAL_MOD: return handleExternalMod();
      case GROOVEPUTER_APP_EVENT_EXTERNAL_CLEAR: return clearMelody();
      default: break;
    }
  }
  if (melody && GroovePuterMaterialDevelopmentUx::isDevelopEvent(event)) return varyMelodyBar();
  if (GroovePuterMaterialAcceptUx::isAcceptEvent(event)) {
    UI::showToast("DX IN PROJECT  SAVE PROJECT", 1100);
    return true;
  }
  if (GroovePuterMaterialDevelopmentUx::isDiscardEvent(event)) {
    UI::showToast("DX: CTRL+Z UNDO", 900);
    return true;
  }
  if (handleNotesKey(event, melody)) return true;
  return !melody && MultiPage::handleEvent(event);
}

bool SynthSequencerPage::handleNotesKey(UIEvent& ui_event, bool phraseNotes) {
  if (synth_tab_ == SynthTab::Notes && isSourceToggleKey(ui_event)) {
    return toggleSource();
  }

  if (synth_tab_ == SynthTab::Notes && isNewMelodyKey(ui_event)) {
    return newEmptyMelody();
  }

  // Ctrl+Backspace: clear the whole melody (undoable), before the plain Backspace delete below.
  if (phraseNotes && ui_event.event_type == GROOVEPUTER_KEY_DOWN && ui_event.ctrl &&
      !ui_event.alt && !ui_event.meta && (ui_event.key == '\b' || ui_event.key == 0x7F)) {
    return clearMelody();
  }

  if (phraseNotes && ui_event.event_type == GROOVEPUTER_KEY_DOWN &&
      ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    const int nav = UIInput::navCode(ui_event);
    if (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT) {
      return jumpPhraseBar(nav == GROOVEPUTER_RIGHT ? +1 : -1);
    }
    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
      return shiftPitch(nav == GROOVEPUTER_UP ? +1 : -1, PitchStep::Semitone);
    }
  }

  // The shared rotate chord belongs only to the fixed 16-step editor.
  // Consume it on a Melody so the sketch's letter fallback cannot change BPM.
  if (phraseNotes && GroovePuterLiveControl::rotateChord(ui_event)) {
    UI::showToast("ROTATE: STEPS ONLY", 900);
    return true;
  }
  if (phraseNotes && handleMelodyBarKey(ui_event)) return true;
  if (synth_tab_ == SynthTab::Notes && (phraseNotes || pattern_page_->slotKeysNavigate()) &&
      handleMelodySlotKey(ui_event)) return true;
  if (phraseNotes && handlePhraseNotesEvent(ui_event)) return true;

  return false;
}

bool SynthSequencerPage::handleEvent(UIEvent& ui_event) {
  if (isDx()) return handleDxEvent(ui_event);
  if (!GroovePuterUi::ExternalDeviceStudio::anyOpen() && handleAnswer(ui_event)) return true;
  if (GroovePuterUi::ExternalDeviceStudio::anyOpen()) {
    namespace Studio = GroovePuterUi::ExternalDeviceStudio;
    return Studio::handleTransition(ui_event, mini_acid_, audio_guard_, voice_index_) ||
           Studio::handleEvent(ui_event, mini_acid_, audio_guard_, voice_index_);
  }
  // Inline engine/preset confirmation and SOUND naming own their editing keys.
  if (synth_tab_ == SynthTab::More && params_page_->chooserOpen() && !UIInput::isTab(ui_event))
    return params_page_->handleEvent(ui_event);
  if ((range_ || bar_preview_) && handleMelodyRange(ui_event)) return true;
  if (UIInput::seqtrakShortcut(ui_event)) {
    using namespace GroovePuterUi;
    if (ui_event.repeat || note_settings_open_ ||
        (pattern_page_ && pattern_page_->stepSettingsOpen())) return true;
    auto origin = EditorOrigin::atStep(voice_index_, -1, EditorView::Steps);
    if (synth_tab_ == SynthTab::Notes) {
      if (usesMelody()) {
        origin.view = phrase_view_ == PhraseView::List ? EditorView::List : EditorView::Roll;
        origin.position = PhraseNotesCursor::tick(phrase_cursor_) * 80;
        const auto& phrase = editorPhrase();
        const int selected = editTargetNote();
        if (selected >= 0 && selected < phrase.count) {
          const auto note = PhraseNotesView::event(phrase, selected);
          origin.position = note.start;
          origin.pitch = note.pitch;
        }
      } else if (pattern_page_) {
        origin = EditorOrigin::atStep(voice_index_, pattern_page_->activePatternStep(),
                                      EditorView::Steps);
      }
    }
    return ExternalDeviceStudio::openLinked(mini_acid_, audio_guard_, origin);
  }
  const bool localMelody = synth_tab_ == SynthTab::Notes &&
      usesMelody();
  if (localMelody && !note_settings_open_ &&
      ui_event.event_type == GROOVEPUTER_KEY_DOWN && ui_event.alt &&
      !ui_event.ctrl && !ui_event.meta && !ui_event.shift &&
      (ui_event.key == 'i' || ui_event.key == 'I' || ui_event.scancode == GROOVEPUTER_I)) {
    if (ui_event.repeat) return true;
    if (mini_acid_.isPlaying()) {
      UI::showToast("STOP FIRST TO COMPARE", 1200);
      return true;
    }
    if (GroovePuterMidi::externalClockOwnsTransport()) {
      UI::showToast("COMPARE USES LOCAL TRANSPORT", 1200);
      return true;
    }
    if (mini_acid_.songModeEnabled()) {
      UI::showToast("COMPARE: ALT+M FOR PATTERN", 1500);
      return true;
    }
    hold_active_ = false;
    const auto compare = [&]() {
      if (mini_acid_.acceptedMelodyAuditionActive(voice_index_)) {
        mini_acid_.endAcceptedMelodyAudition(voice_index_);
        UI::showToast("WORKING  SPACE LISTEN", 1200);
        return;
      }
      using Result = MiniAcid::MelodyCompareResult;
      const Result result = mini_acid_.armAcceptedMelodyAudition(voice_index_);
      UI::showToast(result == Result::Ready ? "SAVED  SPACE LISTEN"
                    : result == Result::NoMemory ? "COMPARE: LOW MEMORY"
                    : result == Result::LoadFailed ? "SAVED LOAD FAILED"
                    : "COMPARE NEEDS SAVED + WORKING", 1200);
    };
    const auto guarded = [&]() {
      if (audio_guard_) audio_guard_(compare);
      else compare();
    };
    // Cardputer dispatch is already guarded; step outside that scope so
    // the compare's guard owns the SD I/O window at depth one.
    if (auto* gate = mini_acid_.audioMutationGate()) gate->prepareOutsideDispatch(guarded);
    else guarded();
    return true;
  }
  // Space uses normal transport. Any other local action returns to Working
  // first, so ACCEPT, DISCARD and Undo can never target the audition buffer.
  if (mini_acid_.acceptedMelodyAuditionActive(voice_index_) &&
      ((ui_event.event_type == GROOVEPUTER_KEY_DOWN && ui_event.key != ' ') ||
       ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT)) {
    const auto end = [&]() { mini_acid_.endAcceptedMelodyAudition(voice_index_); };
    if (audio_guard_) audio_guard_(end);
    else end();
  }
  if (!range_ && !bar_preview_ && handleMelodyRange(ui_event)) return true;
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE) {
    // STEP SETTINGS is modal: Opt is ignored while it is open.
    if (note_settings_open_) return true;
    if (pattern_page_ && pattern_page_->stepSettingsOpen()) return true;
    return toggleSource();
  }
  if (synth_tab_ == SynthTab::Notes &&
      usesMelody() &&
      note_settings_open_ && ui_event.event_type == GROOVEPUTER_KEY_DOWN) {
    return handleNoteSettingsKey(ui_event);
  }
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_CYCLE_GRID) {
    if (synth_tab_ != SynthTab::Notes ||
        !usesMelody()) {
      return false;
    }
    return cycleMelodyGrid();
  }
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_NUDGE) {
    return handleExternalNudge(ui_event.x);
  }
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_MOD) {
    return handleExternalMod();
  }
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_CLEAR) {
    return clearMelody();
  }
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_EXTERNAL_NOTE) {
    return handleExternalNote(static_cast<uint8_t>(ui_event.x), static_cast<uint8_t>(ui_event.y));
  }
  if (!pattern_page_->stepSettingsOpen() && handleSynthNavigation(ui_event)) return true;
  // Resolve modified commands before their unmodified base key. This keeps
  // Alt/Ctrl/Meta+Enter from falling through to GO while NEXT is available.
  if (GroovePuterMaterialAcceptUx::isAcceptEvent(ui_event)) {
    return GroovePuterMaterialAcceptUx::handleAccept(mini_acid_, voice_index_);
  }
  if (GroovePuterMaterialDevelopmentUx::isDiscardEvent(ui_event)) {
    return GroovePuterMaterialDevelopmentUx::handleDiscard(mini_acid_, voice_index_);
  }
  // Editing sound or MIDI must never accept a pending note variation.
  if (synth_tab_ == SynthTab::Notes && GroovePuterMaterialDevelopmentUx::isCancelEvent(ui_event, mini_acid_, voice_index_)) {
    return GroovePuterMaterialDevelopmentUx::handleCancel(mini_acid_, voice_index_);
  }
  if (synth_tab_ == SynthTab::Notes && pattern_page_ &&
      !usesMelody() &&
      pattern_page_->blockOtherSlotDevelopment(ui_event)) return true;
  if (synth_tab_ == SynthTab::Notes && GroovePuterMaterialDevelopmentUx::isGoEvent(ui_event, mini_acid_, voice_index_)) {
    return GroovePuterMaterialDevelopmentUx::handleGo(mini_acid_, voice_index_);
  }
  // Plain D is DEVELOP only on NOTES; KNOBS and MORE own D (Env Amount +).
  // On NOTES it is a pitch while NOTE ENTRY is on for the STEPS
  // (PatternEditPage keeps the same rule); outside NOTE ENTRY it is Develop.
  const bool noteEntryOnSteps =
      synth_tab_ == SynthTab::Notes && pattern_page_ &&
      pattern_page_->noteEntryActive() &&
      !usesMelody();
  const bool developOwnsPlainD =
      synth_tab_ == SynthTab::Notes && !noteEntryOnSteps;
  // MELODY edits one bar in place. STEPS prepares a variation in NEXT.
  if (developOwnsPlainD &&
      usesMelody() &&
      GroovePuterMaterialDevelopmentUx::isDevelopEvent(ui_event)) {
    return varyMelodyBar();
  }
  if (developOwnsPlainD &&
      GroovePuterMaterialDevelopmentUx::isDevelopEvent(ui_event)) {
    return GroovePuterMaterialDevelopmentUx::handleDevelop(
        mini_acid_, voice_index_, GroovePuterDevelopment::TransformationKind::Revoice);
  }
  if (GroovePuterMaterialDevelopmentUx::isVaryEvent(ui_event)) {
    return GroovePuterMaterialDevelopmentUx::handleDevelop(
        mini_acid_, voice_index_, GroovePuterDevelopment::TransformationKind::Connect);
  }

  const bool phraseNotes =
      synth_tab_ == SynthTab::Notes &&
      usesMelody();

  if (synth_tab_ == SynthTab::Notes && GroovePuterUndoUx::isUndoEvent(ui_event)) {
    auto& owner = GroovePuterUndo::undoOwner();
    if (owner.hasUndo() &&
        owner.kind() == GroovePuterUndo::UndoKind::RuntimePhrase) {
      const bool redo = owner.nextIsRedo();
      const auto result =
          owner.toggleRuntimePrepared<GroovePuterUndo::RuntimePhraseUndoPayload>(
              GroovePuterUndo::UndoKind::RuntimePhrase,
              [&](const GroovePuterUndo::RuntimePhraseUndoPayload& retained) {
                return GroovePuterUndo::validRuntimePhraseUndoPayload(retained) &&
                       retained.voiceIndex == static_cast<uint8_t>(voice_index_) &&
                       (phraseNotes || (redo && retained.redoFromSteps));
              },
              [&](GroovePuterUndo::RuntimePhraseUndoPayload& retained) {
                const auto exchange = [&]() {
                  auto& live = mini_acid_.currentPhraseBuffer(voice_index_);
                  GroovePuterUndo::exchangeFixedValue(live, retained.before);
                  const auto currentSource = mini_acid_.currentSequencedSource(voice_index_);
                  mini_acid_.setSequencedSource(
                      voice_index_,
                      static_cast<MiniAcid::SequencedSource>(retained.source));
                  retained.redoFromSteps = !redo && retained.source ==
                      static_cast<uint8_t>(MiniAcid::SequencedSource::Pattern);
                  retained.source = static_cast<uint8_t>(currentSource);
                };
                if (audio_guard_) audio_guard_(exchange);
                else exchange();
              });

      if (result == GroovePuterUndo::UndoResult::Restored) {
        UI::showToast(redo ? "REDO: MATERIAL" : "UNDO: MATERIAL", 900);
      } else if (result == GroovePuterUndo::UndoResult::Expired) {
        UI::showToast(redo ? "REDO: EXPIRED" : "UNDO: EXPIRED", 900);
      } else {
        UI::showToast(GroovePuterUndoUx::fallbackToast(owner.hasUndo()), 900);
      }
      return true;
    }
  }

  if (handleNotesKey(ui_event, phraseNotes)) return true;

  // B switches the sound bank from the KNOBS and MORE tabs too; NOTES does it in the pattern page.
  if (synth_tab_ != SynthTab::Notes && ui_event.event_type == GROOVEPUTER_KEY_DOWN &&
      !ui_event.alt && !ui_event.ctrl && !ui_event.meta && !mini_acid_.songModeEnabled()) {
    const char lowerKey = ui_event.key
        ? static_cast<char>(std::tolower(static_cast<unsigned char>(ui_event.key)))
        : 0;
    if (lowerKey == 'b' || ui_event.scancode == GROOVEPUTER_B) {
      if (mini_acid_.hasUnsavedWorkingMelody(voice_index_)) {
        UI::showToast("ALT+ENTER SAVE", 1200);
        return true;
      }
      const int next = (mini_acid_.current303BankIndex(voice_index_) + 1) % kBankCount;
      auto switchBank = [&]() { mini_acid_.tryManual303BankSwitch(voice_index_, next); };
      if (audio_guard_) audio_guard_(switchBank);
      else switchBank();
      char msg[12];
      std::snprintf(msg, sizeof(msg), "BANK %c", 'A' + next);
      UI::showToast(msg, 800);
      return true;
    }
  }

  if (!phraseNotes && GroovePuterUndoUx::isUndoEvent(ui_event) &&
      synth_tab_ == SynthTab::Notes) {
    auto& owner = GroovePuterUndo::undoOwner();
    if (owner.hasUndo() && owner.kind() == GroovePuterUndo::UndoKind::Pattern) {
      const bool redo = owner.nextIsRedo();
      const bool handled = MultiPage::handleEvent(ui_event);
      if (handled && owner.hasUndo() &&
          owner.kind() == GroovePuterUndo::UndoKind::Pattern &&
          owner.nextIsRedo() != redo) {
        UI::showToast(redo ? "REDO: STEPS" : "UNDO: STEPS", 900);
      }
      return handled;
    }
  }

  if (isOutputCycleKey(ui_event)) {
    const GroovePuterOutput::Track track = voice_index_ == 0
        ? GroovePuterOutput::Track::SynthA
        : GroovePuterOutput::Track::SynthB;
    const GroovePuterOutput::Mode next =
        GroovePuterOutput::hasExplicitMode(track)
            ? GroovePuterOutput::cycleMode(GroovePuterOutput::mode(track))
            : GroovePuterOutput::Mode::Layer;

    bool changed = false;
    auto apply = [&]() {
      changed = GroovePuterOutput::applyModeWithLocalCleanup(mini_acid_, track, next);
    };
    if (audio_guard_) audio_guard_(apply);
    else apply();

    if (changed) GroovePuterState::markSceneMutated();
    char toast[48];
    std::snprintf(toast, sizeof(toast), "SYNTH %c OUT:%s",
                  voice_index_ == 0 ? 'A' : 'B',
                  GroovePuterOutput::modeName(next));
    UI::showToast(toast, 1200);
    return true;
  }

  if (phraseNotes) return false;
  return MultiPage::handleEvent(ui_event);
}

const std::string& SynthSequencerPage::getTitle() const {
  if (synth_tab_ == SynthTab::Notes &&
      usesMelody()) {
    return phrase_title_;
  }
  if (synth_tab_ == SynthTab::Notes && pattern_page_) {
    return pattern_page_->getTitle();
  }
  if (synth_tab_ == SynthTab::Midi && midi_page_) return midi_page_->getTitle();
  if (params_page_) return params_page_->getTitle();
  return fallback_title_;
}

void SynthSequencerPage::setContext(int context) {
  if (isDx()) { onEnter(context); return; }
  setSynthTab(SynthTab::Notes);
  if (pattern_page_) pattern_page_->setContext(context);
}

void SynthSequencerPage::setVisualStyle(VisualStyle style) {
  if (pattern_page_) pattern_page_->setVisualStyle(style);
  if (params_page_) params_page_->setVisualStyle(style);
}

// A recorded key held past kHoldThresholdMs: the note (every note of its chord)
// grows one grid cell, then one more per cell of time at the current tempo,
// until the key is released, the next cell holds another note, or the Melody
// ends. The cursor follows the end so the next key lands after it.
//
// Growth deliberately publishes no Undo receipt of its own: the retained
// receipt is the one the key's insert just committed (state before the key),
// so Ctrl+Z removes the whole held note in one step, as one gesture.
void SynthSequencerPage::extendHeldNote() {
  if (!hold_active_) return;
  if (external_audition_note_ < 0 || last_recorded_note_ < 0 ||
      synth_tab_ != SynthTab::Notes ||
      !usesMelody()) {
    hold_active_ = false;
    return;
  }
  const uint32_t elapsed = millis() - hold_press_ms_;
  if (elapsed < kHoldThresholdMs) return;
  const RuntimePhraseEdit::Grid grid = phrase_cursor_.grid;
  const uint16_t cell = PhraseNotesCursor::quantumTicks(grid);
  const float bpm = mini_acid_.bpm();
  if (cell == 0 || !(bpm > 0.0f)) {
    hold_active_ = false;
    return;
  }
  // A bar is four beats: one cell lasts cell / kTicksPerBar of 240000 / bpm ms.
  const float cellMs = static_cast<float>(cell) * 240000.0f /
                       (static_cast<float>(PhraseRuntime::kTicksPerBar) * bpm);
  const uint32_t due = 1u + static_cast<uint32_t>(
      static_cast<float>(elapsed - kHoldThresholdMs) / cellMs);
  if (hold_grown_cells_ >= due) return;

  const auto& live = editorPhrase();
  std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> after(
      new (std::nothrow) PhraseRuntime::RuntimeSynthEventBuffer());
  if (!after) return;
  const uint16_t start = last_recorded_start_;
  uint16_t grown = 0;
  bool blocked = false;
  uint32_t endTick = 0;
  const auto result = RuntimePhraseEdit::prepare(
      live, *after, [&](PhraseRuntime::RuntimeSynthEventBuffer& candidate) {
        while (!blocked && hold_grown_cells_ + grown < due) {
          uint32_t endSubtick = 0;
          for (uint16_t i = 0; i < candidate.count; ++i) {
            const auto& event = candidate.events[i];
            if (event.startTick != start) continue;
            endSubtick = std::max<uint32_t>(
                endSubtick,
                static_cast<uint32_t>(event.startTick) *
                        PhraseRuntime::kSubticksPerTick +
                    event.durationSubticks);
          }
          endTick = (endSubtick + PhraseRuntime::kSubticksPerTick - 1u) /
                    PhraseRuntime::kSubticksPerTick;
          if (endSubtick == 0 || endTick + cell > candidate.lengthTicks) {
            blocked = true;
            break;
          }
          for (uint16_t i = 0; i < candidate.count; ++i) {
            const uint16_t other = candidate.events[i].startTick;
            if (other != start && other >= endTick && other < endTick + cell) {
              blocked = true;
              break;
            }
          }
          if (blocked) break;
          for (uint16_t i = 0; i < candidate.count; ++i) {
            if (candidate.events[i].startTick != start) continue;
            if (RuntimePhraseEdit::resizeEventByGrid(candidate, i, 1, grid) !=
                RuntimePhraseEdit::EventEditResult::Changed) {
              blocked = true;
            }
          }
          if (blocked) break;
          endTick += cell;
          ++grown;
        }
      });
  if (blocked) hold_active_ = false;
  if (result != RuntimePhraseEdit::PrepareResult::Ready || grown == 0) return;

  const auto apply = [&]() {
    if (isDx()) {
      auto& scene = mini_acid_.sceneManager().currentScene();
      if (auto* dx = GroovePuterUndo::writableDxMelody(scene)) {
        GroovePuterUndo::undoOwner().amendPrepared<GroovePuterUndo::DxMelodyUndoPayload>(
            GroovePuterUndo::UndoKind::DxMelody,
            [&] { *dx = *after; });
      }
    } else {
      (void)RuntimePhraseEdit::commit(mini_acid_.currentPhraseBuffer(voice_index_), *after);
    }
  };
  if (audio_guard_) audio_guard_(apply);
  else apply();
  hold_grown_cells_ = static_cast<uint16_t>(hold_grown_cells_ + grown);
  phrase_cursor_.cell = static_cast<uint8_t>((endTick - 1u) / cell);
  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, after->lengthTicks);
}

void SynthSequencerPage::onExit() {
  range_.reset();
  bar_preview_ = false;
  if (params_page_) params_page_->onExit();
  if (midi_page_) midi_page_->closeDetail();
  if (isDx()) {
    resetDxSelection();
    return;
  }
  const auto end = [&]() {
    mini_acid_.finishAnswer(voice_index_, false);
    mini_acid_.endAcceptedMelodyAudition(voice_index_);
  };
  if (audio_guard_) audio_guard_(end);
  else end();
  GroovePuterUi::ExternalDeviceStudio::closeEditors();
  MultiPage::onExit();
  // The pair is sticky per synth: leaving the page does not stop it.
  if (pattern_page_) pattern_page_->resetInputModes();
}

void SynthSequencerPage::onEnter(int context) {
  range_.reset();
  bar_preview_ = false;
  if (isDx()) {
    // A direct track jump recalls the editor. A specific slot opens its notes.
    if (context > 0 && context <= 16) setSynthTab(SynthTab::Notes);
    if (context > 0 && context <= 16 && editorSlot() != context - 1) {
      audio_guard_([&] {
        mini_acid_.cancelPairPlay(voice_index_, "DX context");
        mini_acid_.sceneManager().currentScene().dx.selected = context - 1;
      });
      GroovePuterState::markSceneMutated();
    }
    resetDxSelection();
    pattern_page_->syncSongPatternContext();
    pattern_page_->syncPairViewFromEngine();
    return;
  }
  MultiPage::onEnter(context);
  // The pair view follows the engine: on when this synth's pair plays.
  if (pattern_page_) pattern_page_->syncPairViewFromEngine();
  if (context != PlayerHubNavigation::kOpenGrabbedMelodyContext) return;

  // GRAB has already saved and activated this slot. A cached page can still
  // be on the MIDI tab or editing a note from the previous melody.
  setSynthTab(SynthTab::Notes);
  phrase_view_ = PhraseView::Roll;
  roll_view_.invalidate();
  phrase_list_top_ = 0;
  note_settings_open_ = melody_bar_selected_ = hold_active_ = false;
  last_recorded_note_ = -1;
  vary_original_.reset();

  // Focus the first onset even when the captured window starts with rests.
  // Only the cursor is on the edit grid. Leave the note's timing untouched.
  const auto& phrase = editorPhrase();
  phrase_selection_ = PhraseSelectionState::first(phrase);
  chord_focus_event_ = phrase_selection_.active ? int16_t(phrase_selection_.eventIndex) : -1;
  const uint16_t quantum = PhraseNotesCursor::quantumTicks(phrase_cursor_.grid);
  phrase_cursor_.cell = quantum ? static_cast<uint8_t>(phrase_selection_.startTick / quantum) : 0;
  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  phrase_selection_.insertTick = PhraseNotesCursor::tick(phrase_cursor_);
}

void SynthSequencerPage::tick() {
  if (mini_acid_.answerFor(voice_index_)) {
    if (!mini_acid_.answerCurrent(voice_index_))
      audio_guard_([&] { mini_acid_.finishAnswer(voice_index_, false); });
    return;
  }
  if (isDx()) {
    extendHeldNote();
    if (synth_tab_ == SynthTab::Notes && !usesMelody()) pattern_page_->tick();
    return;
  }
  if (mini_acid_.acceptedMelodyAuditionCleanupDue(voice_index_)) {
    const auto end = [&]() { mini_acid_.endAcceptedMelodyAudition(voice_index_); };
    if (audio_guard_) audio_guard_(end);
    else end();
  }
  if (GroovePuterUi::ExternalDeviceStudio::anyOpen()) {
    GroovePuterUi::ExternalDeviceStudio::tick(mini_acid_.isPlaying(), millis());
    return;
  }
  extendHeldNote();
  if (synth_tab_ == SynthTab::Notes && pattern_page_ &&
      mini_acid_.currentSequencedSource(voice_index_) == MiniAcid::SequencedSource::Pattern) {
    pattern_page_->syncSongPatternContext();
    pattern_page_->tick();
  }
}

std::unique_ptr<MultiPageHelpDialog> SynthSequencerPage::getHelpDialog() {
  return std::make_unique<MultiPageHelpDialog>(*this);
}

int SynthSequencerPage::getHelpFrameCount() const {
  return isDx() ? 2 : 3;
}

void SynthSequencerPage::drawHelpFrame(IGfx& gfx, int frameIndex, Rect bounds) const {
  if (bounds.w <= 0 || bounds.h <= 0) return;
  switch (frameIndex) {
    case 0:
      drawHelpPage303PatternEdit(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    case 1:
      drawHelpPage303(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      break;
    case 2: {
      auto l = makeHelpLayout(gfx, bounds.x, bounds.y, bounds.w, bounds.h);
      int y = l.left_y;
      drawHelpHeading(gfx, l.left_x, y, "MELODY A/B: 1 BAR + EMPTY BAR");
      drawHelpItem(gfx, l.left_x, y += l.line_h, "ALT+F", "hear answer", COLOR_LABEL);
      drawHelpItem(gfx, l.left_x, y += l.line_h, "L/R", "change ending", COLOR_LABEL);
      drawHelpItem(gfx, l.left_x, y += l.line_h, "ENTER", "keep after HEARD", COLOR_LABEL);
      drawHelpItem(gfx, l.left_x, y += l.line_h, "ESC", "cancel", COLOR_LABEL);
      break;
    }
    default:
      break;
  }
}
