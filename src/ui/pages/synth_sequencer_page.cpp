#include "synth_sequencer_page.h"
#include "../phrase_notes_view.h"
#include "../components/melody_roll_note.h"
#include "../external_device_studio.h"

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
#include "../melody_playhead.h"
#include "../components/timing_window.h"
#include "../help_dialog_frames.h"
#include "../key_normalize.h"
#include "../phrase_chord_focus.h"
#include "../project_key.h"
#include "src/phrase/melody_bar_vary.h"
#include "src/phrase/melody_bar_clipboard.h"
#include "src/phrase/shared_melody_bar_clipboard.h"
#include "src/dsp/generated_melody.h"
#include "src/midi/transport_clock_runtime.h"
#include "src/audio/audio_mutation_gate.h"
#include "src/state/generation_shape_state.h"
#include "src/state/phrase_generation_request_state.h"
#include "src/state/scene_revision.h"
#include "../phrase_notes_projection.h"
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
#include "../ui_utils.h"
#include "../ui_input.h"
#include "../ui_theme.h"
#include "../undo_ux.h"
#include "../material_accept_ux.h"
#include "../material_development_ux.h"
#include "src/output/output_mode_runtime.h"
#include "src/state/scene_revision.h"
#include "src/state/step_setting_marks.h"
#include "src/state/synth_pattern_edit.h"
#include "src/state/undo_owner.h"
#include "src/state/undo_receipts.h"

namespace {
constexpr int kNotesTabStripX = 190;
constexpr int kParamsTabStripX = 172;
constexpr int kTabStripW = 38;  // fits a six-letter label such as NKM[I]
constexpr int kTabStripH = 11;
constexpr int kPatternNumbersX = 106;
constexpr int kPatternNumbersEndX = kPatternNumbersX + 8 * 10 - 1;
static_assert(kNotesTabStripX > kPatternNumbersEndX,
              "NOTES tab must stay after the pattern numbers");
static_assert(kNotesTabStripX + kTabStripW <= Layout::SCREEN_W,
              "NOTES tab must stay on screen");

inline IGfxColor synthTabColor(int voiceIndex) {
  return voiceIndex == 0 ? IGfxColor(0x33C8FF) : IGfxColor(0xFF4FCB);
}

// ALT+R switches between the two retained representations of one material.
// With no Melody yet it refuses (ALT+N makes an empty one; nothing is copied).
// The runtime still owns Pattern/Phrase internally; the UI exposes only the
// musical source truth: STEPS or MELODY.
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
      voice_index_(voice_index) {
  fallback_title_ = (voice_index_ == 0) ? "SYNTH A" : "SYNTH B";
  phrase_title_ = (voice_index_ == 0)
      ? "SYNTH A MELODY"
      : "SYNTH B MELODY";

  pattern_page_ = std::make_shared<PatternEditPage>(gfx, mini_acid, audio_guard, voice_index_);
  params_page_ = std::make_shared<TB303ParamsPage>(gfx, mini_acid, audio_guard, voice_index_);
  addPage(pattern_page_);
  addPage(params_page_);
  midi_page_ = std::make_shared<SynthMidiPage>(gfx, mini_acid, audio_guard, voice_index_);
  addPage(midi_page_);
  setSynthTab(SynthTab::Notes);
}

void SynthSequencerPage::setSynthTab(SynthTab tab) {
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

const char* SynthSequencerPage::activeTabName() const {
  switch (synth_tab_) {
    case SynthTab::Notes: return "[N]KMI";
    case SynthTab::Knobs: return "N[K]MI";
    case SynthTab::More: return "NK[M]I";
    case SynthTab::Midi: return "NKM[I]";
  }
  return "[N]KMI";
}

void SynthSequencerPage::drawTabIndicator(IGfx& gfx) const {
  const char* label = "[N]KMI";
  switch (synth_tab_) {
    case SynthTab::Notes: label = "[N]KMI"; break;
    case SynthTab::Knobs: label = "N[K]MI"; break;
    case SynthTab::More: label = "NK[M]I"; break;
    case SynthTab::Midi: label = "NKM[I]"; break;
  }

  const bool notesTab = synth_tab_ == SynthTab::Notes;
  const int x = notesTab ? kNotesTabStripX : kParamsTabStripX;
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

// A ringing tail past the next note's start: one thin line at mid-height of
// the note row, not a comb that reads as grey noise.
void drawMutedTail(IGfx& gfx, int fromX, int toX, int y, int h, IGfxColor color) {
  if (toX > fromX) gfx.fillRect(fromX, y + h / 2, toX - fromX, 1, color);
}

template<class Position>
void drawMelodyGrid(IGfx& gfx, int lowestNote, int tonic, Position tickToX,
                    uint32_t barStart, uint32_t beatTicks, uint32_t cursorTick) {
  const auto& bounds = Layout::CONTENT;
  const int planeX=bounds.x+24, planeW=bounds.w-28, planeTop=bounds.y+17;
  constexpr int kVisibleNotes=10, kRowH=5, kPlaneH=50;
  // Row names: the top and bottom rows, and every C in between when it does
  // not crowd them (a label is taller than a row).
  for (int row = 0; row < kVisibleNotes; ++row) {
    const int note = lowestNote + kVisibleNotes - 1 - row;
    const bool edge = row == 0 || row == kVisibleNotes - 1;
    const bool octave = (note % 12) == 0 && row >= 2 && row <= kVisibleNotes - 3;
    if (!edge && !octave) continue;
    if (note < 0 || note > 127) continue;
    char label[8];
    formatNoteName(static_cast<uint8_t>(note), label, sizeof(label));
    gfx.setTextColor(octave ? COLOR_WHITE : COLOR_LABEL);
    gfx.drawText(bounds.x + 4, planeTop + row * kRowH - 1, label);
  }

  // Every pitch row gets a dim dotted guide (one step darker than the old
  // separators); C rows and the project key's tonic row keep a stronger
  // dotted line. Beat lines are thin and dim, bar lines solid and a little
  // brighter, so a bar reads at a glance.
  for (int row = 0; row < kVisibleNotes; ++row) {
    const int note = lowestNote + kVisibleNotes - 1 - row;
    const int lineY = planeTop + row * kRowH + kRowH - 1;
    const int pitchClass = ((note % 12) + 12) % 12;
    if (pitchClass == tonic) {
      for (int x = planeX; x < planeX + planeW; x += 2) {
        gfx.fillRect(x, lineY, 1, 1, COLOR_LABEL);
      }
    } else if (pitchClass == 0) {
      gfx.fillRect(planeX, lineY, planeW, 1, COLOR_LIGHT_GRAY);
    } else {
      for (int x = planeX; x < planeX + planeW; x += 3) {
        gfx.fillRect(x, lineY, 1, 1, COLOR_GRAY);
      }
    }
  }

  for (int beat = 0; beat < 4; ++beat) {
    const int beatX =
        tickToX(barStart + static_cast<uint32_t>(beat) * beatTicks);
    const char label[2] = {static_cast<char>('1' + beat), '\0'};
    gfx.setTextColor(COLOR_LABEL);
    // Beat 1 is the left edge, where GRID already sits.
    if (beat > 0) gfx.drawText(beatX + 2, bounds.y + 9, label);
    gfx.fillRect(beatX, planeTop, 1, kPlaneH,
                 beat == 0 ? COLOR_LIGHT_GRAY : COLOR_GRAY);
  }
  // Bar lines: the left edge and the right end of this bar's plane.
  gfx.fillRect(planeX + planeW - 1, planeTop, 1, kPlaneH, COLOR_LIGHT_GRAY);

  // The dotted cursor goes under the notes so it never cuts a note.
  const int cursorX = tickToX(cursorTick);
  for (int y = planeTop; y < planeTop + kPlaneH; y += 2) {
    gfx.fillRect(cursorX, y, 1, 1, COLOR_LABEL);
  }

}

void drawMelodyListHighlight(IGfx& gfx, int y, bool selected, bool inBarSelection) {
    const auto& bounds = Layout::CONTENT;
    constexpr int kRowH=11;
    if (selected) {
      gfx.fillRect(bounds.x + 2, y - 1, bounds.w - 4, kRowH - 1,
                   IGfxColor(0x12233A));
      gfx.drawRect(bounds.x + 2, y - 1, bounds.w - 4, kRowH - 1, COLOR_WHITE);
    } else if (inBarSelection) {
      gfx.drawRect(bounds.x + 2, y - 1, bounds.w - 4, kRowH - 1, COLOR_WHITE);
    }

}

void drawMelodyBlock(IGfx& gfx, int x0, int audibleX, int y, int h, IGfxColor fill) {
    if (audibleX > x0) {
      MelodyRollNote::drawBody(gfx, x0, y,
          audibleX - x0 - (audibleX - x0 > 3 ? 1 : 0), h,
          fill, false, fill, false, fill);
    }
}

template<class Index, class Top, class NoteAt, class Accent>
void drawMelodyRows(IGfx& gfx, const Index* order, Top& top, int selectedRow,
                    int selectedIndex, int count, int cycle, IGfxColor color,
                    bool mono, bool barSelected, uint32_t focusBarStart,
                    NoteAt noteAt, Accent accent) {
  const uint32_t focusBarEnd = focusBarStart + PhraseNotesView::bar;
  constexpr int kRows = 5;
  constexpr int kRowH = 11;
  top = PhraseNotesView::scroll(top, selectedRow, count);

  const auto& bounds = Layout::CONTENT;
  const int laneX = bounds.x + 62;
  const int laneW = bounds.w - 62 - 4;
  const int listTop = bounds.y + 12;

  for (int beat = 0; beat < 4; ++beat) {
    const int beatX = laneX + (laneW * beat) / 4;
    gfx.fillRect(beatX, listTop - 2, 1, kRows * kRowH + 2, COLOR_LABEL);
  }

  for (int row = 0; row < kRows; ++row) {
    const uint16_t index = static_cast<uint16_t>(top + row);
    if (index >= count) break;
    const uint16_t eventIndex = order[index];
    auto event = noteAt(eventIndex);
    if (event.start < 0) event.start += cycle;
    const bool selected = eventIndex == selectedIndex;
    const bool inBarSelection =
        barSelected && uint32_t(event.start) >= focusBarStart && uint32_t(event.start) < focusBarEnd;
    const int y = listTop + row * kRowH;

    drawMelodyListHighlight(gfx, y, selected, inBarSelection);

    char label[16];
    char name[8];
    formatNoteName(event.pitch, name, sizeof(name));
    std::snprintf(label, sizeof(label), "%02u %s",
                  static_cast<unsigned>(index) + 1u, name);
    gfx.setTextColor(selected ? COLOR_WHITE : COLOR_LABEL);
    gfx.drawText(bounds.x + 5, y + 1, label);

    const uint32_t barTicks = PhraseNotesView::bar;
    const uint32_t start = event.start % barTicks;
    uint32_t audibleEnd = event.start +
        event.length;
    if (mono) for (uint16_t i = 0; i < count; ++i) {
      const int other = noteAt(i).start;
      if (other > event.start && uint32_t(other) < audibleEnd) audibleEnd = other;
    }
    const uint32_t storedEnd = event.start +
        event.length;

    const auto toX = [&](uint32_t tick) -> int {
      const uint32_t clamped = tick > barTicks ? barTicks : tick;
      return laneX + static_cast<int>(
          (clamped * static_cast<uint32_t>(laneW)) / barTicks);
    };
    const int x0 = toX(start);
    const int xAudible = toX(audibleEnd % barTicks == 0 && audibleEnd >= barTicks
                                 ? barTicks
                                 : audibleEnd - (event.start - start));
    const int xEnd = toX(storedEnd - (event.start - start));
    const bool accented = accent(eventIndex);
    const IGfxColor fill = selected ? COLOR_WHITE : (accented ? COLOR_WARN : color);
    if (xAudible > x0) gfx.fillRect(x0, y + 2, xAudible - x0, 5, fill);
    drawMutedTail(gfx, xAudible, xEnd, y + 2, 5, fill);
    if (accented && selected) {
      gfx.fillRect(x0, y + 1, std::max(1, xEnd - x0), 1, COLOR_WARN);
    }
  }

}
void drawRollNote(IGfx& gfx, int x0, int audibleX, int endX, int y, int h,
                  IGfxColor voiceColor, bool selected, bool carried,
                  bool accented=false, bool slide=false, bool customSet=false,
                  bool inBarSelection=false) {
    const IGfxColor fill = selected ? COLOR_WHITE : (accented ? COLOR_WARN : voiceColor);
    // One pixel short of the audible end so back-to-back notes stay apart.
    drawMelodyBlock(gfx, x0, audibleX, y, h, fill);
    drawMutedTail(gfx, audibleX, endX, y, h, fill);
    if (accented && selected) {
      gfx.fillRect(x0, y, std::max(1, endX - x0), 1, COLOR_WARN);
    }
    if (slide && endX > x0) {
      gfx.fillRect(std::max(x0, endX - 3), y - 1, std::min(3, endX - x0), 1,
                   COLOR_WHITE);
    }
    if (customSet && audibleX - x0 >= 3) {
      gfx.fillRect(x0 + 1, y + 1, 2, 2,
                   selected ? IGfxColor::Black() : COLOR_WHITE);
    }
    // A note carried in from the previous bar keeps a voice-coloured edge.
    if (carried) gfx.fillRect(x0, y, 1, h, voiceColor);
    if (selected || inBarSelection) {
      gfx.drawRect(x0 - 1, y - 2, std::max(3, endX - x0 + 2), h + 4,
                   COLOR_WHITE);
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
    drawNoteSettings(gfx);
  }
}

void SynthSequencerPage::drawPhraseRoll(IGfx& gfx) {
  const auto& bounds = Layout::CONTENT;
  gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, IGfxColor::Black());

  UI::publishShellFeelOverlay(false);

  const auto* melody = mini_acid_.readableWorkingMelody(voice_index_);
  if (!melody) {
    const bool isMelodyMaterial =
        mini_acid_.activeMaterial(voice_index_).kind ==
        GroovePuterMaterial::MaterialKind::Melody;
    gfx.setTextColor(COLOR_WHITE);
    gfx.drawText(bounds.x + 4, bounds.y + 20,
                 isMelodyMaterial ? "MELODY UNREADABLE" : "NO MELODY");
    UI::drawStandardFooter(gfx, "CTRL+Z UNDO", "");
    return;
  }
  const auto& phrase = *melody;

  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  const uint16_t cursorTick = PhraseNotesCursor::tick(phrase_cursor_);
  const uint8_t focusBar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const PhraseNotesViewport::Window viewport =
      PhraseNotesViewport::resolve(phrase.lengthTicks, focusBar);
  phrase_selection_ = PhraseSelectionState::resolve(phrase, phrase_selection_);
  if (!phrase_selection_.active) {
    phrase_selection_ = PhraseSelectionState::first(phrase);
  }
  const PhraseNotesSelection::Selection selection =
      phrase_selection_.active
          ? PhraseNotesSelection::Selection{
                true, phrase_selection_.eventIndex, {}}
          : PhraseNotesSelection::Selection{};
  const IGfxColor voiceColor = synthTabColor(voice_index_);
  const bool hasPending = mini_acid_.hasPendingMaterial(voice_index_);
  const bool isQueued = mini_acid_.isGoQueued(voice_index_);

  gfx.setTextColor(hasPending ? COLOR_ACCENT : voiceColor);
  // Which Melody this is, and whether it differs from what is saved in its
  // slot ('*'): "MATERIAL" said neither.
  char melodyLabel[12];
  std::snprintf(melodyLabel, sizeof(melodyLabel), "MEL %c%d%s",
                static_cast<char>('A' + mini_acid_.current303BankIndex(voice_index_)),
                mini_acid_.display303LocalPatternIndex(voice_index_) + 1,
                mini_acid_.hasUnsavedWorkingMelody(voice_index_) ? "*" : "");
  const bool hearingAccepted = mini_acid_.acceptedMelodyAuditionActive(voice_index_);
  const char* statusText = hearingAccepted ? "HEAR SAVED"
      : isQueued ? "GO QUEUED" : hasPending ? "NEXT READY" : melodyLabel;
  gfx.drawText(bounds.x + 4, bounds.y, statusText);
  gfx.setTextColor(COLOR_LABEL);
  const int keyX = bounds.x + 4 + textWidth(gfx, statusText) + 10;

  // Melody slot map of the current bank, right next to the [N]KM tab strip
  // (it used to run under it): the digit marks a slot holding an accepted
  // Melody (reachable with Q..I), '.' an empty one, and the current slot is
  // highlighted.
  const int bank = mini_acid_.current303BankIndex(voice_index_);
  const int currentPattern = mini_acid_.display303LocalPatternIndex(voice_index_);
  const int glyphW = textWidth(gfx, "0");
  const int mapW = glyphW * (1 + Bank<SynthPattern>::kPatterns);
  const int mapX = kNotesTabStripX - 4 - mapW;
  gfx.setTextColor(COLOR_LABEL);
  char bankLabel[2] = {static_cast<char>('A' + (bank < 0 ? 0 : bank)), 0};
  gfx.drawText(mapX, bounds.y, bankLabel);
  for (int slot = 0; slot < Bank<SynthPattern>::kPatterns; ++slot) {
    const bool melody = mini_acid_.isMelodySlot(voice_index_, bank, slot);
    char glyph[2] = {melody ? static_cast<char>('1' + slot) : '.', 0};
    gfx.setTextColor(slot == currentPattern ? voiceColor
                                            : (melody ? COLOR_WHITE : COLOR_LABEL));
    gfx.drawText(mapX + glyphW * (1 + slot), bounds.y, glyph);
  }
  gfx.setTextColor(COLOR_LABEL);
  // The project key the notes move along (Up/Down, A/Z) and chords build in
  // (H); without the "KEY " prefix when a long status leaves less room.
  const auto& keyParams = mini_acid_.sceneManager().currentScene().generatorParams;
  char keyLabel[16];
  ProjectKey::format(ProjectKey::pitchClass(keyParams.scaleRoot),
                     static_cast<ProjectKey::ScaleTypeValue>(keyParams.scale),
                     keyLabel, sizeof(keyLabel));
  const char* keyText = keyLabel;
  if (keyX + textWidth(gfx, keyText) + 4 > mapX) keyText = keyLabel + 4;
  if (keyX + textWidth(gfx, keyText) + 4 <= mapX) {
    gfx.drawText(keyX, bounds.y, keyText);
  }
  char grid[16];
  std::snprintf(grid, sizeof(grid), "SNAP %s",
                PhraseNotesCursor::gridLabel(phrase_cursor_.grid));
  gfx.drawText(bounds.x + 4, bounds.y + 9, grid);
  // Which bar the roll shows, at the right end of the beat-number line.
  const bool barSelected = melodyBarSelected();
  char where[20];
  std::snprintf(where, sizeof(where),
                barSelected ? "BAR %u/%u ALL" : "BAR %u/%u",
                static_cast<unsigned>(viewport.focusBar) + 1u,
                static_cast<unsigned>(viewport.totalBars));
  gfx.setTextColor(barSelected ? COLOR_WHITE : COLOR_LABEL);
  gfx.drawText(bounds.x + bounds.w - 4 - textWidth(gfx, where), bounds.y + 9, where);
  gfx.setTextColor(COLOR_LABEL);

  // A narrow left column names the rows (top, bottom and every C).
  constexpr int kPitchGutterW = 20;
  const int planeX = bounds.x + 4 + kPitchGutterW;
  const int planeW = std::max(32, bounds.w - 8 - kPitchGutterW);
  const int planeTop = bounds.y + 17;
  constexpr int kRowH = 5;
  constexpr int kVisibleNotes = 10;
  constexpr int kPlaneH = kRowH * kVisibleNotes;
  // Timeline strip: a 1 px WHITE separator row under the plane, then 2 px of
  // segments (half the 4 px note height).
  constexpr int kStripGap = 1;
  constexpr int kStripH = 2;
  // The cursor marker keeps its old place (below the former 11-row plane).
  constexpr int kCursorMarkerDy = kRowH * 11 + 1;

  const uint32_t barStart =
      static_cast<uint32_t>(viewport.focusBar) * PhraseRuntime::kTicksPerBar;
  const uint32_t barEnd = barStart + PhraseRuntime::kTicksPerBar;

  const auto tickToX = [&](uint32_t tick) -> int {
    return PhraseNotesView::x(tick * 80, barStart * 80, planeX, planeW);
  };

  const uint8_t anchorNote = selection.active
      ? phrase.events[selection.eventIndex].note
      : 60;
  const int halfWindow = kVisibleNotes / 2;
  if (phrase_pitch_lowest_ == 0) {
    phrase_pitch_lowest_ = static_cast<int>(anchorNote) - halfWindow;
  }
  // Follow the selected sound only when it changed; otherwise keep where
  // Alt+Up/Down scrolled to.
  const int followed = selection.active
      ? static_cast<int>(selection.eventIndex) * 128 + anchorNote
      : -1;
  if (followed != phrase_pitch_followed_) {
    phrase_pitch_followed_ = followed;
    if (static_cast<int>(anchorNote) < phrase_pitch_lowest_) {
      phrase_pitch_lowest_ = static_cast<int>(anchorNote);
    } else if (static_cast<int>(anchorNote) >=
               phrase_pitch_lowest_ + kVisibleNotes) {
      phrase_pitch_lowest_ =
          static_cast<int>(anchorNote) - (kVisibleNotes - 1);
    }
  }
  const int lowestNote = phrase_pitch_lowest_;

  const auto noteToY = [&](uint8_t note) -> int {
    const int row = (lowestNote + kVisibleNotes - 1) - static_cast<int>(note);
    return planeTop + row * kRowH;
  };
  const auto noteVisible = [&](uint8_t note) -> bool {
    const int value = static_cast<int>(note);
    return value >= lowestNote && value < lowestNote + kVisibleNotes;
  };

  const auto& key = mini_acid_.sceneManager().currentScene().generatorParams;
  drawMelodyGrid(gfx, lowestNote, (key.scaleRoot % 12 + 12) % 12, tickToX,
                 barStart, kBeatTicks, cursorTick);
  const int cursorX = tickToX(cursorTick);

  // Read once per frame; nothing is cached. -1 = nothing sounding to show.
  const int stripTop = planeTop + kPlaneH + kStripGap;
  const bool playing = mini_acid_.isPlaying();
  const uint16_t playTick = playing ? mini_acid_.currentPhrasePlayTick(voice_index_) : 0;
  const bool playInBar = playing && playTick >= barStart && playTick < barEnd;

  bool selectionTruncated = false;
  int aboveWindow = 0;
  int belowWindow = 0;

  for (uint16_t i = 0; i < phrase.count; ++i) {
    PhraseNotesProjection::NoteSpan span{};
    if (!PhraseNotesProjection::project(phrase, i, span)) continue;
    if (span.endTick <= barStart || span.startTick >= barEnd) continue;

    uint32_t audibleEnd = span.endTick;
    for (uint16_t j = 0; j < phrase.count; ++j) {
      const uint16_t otherStart = phrase.events[j].startTick;
      if (otherStart > span.startTick && otherStart < audibleEnd) {
        audibleEnd = otherStart;
      }
    }
    const bool selected = selection.active && selection.eventIndex == i;
    if (selected) selectionTruncated = audibleEnd < span.endTick;

    {
      // Strip segment: drawn for every note of the bar, in or out of the window.
      const bool stripAccent =
          (phrase.events[i].flags & PhraseRuntime::kEventAccent) != 0;
      const bool sounding = playInBar && MelodyPlayhead::isSounding(
          playTick, span.startTick, audibleEnd);
      const int sx0 = tickToX(span.startTick);
      const int sx1 = tickToX(audibleEnd);
      gfx.fillRect(sx0, stripTop, std::max(1, sx1 - sx0), kStripH,
                   sounding ? COLOR_WHITE
                            : (stripAccent ? COLOR_WARN : voiceColor));
    }

    const uint8_t note = PhraseNotesView::event(phrase, i).pitch;
    if (!noteVisible(note)) {
      if (static_cast<int>(note) >= lowestNote + kVisibleNotes) ++aboveWindow;
      else ++belowWindow;
      continue;
    }

    const int x0 = tickToX(span.startTick);
    const int audibleX = tickToX(audibleEnd);
    const int endX = tickToX(span.endTick);
    const int y = noteToY(note);
    const int h = kRowH;
    // Accented notes are amber as a whole: a 1 px stripe went unnoticed.
    const bool accented = (phrase.events[i].flags & PhraseRuntime::kEventAccent) != 0;
    const bool slide = (phrase.events[i].flags & PhraseRuntime::kEventSlide) != 0;
    const bool customSet =
        GroovePuterUndo::StepSettingMarks::melodyNoteHasCustomSettings(phrase.events[i]);
    const bool inBarSelection =
        barSelected && span.startTick >= barStart && span.startTick < barEnd;
    drawRollNote(gfx,x0,audibleX,endX,y,h,voiceColor,selected,span.startTick < barStart,
                 accented,slide,customSet,inBarSelection);
  }

  // How many sounds of this bar lie above / below the window (Alt+Up/Down).
  char more[8];
  if (aboveWindow > 0) {
    std::snprintf(more, sizeof(more), "^%d", aboveWindow);
    gfx.setTextColor(voiceColor);
    gfx.drawText(planeX + planeW - textWidth(gfx, more), planeTop - 1, more);
  }
  if (belowWindow > 0) {
    std::snprintf(more, sizeof(more), "v%d", belowWindow);
    gfx.setTextColor(voiceColor);
    gfx.drawText(planeX + planeW - textWidth(gfx, more), planeTop + kPlaneH - 6, more);
  }

  // Separator: the former gap row, so the strip reads as its own element.
  gfx.fillRect(planeX, planeTop + kPlaneH, planeW, 1, COLOR_LABEL);

  gfx.fillRect(cursorX - 1, planeTop + kCursorMarkerDy, 3, 3, COLOR_WHITE);

  if (playing) {
    if (playInBar) {
      // The same white strip, at the same place, as the Melody overview
      // (MelodyPlayhead::x). It was in the voice colour, which the solid
      // notes share, so it vanished over them.
      const int playX = MelodyPlayhead::x(playTick, planeX, planeW);
      gfx.fillRect(playX, planeTop, 1, kPlaneH, COLOR_WHITE);
      gfx.fillRect(playX, stripTop, 1, kStripH, COLOR_WHITE);
    }
  }

  const int statusY = bounds.y + 75;
  char status[56];
  if (barSelected) {
    std::snprintf(status, sizeof(status), "SELECTED BAR %u (%d NOTES)  ALT+E SET",
                  static_cast<unsigned>(viewport.focusBar) + 1u,
                  countEventsInFocusBar());
    gfx.setTextColor(COLOR_WHITE);
  } else if (selection.active) {
    char name[8];
    formatNoteName(phrase.events[selection.eventIndex].note, name, sizeof(name));
    char length[24];
    formatPhraseLength(
        static_cast<uint16_t>(
            phrase.events[selection.eventIndex].durationSubticks /
            PhraseRuntime::kSubticksPerTick),
        length, sizeof(length));
    const bool accented =
        (phrase.events[selection.eventIndex].flags & PhraseRuntime::kEventAccent) != 0;
    const bool slide =
        (phrase.events[selection.eventIndex].flags & PhraseRuntime::kEventSlide) != 0;
    std::snprintf(status, sizeof(status), "SELECTED %s   %s%s%s", name, length,
                  accented ? "  ACC" : "", slide ? "  SLD" : "");
    gfx.setTextColor(COLOR_WHITE);
  } else {
    std::snprintf(status, sizeof(status), "EMPTY HERE   ENTER ADDS A NOTE");
    gfx.setTextColor(COLOR_LABEL);
  }
  if (!note_settings_open_) gfx.drawText(bounds.x + 4, statusY, status);

  if (selectionTruncated) {
    const char* stopped = "STOPPED BY NEXT";
    // While the note settings strip is open the status line is hidden: the notice goes on
    // the strip's title line (the strip is 86..109), never on the rows below the title.
    const int stoppedY = note_settings_open_ ? TimingWindow::kLocalTitleY : statusY;
    gfx.setTextColor(voiceColor);
    gfx.drawText(bounds.x + bounds.w - 4 - textWidth(gfx, stopped), stoppedY, stopped);
  }

  gfx.setTextColor(COLOR_LABEL);
  if (isQueued) {
    if (!note_settings_open_) gfx.drawText(bounds.x + 4, bounds.y + 84,
                 "GO QUEUED: AT BOUNDARY  ESC: CANCEL");
    UI::drawStandardFooter(gfx,
                           "GO QUEUED: AT NEXT BAR",
                           "ESC TO CANCEL QUEUED GO");
  } else if (hasPending) {
    if (!note_settings_open_) gfx.drawText(bounds.x + 4, bounds.y + 84,
                 "ENTER: GO  ESC: CANCEL  ^Z: UNDO");
    UI::drawStandardFooter(gfx,
                           "NEXT READY: ENTER = GO AT BAR",
                           "ESC TO CANCEL CANDIDATE");
  } else {
    if (!note_settings_open_) gfx.drawText(bounds.x + 4, bounds.y + 84,
                 selection.active
                     ? "D VARY  ALT+L/R LEN  BS DEL  V LIST"
                     : "ENTER ADD  D VARY  V LIST  ^Z UNDO");
    if (mini_acid_.hasUnsavedWorkingMelody(voice_index_)) {
      UI::publishShellInfo(hearingAccepted ? "SAVED AUDIO  WORKING SHOWN"
                            : "ALT+ENT SAVE  ALT+BS DISCARD",
                          hearingAccepted ? "SPACE PLAY / STOP" : "ALT+I COMPARE");
    }
    else if (GroovePuterUi::ExternalDeviceStudio::offered()) {
      UI::publishShellInfo(GroovePuterUi::ExternalDeviceStudio::shortcutHint(),
                           "ALT+H HELP");
    }
    UI::drawStandardFooter(gfx,
                           "SPACE LISTEN/STOP  U/D HIGHER LOWER",
                           "L/R GRID  ALT+L/R SHORTER LONGER");
  }
}

void SynthSequencerPage::drawPhraseList(IGfx& gfx) {
  const auto& bounds = Layout::CONTENT;
  gfx.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, IGfxColor::Black());
  UI::publishShellFeelOverlay(false);

  const auto* melody = mini_acid_.readableWorkingMelody(voice_index_);
  if (!melody) {
    const bool isMelodyMaterial =
        mini_acid_.activeMaterial(voice_index_).kind ==
        GroovePuterMaterial::MaterialKind::Melody;
    gfx.setTextColor(COLOR_WHITE);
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
  const IGfxColor voiceColor = synthTabColor(voice_index_);

  gfx.setTextColor(voiceColor);
  gfx.drawText(bounds.x + 4, bounds.y, "NOTES");
  gfx.setTextColor(COLOR_LABEL);
  gfx.drawText(bounds.x + 4 + textWidth(gfx, "NOTES") + 10, bounds.y,
               mini_acid_.acceptedMelodyAuditionActive(voice_index_)
                   ? "SAVED AUDIO / WORKING SHOWN" : "V ROLL   ALT+R SRC");

  uint16_t order[PhraseRuntime::kMaxSynthEvents];
  PhraseNotesView::order(order, phrase.count, [&](uint16_t a, uint16_t b) {
    return PhraseSelectionState::precedes(phrase, a, b);
  });

  uint16_t selectedRow = 0;
  for (uint16_t row = 0; row < phrase.count; ++row) {
    if (order[row] == phrase_selection_.eventIndex) selectedRow = row;
  }

  drawMelodyRows(gfx, order, phrase_list_top_, selectedRow, phrase_selection_.eventIndex,
                 phrase.count, phrase.lengthTicks*80, COLOR_LABEL, true, melodyBarSelected(),
                 PhraseNotesCursor::focusBar(phrase_cursor_)*PhraseNotesView::bar,
                 [&](int i){ return PhraseNotesView::event(phrase,i); },
                 [&](int i){ return (phrase.events[i].flags & PhraseRuntime::kEventAccent)!=0; });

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
    std::snprintf(status, sizeof(status), "NOTE %u OF %u   %s   %s",
                  static_cast<unsigned>(selectedRow) + 1u,
                  static_cast<unsigned>(phrase.count), name, length);
    gfx.setTextColor(COLOR_WHITE);
  } else {
    std::snprintf(status, sizeof(status), "NO NOTES YET");
    gfx.setTextColor(COLOR_LABEL);
  }
  gfx.drawText(bounds.x + 4, bounds.y + 72, status);

  gfx.setTextColor(COLOR_LABEL);
  gfx.drawText(bounds.x + 4, bounds.y + 82, "U/D NOTE  L/R PITCH  ENT ADD  V ROLL");

  UI::drawStandardFooter(gfx,
                         "SPACE LISTEN/STOP  L/R HIGHER LOWER",
                         "U/D PICK NOTE  ALT+L/R SHORTER LONGER");
}

// On MELODY, Q..I pick a slot of the current bank and B the same slot in the
// other bank -- but only slots that hold an accepted Melody. Unsaved Working
// edits block the move instead of being dropped.
// One bar of melody copied with Ctrl+C (heap, ~1.3 KB while held; not in BSS).
namespace {
std::unique_ptr<PhraseRuntime::RuntimeSynthEventBuffer> g_melody_bar_clipboard;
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

  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
  const int bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  const int bars = PhraseInstrumentControls::lengthBars(phrase.lengthTicks);
  char msg[32];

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

  if (isWholeCopy) {
    if (phrase.count == 0) {
      UI::showToast("MELODY EMPTY", 900);
      return true;
    }
    if (!SharedMelodyBarClipboard::storeMelodyFromLocal(phrase)) {
      SharedMelodyBarClipboard::clear();  // a failed store never leaves the old kind behind
      g_melody_bar_clipboard.reset();
      UI::showToast("CANNOT COPY MELODY", 1000);
      return true;
    }
    g_melody_bar_clipboard.reset();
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
    g_melody_bar_clipboard = std::move(slice);
    if (!SharedMelodyBarClipboard::storeFromLocal(*g_melody_bar_clipboard)) {
      SharedMelodyBarClipboard::clear();
      g_melody_bar_clipboard.reset();
      UI::showToast("CANNOT COPY BAR", 1000);
      return true;
    }
    std::snprintf(msg, sizeof(msg), "COPIED BAR %d", bar + 1);
    UI::showToast(msg, 800);
    return true;
  }

  if (isPaste) {
    const bool fromSeqtrak =
        SharedMelodyBarClipboard::hasBar() &&
        (!g_melody_bar_clipboard ||
         SharedMelodyBarClipboard::origin() ==
             SharedMelodyBarClipboard::Origin::SeqtrakMelody);
    const PhraseRuntime::RuntimeSynthEventBuffer* clip =
        fromSeqtrak ? SharedMelodyBarClipboard::buffer()
                    : g_melody_bar_clipboard.get();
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

// D on MELODY: ANSWER, SEQUENCE, SYNCOPATE, CONTOUR, OCTAVE, then the ORIGINAL
// bar again. Each press derives the next variant from the bar's original (kept
// while the focus stays on the bar) and commits it in place as one undo step.
// Ctrl+Z needs no bookkeeping here: the stage is re-read from the live bar on
// every press.
bool SynthSequencerPage::varyMelodyBar() {
  using Buffer = PhraseRuntime::RuntimeSynthEventBuffer;
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
  const int bar = PhraseNotesCursor::focusBar(phrase_cursor_);
  char msg[32];
  if (!MelodyBarVary::barHasEvents(phrase, static_cast<uint8_t>(bar))) {
    std::snprintf(msg, sizeof(msg), "BAR %d EMPTY", bar + 1);
    UI::showToast(msg, 900);
    return true;
  }
  const auto& key = mini_acid_.sceneManager().currentScene().generatorParams;
  const uint8_t root = ProjectKey::pitchClass(key.scaleRoot);
  const auto scale = static_cast<ProjectKey::ScaleTypeValue>(key.scale);
  const uint32_t lo = static_cast<uint32_t>(bar) * PhraseRuntime::kTicksPerBar;
  const uint32_t hi = lo + PhraseRuntime::kTicksPerBar;
  const auto sameBar = [&](const Buffer& a, const Buffer& b) {
    uint16_t i = 0, j = 0;
    for (;;) {
      while (i < a.count && !(a.events[i].startTick >= lo && a.events[i].startTick < hi)) ++i;
      while (j < b.count && !(b.events[j].startTick >= lo && b.events[j].startTick < hi)) ++j;
      if (i >= a.count || j >= b.count) return i >= a.count && j >= b.count;
      if (std::memcmp(&a.events[i], &b.events[j], sizeof(a.events[i])) != 0) return false;
      ++i;
      ++j;
    }
  };

  std::unique_ptr<Buffer> variant(new (std::nothrow) Buffer());
  std::unique_ptr<Buffer> after(new (std::nothrow) Buffer());
  if (!variant || !after) {
    UI::showToast("NO MEMORY", 900);
    return true;
  }
  bool known = vary_original_ && vary_bar_ == bar;
  if (known) {
    // Which variant is on screen now (hint first, then 0..kVariants-1).
    int found = -1;
    for (int n = 0; n < MelodyBarVary::kVariants && found < 0; ++n) {
      const int k = (vary_stage_ + n) % MelodyBarVary::kVariants;
      *variant = MelodyBarVary::varyBar(*vary_original_, static_cast<uint8_t>(bar),
                                        static_cast<uint8_t>(k), root, scale);
      if (sameBar(phrase, *variant)) found = k;
    }
    if (found < 0) known = false;  // the bar was edited by hand: new original
    else vary_stage_ = static_cast<uint8_t>(found);
  }
  if (!known) {
    vary_original_.reset(new (std::nothrow) Buffer(phrase));
    if (!vary_original_) {
      UI::showToast("NO MEMORY", 900);
      return true;
    }
    vary_bar_ = bar;
    vary_stage_ = 0;
  }

  const uint8_t next = static_cast<uint8_t>((vary_stage_ + 1) % MelodyBarVary::kVariants);
  *variant = MelodyBarVary::varyBar(*vary_original_, static_cast<uint8_t>(bar), next, root, scale);
  // Live buffer with only this bar's events replaced (same slots, same order).
  *after = phrase;
  uint16_t j = 0;
  for (uint16_t i = 0; i < after->count; ++i) {
    if (!(after->events[i].startTick >= lo && after->events[i].startTick < hi)) continue;
    while (j < variant->count &&
           !(variant->events[j].startTick >= lo && variant->events[j].startTick < hi)) {
      ++j;
    }
    if (j >= variant->count) break;
    after->events[i] = variant->events[j++];
  }
  vary_stage_ = next;
  if (next == MelodyBarVary::Original) {
    std::snprintf(msg, sizeof(msg), "BAR %d VARY ORIGINAL", bar + 1);
  } else {
    std::snprintf(msg, sizeof(msg), "BAR %d VARY %d/%d %s", bar + 1, next,
                  static_cast<int>(MelodyBarVary::kVariants) - 1,
                  MelodyBarVary::name(next));
  }
  if (RuntimePhraseEdit::same(phrase, *after)) {
    UI::showToast(msg, 900);  // this variant equals the bar: nothing to undo
    return true;
  }
  if (!RuntimePhraseEdit::validate(*after) ||
      !commitRuntimePhraseEditWithUndo(mini_acid_, audio_guard_, voice_index_, phrase, *after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
    return true;
  }
  UI::showToast(msg, 1000);
  return true;
}

bool SynthSequencerPage::handleMelodySlotKey(UIEvent& ui_event) {
  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN || ui_event.alt ||
      ui_event.ctrl || ui_event.meta) {
    return false;
  }
  if (mini_acid_.songModeEnabled()) return false;

  const char lower = ui_event.key
      ? static_cast<char>(std::tolower(static_cast<unsigned char>(ui_event.key)))
      : 0;
  int bank = mini_acid_.current303BankIndex(voice_index_);
  int pattern = mini_acid_.display303LocalPatternIndex(voice_index_);
  if (lower == 'b' || ui_event.scancode == GROOVEPUTER_B) {
    bank = (bank + 1) % kBankCount;
  } else {
    const int target = qwertyToPatternIndex(lower);
    if (target < 0) return false;
    pattern = target;
  }
  return switchToMelodySlot(bank, pattern);
}

// Ctrl+Left/Right on MELODY: the cursor jumps to the previous/next bar.
bool SynthSequencerPage::jumpPhraseBar(int direction) {
  melody_bar_selected_ = false;
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
      return newMelodyInSlot(bank, pattern);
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
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  phrase_cursor_ = PhraseNotesCursor::clamp(
      phrase_cursor_, mini_acid_.currentPhraseBuffer(voice_index_).lengthTicks);

  char toast[20];
  std::snprintf(toast, sizeof(toast), "MELODY %c%d",
                static_cast<char>('A' + bank), pattern + 1);
  UI::showToast(activated ? toast : "MELODY LOAD FAILED", 900);
  return true;
}

// Adds one sound at the cursor (or the next free cell after a selected sound) and moves the cursor
// on. pitch < 0 continues the melody; an external keyboard passes the played pitch and velocity.
bool SynthSequencerPage::insertAtCursor(int pitch, uint8_t velocity) {
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
         mini_acid_.currentSequencedSource(voice_index_) ==
             MiniAcid::SequencedSource::Phrase;
}

const char* SynthSequencerPage::helpAnchor() const {
  return repeatsAltVertical() ? "--- MELODY" : nullptr;
}

bool SynthSequencerPage::handleExternalNote(uint8_t note, uint8_t velocity) {
  if (synth_tab_ != SynthTab::Notes ||
      mini_acid_.currentSequencedSource(voice_index_) != MiniAcid::SequencedSource::Phrase) {
    return false;
  }
  const auto guarded = [&](auto&& body) {
    if (audio_guard_) audio_guard_(body);
    else body();
  };
  if (velocity == 0) {
    if (external_audition_note_ != static_cast<int16_t>(note)) return false;
    guarded([&]() { mini_acid_.liveNoteOff(voice_index_, note); });
    external_audition_note_ = -1;
    hold_active_ = false;
    return true;
  }
  // A chord is keys held together: the previous key must still be down.
  const bool previousHeld = external_audition_note_ >= 0;
  if (external_audition_note_ >= 0) {
    const uint8_t previous = static_cast<uint8_t>(external_audition_note_);
    guarded([&]() { mini_acid_.liveNoteOff(voice_index_, previous); });
    external_audition_note_ = -1;
  }
  // Keys pressed together arrive as NoteOns a few ms apart: they become one
  // chord on the first key's cell instead of an arpeggio across cells. A key
  // played after the previous one was released is the next step, however fast.
  const uint32_t now = millis();
  if (!(previousHeld && last_recorded_note_ >= 0 &&
        PhraseChordFocus::sameChordOnset(last_recorded_ms_, now) &&
        joinRecordedChord(note, velocity))) {
    const uint16_t countBefore = mini_acid_.currentPhraseBuffer(voice_index_).count;
    insertAtCursor(note, velocity);
    const bool inserted =
        mini_acid_.currentPhraseBuffer(voice_index_).count > countBefore;
    rememberRecordedNote(note);
    // A chord joined above keeps the first key's hold; a new note starts one.
    // Only a note this key just added may grow: its Undo receipt is the one
    // a held note's growth relies on (see extendHeldNote).
    hold_active_ = inserted && last_recorded_note_ >= 0;
    hold_press_ms_ = now;
    hold_grown_cells_ = 0;
  }
  last_recorded_ms_ = now;
  guarded([&]() { mini_acid_.liveNoteOn(voice_index_, note, velocity); });
  external_audition_note_ = static_cast<int16_t>(note);
  return true;
}

void SynthSequencerPage::rememberRecordedNote(uint8_t note) {
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
      mini_acid_.currentSequencedSource(voice_index_) != MiniAcid::SequencedSource::Phrase) {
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
      mini_acid_.currentSequencedSource(voice_index_) != MiniAcid::SequencedSource::Phrase) {
    return false;
  }
  UIEvent backspace{};
  backspace.event_type = GROOVEPUTER_KEY_DOWN;
  backspace.key = '\b';
  return handlePhraseNotesEvent(backspace);
}

// Removes every sound of the melody (its length stays). One Undo step brings them all back.
// Alt+N: start a Melody from nothing in the current slot. Every slot holds
// steps (the default scene fills them), so Alt+R alone always starts from a
// copy of them. This is Alt+R plus a clear, each with its own Ctrl+Z; the
// slot's steps are only replaced once the Melody is saved (Alt+Enter).
// Unsaved Melody edits block it, like Q..I.
// Q..I / B on the Melody, to a slot holding steps only: a new empty Melody
// there, the way the owner did it by hand (STEPS, pick the slot, Alt+N).
// The slot's steps stay until Alt+Enter, as with Alt+N.
bool SynthSequencerPage::newMelodyInSlot(int bank, int pattern) {
  const bool wasMelody = mini_acid_.currentSequencedSource(voice_index_) ==
                         MiniAcid::SequencedSource::Phrase;
  if (wasMelody) {
    const auto result =
        PhraseSourceToggle::toggle(mini_acid_, audio_guard_, voice_index_);
    if (result == PhraseSourceToggle::Result::Rejected) {
      UI::showToast("MELODY FAILED", 1500);
      return true;
    }
  }
  bool moved = false;
  const auto apply = [&]() {
    moved = mini_acid_.tryManual303TargetSwitch(voice_index_, bank, pattern);
  };
  if (audio_guard_) audio_guard_(apply);
  else apply();
  if (!moved) {
    // Stay where the user was: back to this slot's Melody.
    if (wasMelody) PhraseSourceToggle::toggle(mini_acid_, audio_guard_, voice_index_);
    UI::showToast("SLOT BUSY  ALT+ENTER SAVE", 1400);
    return true;
  }
  return newEmptyMelody();
}

bool SynthSequencerPage::newEmptyMelody() {
  const bool onMelody = mini_acid_.currentSequencedSource(voice_index_) ==
                        MiniAcid::SequencedSource::Phrase;
  if (onMelody && mini_acid_.hasUnsavedWorkingMelody(voice_index_)) {
    UI::showToast("ALT+ENTER SAVE OR ALT+BKSP FIRST", 1400);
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
        mini_acid_.currentSequencedSource(voice_index_) !=
            MiniAcid::SequencedSource::Phrase) {
      UI::showToast("MELODY FAILED", 1500);
      return true;
    }
  }
  if (mini_acid_.currentPhraseBuffer(voice_index_).count > 0) {
    PhraseNotesClearEdit::Prepared prepared{};
    if (PhraseNotesClearEdit::prepare(mini_acid_.currentPhraseBuffer(voice_index_),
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
      phrase_cursor_, mini_acid_.currentPhraseBuffer(voice_index_).lengthTicks);
  char toast[40];
  std::snprintf(toast, sizeof(toast), "NEW MELODY %c%d  ALT+ENTER SAVE",
                static_cast<char>('A' + mini_acid_.current303BankIndex(voice_index_)),
                mini_acid_.display303LocalPatternIndex(voice_index_) + 1);
  UI::showToast(toast, 1600);
  return true;
}

int SynthSequencerPage::chordFocusInCell() const {
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& now = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
      mini_acid_.currentSequencedSource(voice_index_) != MiniAcid::SequencedSource::Phrase) {
    return false;
  }
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  PhraseNotesClearEdit::Prepared prepared{};
  const auto result =
      PhraseNotesClearEdit::prepare(mini_acid_.currentPhraseBuffer(voice_index_), prepared);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
          bool committed = false;
          const auto apply = [&]() {
            committed = mini_acid_.setPhraseLength(voice_index_, bars);
          };
          if (audio_guard_) audio_guard_(apply);
          else apply();
          return committed;
        });
    const auto& after = mini_acid_.currentPhraseBuffer(voice_index_);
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

  if (ui_event.alt) {
    if (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN) {
      phrase_pitch_lowest_ += nav == GROOVEPUTER_UP ? 1 : -1;
      if (phrase_pitch_lowest_ < 1) phrase_pitch_lowest_ = 1;
      if (phrase_pitch_lowest_ > 116) phrase_pitch_lowest_ = 116;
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

    const auto& after = mini_acid_.currentPhraseBuffer(voice_index_);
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

  if (phrase_view_ != PhraseView::List && (nav == GROOVEPUTER_LEFT || nav == GROOVEPUTER_RIGHT)) {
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

  if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (ui_event.key == 'v' || ui_event.key == 'V')) {
    phrase_view_ = phrase_view_ == PhraseView::Roll ? PhraseView::List
                                                    : PhraseView::Roll;
    UI::showToast(phrase_view_ == PhraseView::List ? "VIEW: LIST"
                                                   : "VIEW: PIANO ROLL",
                  1000);
    return true;
  }

  if (phrase_view_ == PhraseView::List && !ui_event.alt &&
      (nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN)) {
    melody_bar_selected_ = false;
    phrase_selection_ = PhraseSelectionState::step(
        phrase, phrase_selection_, nav == GROOVEPUTER_DOWN ? 1 : -1);
    // Link the roll cursor to the selected note's start cell, so Enter adds
    // after it and switching to the roll (V) lands on it.
    chord_focus_event_ = -1;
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
    const auto& joined = mini_acid_.currentPhraseBuffer(voice_index_);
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
  if (!ui_event.alt && !ui_event.ctrl && !ui_event.meta &&
      (lower == 'c' || ui_event.scancode == GROOVEPUTER_C)) {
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
  const int focus = chordFocusInCell();
  if (focus >= 0) return focus;
  const PhraseNotesCursor::State cursor =
      PhraseNotesCursor::clamp(phrase_cursor_, phrase.lengthTicks);
  const PhraseNotesSelection::Selection selection = PhraseNotesSelection::derive(
      phrase, PhraseNotesCursor::tick(cursor));
  if (selection.active) return static_cast<int>(selection.eventIndex);
  // A note moved off the 1/16 line starts inside the cell, not at its tick.
  const PhraseNotesSelection::Selection inCell = PhraseNotesSelection::deriveInCell(
      phrase, PhraseNotesCursor::tick(cursor),
      PhraseNotesCursor::quantumTicks(cursor.grid));
  return inCell.active ? static_cast<int>(inCell.eventIndex) : -1;
}

int SynthSequencerPage::countEventsInFocusBar() const {
  const auto* melody = mini_acid_.readableWorkingMelody(voice_index_);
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
  const auto* melody = mini_acid_.readableWorkingMelody(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
      phrase_cursor_, 1, mini_acid_.currentPhraseBuffer(voice_index_).lengthTicks);
  char toast[24];
  std::snprintf(toast, sizeof(toast), "STEP %s",
                PhraseNotesCursor::gridLabel(phrase_cursor_.grid));
  UI::showToast(toast, 900);
  return true;
}

void SynthSequencerPage::draw(IGfx& gfx) {
  if (GroovePuterUi::ExternalDeviceStudio::anyOpen()) {
    GroovePuterUi::ExternalDeviceStudio::draw(gfx);
    return;
  }
  const auto displayState = mini_acid_.songVoiceDisplayState(voice_index_);
  // Awaiting Song material is silent even while the previous Melody remains
  // retained. Let the Pattern child render its WAIT/FAIL view, never that buffer.
  const bool awaiting = displayState == MiniAcid::SongVoiceDisplayState::Awaiting ||
                        displayState == MiniAcid::SongVoiceDisplayState::LoadFailed;
  if (synth_tab_ == SynthTab::Notes && !awaiting &&
      mini_acid_.currentSequencedSource(voice_index_) ==
          MiniAcid::SequencedSource::Phrase) {
    drawPhraseNotes(gfx);
    drawTabIndicator(gfx);
    return;
  }
  MultiPage::draw(gfx);
  if (synth_tab_ == SynthTab::Midi && midi_page_ && !midi_page_->popupOpen() &&
      GroovePuterUi::ExternalDeviceStudio::offered()) {
    UI::publishShellInfo(GroovePuterUi::ExternalDeviceStudio::shortcutHint(),
                         "ALT+H HELP");
  }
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

SynthSequencerPage::GrabSlotResult SynthSequencerPage::grabIntoFreeSlot(
    MiniAcid& mini_acid, const AudioGuard& audio_guard, int voice,
    const PhraseRuntime::RuntimeSynthEventBuffer& melody,
    int& bankOut, int& patternOut) {
  if (voice < 0 || voice > 1 || !RuntimePhraseEdit::validate(melody)) {
    return GrabSlotResult::MelodyFailed;
  }
  if (voiceHasUnsavedEdits(mini_acid, voice)) return GrabSlotResult::Unsaved;

  const Scene& scene = mini_acid.sceneManager().currentScene();
  const int page = mini_acid.currentPageIndex();
  int slot = -1;
  for (int candidate = 0; candidate < kPatternsPerPage; ++candidate) {
    if (SlotReuse::slotIsFree(scene, page, candidate) &&
        SlotReuse::holders(mini_acid, scene, candidate) == 0) {
      slot = candidate;
      break;
    }
  }
  if (slot < 0) return GrabSlotResult::NoFreeSlot;
  const int bank = slot / Bank<SynthPattern>::kPatterns;
  const int pattern = slot % Bank<SynthPattern>::kPatterns;

  // STEPS first, as newMelodyInSlot does: a slot move happens on the steps.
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
  if (voice < 0 || voice > 1) return false;
  if (mini_acid.currentSequencedSource(voice) != MiniAcid::SequencedSource::Phrase) {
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
  static uint32_t presses[2] = {0, 0};
  // G uses the melody's own length (set with L) once the melody has content or
  // was resized; an untouched empty melody keeps the GENRE length.
  const auto& current = mini_acid.currentPhraseBuffer(voice);
  const bool sized = current.count > 0 ||
                     PhraseInstrumentControls::lengthBars(current.lengthTicks) > 1;
  const uint8_t bars = sized ? PhraseInstrumentControls::lengthBars(current.lengthTicks)
                             : GroovePuterState::requestedPhraseBars();
  const auto status = GeneratedMelody::generate(mini_acid, voice, bars,
                                                ++presses[voice], *after);
  if (status != GeneratedMelody::Status::Ready) {
    UI::showToast(GeneratedMelody::statusText(status), 1400);
    return true;
  }
  if (!commitRuntimePhraseEditWithUndo(mini_acid, audio_guard, voice,
                                       mini_acid.currentPhraseBuffer(voice),
                                       *after)) {
    UI::showToast("CHANGED MEANWHILE, TRY AGAIN", 1000);
    return true;
  }
  char toast[40];
  std::snprintf(toast, sizeof(toast), "MELODY %c %uB  G AGAIN  CTRL+Z",
                static_cast<char>('A' + voice), static_cast<unsigned>(bars));
  UI::showToast(toast, 1600);
  return true;
}

// G (and Alt+G) on the Melody.
bool SynthSequencerPage::generateMelodyPhrase() {
  melody_bar_selected_ = false;
  const bool handled = generateMelodyFor(mini_acid_, audio_guard_, voice_index_);
  chord_focus_event_ = -1;
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  phrase_cursor_ = PhraseNotesCursor::clamp(
      phrase_cursor_, mini_acid_.currentPhraseBuffer(voice_index_).lengthTicks);
  return handled;
}

// Alt+A, as on STEPS: accent on the note being edited (or all notes in the
// focused bar when Ctrl+A bar selection is active).
bool SynthSequencerPage::toggleAccent() {
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  const auto& phrase = mini_acid_.currentPhraseBuffer(voice_index_);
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
  if (nav == GROOVEPUTER_UP) {
    note_settings_field_ = static_cast<uint8_t>(
        (note_settings_field_ + kNoteSettingsFields - 1) % kNoteSettingsFields);
  } else if (nav == GROOVEPUTER_DOWN) {
    note_settings_field_ = static_cast<uint8_t>(
        (note_settings_field_ + 1) % kNoteSettingsFields);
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

void SynthSequencerPage::drawNoteSettings(IGfx& gfx) const {
  if (!note_settings_open_) return;
  const auto* melody = mini_acid_.readableWorkingMelody(voice_index_);
  if (!melody) return;
  const auto& phrase = *melody;
  const bool barSel = melodyBarSelected();
  const int first = barSel ? firstEventInFocusBar() : editTargetNote();
  if (first < 0 || first >= static_cast<int>(phrase.count)) return;

  const UI::ThemePalette p = UI::themePalette();
  // A strip in the space under the plane (the two hidden info lines): it never covers
  // the note plane or the timeline strip, and it does not follow the note.
  const int x0 = TimingWindow::kLocalX;
  const int top = TimingWindow::kLocalTitleY;
  const bool listView = phrase_view_ == PhraseView::List;
  if (listView) {
    gfx.fillRect(x0, top, TimingWindow::kLocalW,
                 TimingWindow::kLocalRowY0 + TimingWindow::kLocalRows * TimingWindow::kLocalRowH - top,
                 p.panel);
  }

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
    const int col = i % TimingWindow::kLocalCols;
    const int row = i / TimingWindow::kLocalCols;
    const int cx = x0 + col * TimingWindow::kLocalCellW;
    const int ry = TimingWindow::kLocalRowY0 + row * TimingWindow::kLocalRowH;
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
  melody_bar_selected_ = false;
  note_settings_open_ = false;
  if (synth_tab_ != SynthTab::Notes) setSynthTab(SynthTab::Notes);
  const auto result = PhraseSourceToggle::switchSource(mini_acid_, audio_guard_, voice_index_);
  if (result == PhraseSourceToggle::Result::MadePhrase) {
    UI::showToast("MELODY <- STEPS", 1500);
  } else if (result == PhraseSourceToggle::Result::Rejected) {
    UI::showToast("MELODY FAILED", 1500);
  } else {
    UI::showToast(mini_acid_.currentSequencedSource(voice_index_) ==
                          MiniAcid::SequencedSource::Phrase
                      ? "SOURCE: MELODY"
                      : "SOURCE: STEPS",
                  1000);
  }
  return true;
}

bool SynthSequencerPage::handleEvent(UIEvent& ui_event) {
  if (GroovePuterUi::ExternalDeviceStudio::hubOpen()) {
    return GroovePuterUi::ExternalDeviceStudio::handleHub(
        ui_event, mini_acid_, audio_guard_, voice_index_);
  }
  if (GroovePuterUi::ExternalDeviceStudio::drumsOpen()) {
    return GroovePuterUi::ExternalDeviceStudio::handleDrums(
        ui_event, mini_acid_, audio_guard_, voice_index_);
  }
  if (GroovePuterUi::ExternalDeviceStudio::trySwitchMelodyToDrums(
          ui_event, mini_acid_, audio_guard_, voice_index_)) {
    return true;
  }
  if (GroovePuterUi::ExternalDeviceStudio::melodyOpen()) {
    return GroovePuterUi::ExternalDeviceStudio::handleMelody(ui_event);
  }
  // The controller list on the MIDI tab is modal: it takes every key until closed.
  if (synth_tab_ == SynthTab::Midi && midi_page_ && midi_page_->popupOpen()) {
    return midi_page_->handleEvent(ui_event);
  }
  if (GroovePuterUi::ExternalDeviceStudio::supportedInBuild() &&
      !note_settings_open_ && !(pattern_page_ && pattern_page_->stepSettingsOpen()) &&
      UIInput::seqtrakShortcut(ui_event)) {
    GroovePuterUi::ExternalDeviceStudio::enterMelody(
        mini_acid_, audio_guard_, voice_index_);
    return true;
  }
  const bool localMelody = synth_tab_ == SynthTab::Notes &&
      mini_acid_.currentSequencedSource(voice_index_) == MiniAcid::SequencedSource::Phrase;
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
    hold_active_ = false;
    const auto compare = [&]() {
      if (mini_acid_.acceptedMelodyAuditionActive(voice_index_)) {
        mini_acid_.endAcceptedMelodyAudition(voice_index_);
        UI::showToast("WORKING  SPACE LISTEN", 1200);
        return;
      }
      using Result = MiniAcid::MelodyCompareResult;
      const Result result = mini_acid_.armAcceptedMelodyAudition(voice_index_);
      UI::showToast(result == Result::Ready ? "ACCEPTED  SPACE LISTEN"
                    : result == Result::NoMemory ? "COMPARE: LOW MEMORY"
                    : result == Result::LoadFailed ? "ACCEPTED LOAD FAILED"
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
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE) {
    // STEP SETTINGS is modal: Opt is ignored while it is open.
    if (note_settings_open_) return true;
    if (pattern_page_ && pattern_page_->stepSettingsOpen()) return true;
    return toggleSource();
  }
  if (synth_tab_ == SynthTab::Notes &&
      mini_acid_.currentSequencedSource(voice_index_) ==
          MiniAcid::SequencedSource::Phrase &&
      note_settings_open_ && ui_event.event_type == GROOVEPUTER_KEY_DOWN) {
    return handleNoteSettingsKey(ui_event);
  }
  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT &&
      ui_event.app_event_type == GROOVEPUTER_APP_EVENT_CYCLE_GRID) {
    if (synth_tab_ != SynthTab::Notes ||
        mini_acid_.currentSequencedSource(voice_index_) !=
            MiniAcid::SequencedSource::Phrase) {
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
  // Resolve modified commands before their unmodified base key. This keeps
  // Alt/Ctrl/Meta+Enter from falling through to GO while NEXT is available.
  if (GroovePuterMaterialAcceptUx::isAcceptEvent(ui_event)) {
    return GroovePuterMaterialAcceptUx::handleAccept(mini_acid_, voice_index_);
  }
  if (GroovePuterMaterialDevelopmentUx::isDiscardEvent(ui_event)) {
    return GroovePuterMaterialDevelopmentUx::handleDiscard(mini_acid_, voice_index_);
  }
  // On the MIDI tab Enter and Esc belong to the MIDI page (SWEEP and its
  // cancel), so the material GO and Cancel do not take them there.
  const bool midiTab = synth_tab_ == SynthTab::Midi;
  if (!midiTab && GroovePuterMaterialDevelopmentUx::isCancelEvent(ui_event, mini_acid_, voice_index_)) {
    return GroovePuterMaterialDevelopmentUx::handleCancel(mini_acid_, voice_index_);
  }
  if (!midiTab && GroovePuterMaterialDevelopmentUx::isGoEvent(ui_event, mini_acid_, voice_index_)) {
    return GroovePuterMaterialDevelopmentUx::handleGo(mini_acid_, voice_index_);
  }
  // Plain D is DEVELOP only on NOTES; KNOBS and MORE own D (Env Amount +).
  // On NOTES it is a pitch while NOTE ENTRY is on for the STEPS
  // (PatternEditPage keeps the same rule); outside NOTE ENTRY it is Develop.
  const bool noteEntryOnSteps =
      synth_tab_ == SynthTab::Notes && pattern_page_ &&
      pattern_page_->noteEntryActive() &&
      mini_acid_.currentSequencedSource(voice_index_) !=
          MiniAcid::SequencedSource::Phrase;
  const bool developOwnsPlainD =
      synth_tab_ == SynthTab::Notes && !noteEntryOnSteps;
  // On MELODY plain D varies the focused bar in place (the octave move of the
  // whole melody stays on STEPS only).
  if (developOwnsPlainD &&
      mini_acid_.currentSequencedSource(voice_index_) ==
          MiniAcid::SequencedSource::Phrase &&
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
      mini_acid_.currentSequencedSource(voice_index_) ==
          MiniAcid::SequencedSource::Phrase;

  if (phraseNotes && GroovePuterUndoUx::isUndoEvent(ui_event)) {
    auto& owner = GroovePuterUndo::undoOwner();
    if (owner.hasUndo() &&
        owner.kind() == GroovePuterUndo::UndoKind::RuntimePhrase) {
      const bool redo = owner.nextIsRedo();
      const auto result =
          owner.toggleRuntimePrepared<GroovePuterUndo::RuntimePhraseUndoPayload>(
              GroovePuterUndo::UndoKind::RuntimePhrase,
              [&](const GroovePuterUndo::RuntimePhraseUndoPayload& retained) {
                return GroovePuterUndo::validRuntimePhraseUndoPayload(retained) &&
                       retained.voiceIndex == static_cast<uint8_t>(voice_index_);
              },
              [&](GroovePuterUndo::RuntimePhraseUndoPayload& retained) {
                const auto exchange = [&]() {
                  auto& live = mini_acid_.currentPhraseBuffer(voice_index_);
                  GroovePuterUndo::exchangeFixedValue(live, retained.before);
                  const auto currentSource = mini_acid_.currentSequencedSource(voice_index_);
                  mini_acid_.setSequencedSource(
                      voice_index_,
                      static_cast<MiniAcid::SequencedSource>(retained.source));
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

  if (phraseNotes && handleMelodyBarKey(ui_event)) return true;
  if (phraseNotes && handleMelodySlotKey(ui_event)) return true;
  if (phraseNotes && handlePhraseNotesEvent(ui_event)) return true;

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

  // Backspace steps back one synth tab, as PERFORM does. NOTES keeps Backspace for
  // deleting notes, so the step back starts from KNOBS, MORE or MIDI.
  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN && synth_tab_ != SynthTab::Notes &&
      !ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
      (ui_event.key == '\b' || ui_event.key == 0x7F)) {
    const uint32_t now = millis();
    if (last_tab_switch_ms_ != 0 && (now - last_tab_switch_ms_) < 250u) return true;
    last_tab_switch_ms_ = now;
    // Paging covers NOTES, KNOBS and MORE only; the MIDI tab is reached by Alt+Tab.
    const SynthTab previous = (synth_tab_ == SynthTab::More || synth_tab_ == SynthTab::Midi)
        ? SynthTab::Knobs
        : SynthTab::Notes;
    setSynthTab(previous);
    char toast[40];
    std::snprintf(toast, sizeof(toast), "SYNTH %c: %s",
                  voice_index_ == 0 ? 'A' : 'B', activeTabName());
    UI::showToast(toast, 700);
    return true;
  }

  // Alt+Tab flips between the internal KNOBS and the external MIDI tab. Ctrl+Tab is
  // swallowed here too: left alone it would step the page underneath and leave the
  // synth tab out of step with the page.
  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN && UIInput::isTab(ui_event) &&
      (ui_event.alt || ui_event.ctrl) && !ui_event.meta) {
    if (ui_event.ctrl) return true;
    const uint32_t now = millis();
    if (last_tab_switch_ms_ != 0 && (now - last_tab_switch_ms_) < 250u) return true;
    last_tab_switch_ms_ = now;
    setSynthTab(synth_tab_ == SynthTab::Midi ? SynthTab::Knobs : SynthTab::Midi);
    char toast[40];
    std::snprintf(toast, sizeof(toast), "SYNTH %c: %s",
                  voice_index_ == 0 ? 'A' : 'B',
                  synth_tab_ == SynthTab::Midi ? "MIDI" : "KNOBS");
    UI::showToast(toast, 700);
    return true;
  }
  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN && UIInput::isTab(ui_event)) {
    if (ui_event.ctrl || ui_event.alt || ui_event.meta) return false;

    const uint32_t now = millis();
    if (last_tab_switch_ms_ != 0 && (now - last_tab_switch_ms_) < 250u) {
      return true;
    }
    last_tab_switch_ms_ = now;

    // Paging covers NOTES, KNOBS and MORE only; the MIDI tab is reached by Alt+Tab.
    const SynthTab next = synth_tab_ == SynthTab::Notes ? SynthTab::Knobs
                        : synth_tab_ == SynthTab::Knobs ? SynthTab::More
                                                        : SynthTab::Notes;
    setSynthTab(next);

    char toast[40];
    std::snprintf(toast, sizeof(toast), "SYNTH %c: %s",
                  voice_index_ == 0 ? 'A' : 'B', activeTabName());
    UI::showToast(toast, 700);
    return true;
  }

  if (phraseNotes) return false;
  return MultiPage::handleEvent(ui_event);
}

const std::string& SynthSequencerPage::getTitle() const {
  if (synth_tab_ == SynthTab::Notes &&
      mini_acid_.currentSequencedSource(voice_index_) == MiniAcid::SequencedSource::Phrase) {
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
      mini_acid_.currentSequencedSource(voice_index_) !=
          MiniAcid::SequencedSource::Phrase) {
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

  const auto& live = mini_acid_.currentPhraseBuffer(voice_index_);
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
    (void)RuntimePhraseEdit::commit(mini_acid_.currentPhraseBuffer(voice_index_),
                                    *after);
  };
  if (audio_guard_) audio_guard_(apply);
  else apply();
  hold_grown_cells_ = static_cast<uint16_t>(hold_grown_cells_ + grown);
  phrase_cursor_.cell = static_cast<uint8_t>((endTick - 1u) / cell);
  phrase_cursor_ = PhraseNotesCursor::clamp(phrase_cursor_, after->lengthTicks);
}

void SynthSequencerPage::onExit() {
  const auto end = [&]() { mini_acid_.endAcceptedMelodyAudition(voice_index_); };
  if (audio_guard_) audio_guard_(end);
  else end();
  GroovePuterUi::ExternalDeviceStudio::closeEditors();
  MultiPage::onExit();
  // The pair is sticky per synth: leaving the page does not stop it.
  if (pattern_page_) pattern_page_->resetInputModes();
}

void SynthSequencerPage::onEnter(int context) {
  MultiPage::onEnter(context);
  // The pair view follows the engine: on when this synth's pair plays.
  if (pattern_page_) pattern_page_->syncPairViewFromEngine();
}

void SynthSequencerPage::tick() {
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
  return 2;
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
    default:
      break;
  }
}
