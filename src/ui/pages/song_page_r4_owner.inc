#include "song_input_policy.h"

namespace {
char normalizedSongR4Key(const UIEvent& event) {
  char key = event.key;
  if (event.ctrl) {
    const unsigned char value = static_cast<unsigned char>(key);
    if (value >= 1 && value <= 26) key = static_cast<char>('a' + value - 1);
  }
  return key ? static_cast<char>(std::tolower(static_cast<unsigned char>(key))) : 0;
}

bool songR4GenerationGesture(const UIEvent& event) {
  return event.event_type == GROOVEPUTER_KEY_DOWN &&
         (normalizedSongR4Key(event) == 'g' || event.scancode == GROOVEPUTER_G);
}

bool songR4QueuedReverseGesture(const UIEvent& event) {
  return event.event_type == GROOVEPUTER_KEY_DOWN && event.ctrl &&
         (normalizedSongR4Key(event) == 'r' || event.scancode == GROOVEPUTER_R);
}
}  // namespace

bool SongPage::undoPreparedSongState() {
  using GroovePuterUndo::SongUndoPayload;
  using GroovePuterUndo::UndoKind;
  using GroovePuterUndo::UndoResult;
  auto& owner = GroovePuterUndo::undoOwner();
  if (owner.hasUndo() && owner.kind() == UndoKind::Generation && materialTakeUndoOwned()) {
    // GRAPH lookup and retirement are outside the publication guard.
    const UndoResult result = TakeUi::prepareTakeEdit(mini_acid_, [&] {
      return undoLastMaterialTake(mini_acid_, audio_guard_);
    });
    if (result == UndoResult::Restored) {
      showToast("UNDO: TAKE", 900);
      return true;
    }
    showToast("UNDO: TAKE EXPIRED", 900);
    return true;
  }
  if (!owner.hasUndo() || owner.kind() != UndoKind::Song) return false;

  SongUndoPayload retained{};
  if (!owner.read(UndoKind::Song, retained)) return false;
  if (!GroovePuterUndo::songUndoTargetAvailable(
          mini_acid_.sceneManager(), retained)) {
    return false;  // global direction-aware NOT HERE fallback retains receipt
  }

  const bool redo = owner.nextIsRedo();
  std::unique_ptr<SongRowCopy> material;
  const bool inserted = retained.before.length != mini_acid_.songLength();
  if (retained.copy.active()) {
    if (retained.songSlot != mini_acid_.activeSongSlot()) return false;
    if (retained.copy.tracks) {
      if (mini_acid_.isPlaying()) { showToast("STOP FIRST", 900); return true; }
      material.reset(new (std::nothrow) SongRowCopy{});
      if (!material || !material->prepareToggle(mini_acid_, retained, redo)) {
        showToast("SLOTS BUSY", 900);
        return true;
      }
    }
  }
  const uint32_t receiptRevision = owner.committedRevision();
  const bool pending =
      GroovePuterRhythm::LiveSongArrangementDetail::
          hasPendingSongActivationForRevision(mini_acid_, receiptRevision);
  const bool affectsAudible =
      GroovePuterRhythm::LiveSongArrangementDetail::
          songUndoWouldAffectAudibleTruth(mini_acid_, retained);

  if (mini_acid_.isPlaying() && affectsAudible && (redo || !pending)) {
    showToast(redo ? "REDO: STOP OR WAIT" : "UNDO: STOP OR WAIT", 1100);
    return true;
  }

  const UndoResult result = owner.togglePrepared<SongUndoPayload>(
      UndoKind::Song,
      [&](const SongUndoPayload& receipt) {
        return GroovePuterUndo::songUndoTargetAvailable(
            mini_acid_.sceneManager(), receipt);
      },
      [&](SongUndoPayload& receipt) {
        if (!redo && pending) {
          GroovePuterRhythm::LiveSongArrangementDetail::
              cancelPendingSongActivationForRevision(
                  mini_acid_, receiptRevision);
        }
        const auto exchange = [&]() {
          if (material) material->publish(mini_acid_, !redo);
          const int start = mini_acid_.loopStartRow(), end = mini_acid_.loopEndRow();
          const int before = mini_acid_.songLength(), row = receipt.copy.row;
          GroovePuterUndo::exchangeSongUndo(
              mini_acid_.sceneManager(), receipt);
          // Shift the loop as it is now: it may have been set after the copy.
          if (receipt.copy.active() && mini_acid_.loopModeEnabled() &&
              receipt.songSlot == mini_acid_.songPlaybackSlot()) {
            const int after = mini_acid_.songLength();
            if (after < before) {
              const int last = std::max(0, end - (row <= end));
              mini_acid_.setLoopRange(std::min(last, start - (row < start)), last);
            } else if (after > before && row - 1 <= end && end < before) {
              mini_acid_.setLoopRange(start + (row - 1 < start), end + 1);
            }
          }
        };
        if (audio_guard_) audio_guard_(exchange);
        else exchange();
      });
  if (result == UndoResult::Restored) {
    if (retained.copy.active()) {
      moveCursorToRow(retained.copy.row - (inserted && !redo));
    }
    showToast(redo ? "REDO: SONG" : "UNDO: SONG", 900);
    return true;
  }
  if (result == UndoResult::ContextUnavailable ||
      result == UndoResult::TargetUnavailable) {
    return false;
  }
  return result == UndoResult::Expired;
}

bool SongPage::handleEvent(UIEvent& ui_event) {
  using namespace GroovePuterUndo;

  if (TakeUi::grid.placing) return handlePlacement(ui_event);
  if (preview_.active) {
    if (ui_event.event_type == GROOVEPUTER_KEY_DOWN && !ui_event.repeat &&
        (ui_event.key == ' ' || ui_event.key == '`' || ui_event.key == 27 ||
         ui_event.key == 'k' || ui_event.key == 'K' || ui_event.scancode == GROOVEPUTER_ESCAPE))
      endTransition();
    return true;
  }

  if (ui_event.event_type == GROOVEPUTER_KEY_DOWN && !ui_event.alt &&
      !ui_event.ctrl && !ui_event.meta &&
      (ui_event.key == 'f' || ui_event.key == 'F')) {
    // The selection stays: it is the FORM source block.
    form_view_ = !form_view_;
    if (form_view_) {
      // H6: opening FORM loads the form of the genre when the genre changed since
      // the last visit (or no form is loaded yet). Edits made in the same genre stay.
      const int mode = static_cast<int>(mini_acid_.genreManager().generativeMode());
      if (form_genre_ != mode) {
        form_curve_ = EnergyCurve::genreCurve(static_cast<uint8_t>(mode));
        form_section_ = 0;
        form_genre_ = mode;
        form_is_genre_ = true;
        form_is_custom_ = false;
        char name[48];
        const char* label = GenreManager::generativeModeName(static_cast<GenerativeMode>(mode));
        std::snprintf(name, sizeof(name), "FORM: %s", label ? label : "");
        for (char* c = name; *c; ++c) *c = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
        UI::showToast(name, 900);
        return true;
      }
    }
    UI::showToast(form_view_ ? "SONG: FORM" : "SONG: GRID", 600);
    return true;
  }
  if (form_view_ && ui_event.event_type == GROOVEPUTER_KEY_DOWN) {
    return handleFormEvent(ui_event);
  }

  if (ui_event.event_type == GROOVEPUTER_APPLICATION_EVENT) {
    if (ui_event.app_event_type == GROOVEPUTER_APP_EVENT_UNDO) {
      return undoPreparedSongState();
    }

    // Opt on a Synth A/B cell: flip that cell's persistent source override
    // (MELODY <-> STEPS) through the Song undo receipt. It never touches the
    // live voice source; the synth page owns the temporary switch.
    if (ui_event.app_event_type == GROOVEPUTER_APP_EVENT_TOGGLE_SOURCE) {
      bool valid = false;
      const SongTrack track = trackForColumn(cursorTrack(), valid);
      if (!valid || (track != SongTrack::SynthA && track != SongTrack::SynthB)) {
        showToast("OPT: ON SYNTH A/B COLUMN", 900);
        return true;
      }
      const int voice = track == SongTrack::SynthA ? 0 : 1;
      const char label = voice == 0 ? 'A' : 'B';
      const int row = cursorRow();
      const SceneManager& manager = mini_acid_.sceneManager();
      const Song& source = manager.currentScene().songs[manager.activeSongSlot()];
      const int pattern = SongEdit::patternAt(source, row, track);
      char toast[40];
      if (pattern < 0) {
        std::snprintf(toast, sizeof(toast), "%c: EMPTY CELL", label);
        showToast(toast, 900);
        return true;
      }
      const auto kind =
          mini_acid_.songCellMaterialKind(voice, static_cast<int16_t>(pattern));
      if (kind == MiniAcid::SongCellMaterialKind::Unknown ||
          kind == MiniAcid::SongCellMaterialKind::Missing) {
        std::snprintf(toast, sizeof(toast),
                      kind == MiniAcid::SongCellMaterialKind::Missing
                          ? "%c: PAGE %d IS EMPTY" : "%c: READING PAGE %d",
                      label, songPatternPage(pattern) + 1);
        showToast(toast, 900);
        return true;
      }
      if (kind != MiniAcid::SongCellMaterialKind::Melody) {
        std::snprintf(toast, sizeof(toast), "%c %c%d: NO MELODY (ALT+N ON STEPS)",
                      label, static_cast<char>('A' + songPatternBank(pattern)),
                      songPatternIndexInBank(pattern) + 1);
        showToast(toast, 1200);
        return true;
      }
      const bool nowSteps = !SongEdit::stepsOverrideAt(source, row, track);
      if (!commitSongMutation([&](Song& song) {
            SongEdit::setStepsOverride(song, row, track, nowSteps);
          })) {
        return true;  // busy or unchanged: commitSongMutation already toasted
      }
      std::snprintf(toast, sizeof(toast), "ROW %02d %c: %s", row + 1, label,
                    nowSteps ? "STEPS" : "MELODY");
      showToast(toast, 1000);
      return true;
    }

    if (ui_event.app_event_type == GROOVEPUTER_APP_EVENT_CUT ||
        ui_event.app_event_type == GROOVEPUTER_APP_EVENT_PASTE) {
      const bool wholeSongScope = cursorOnModeButton() || cursorOnPlayheadLabel();
      bool trackValid = false;
      const SongTrack focusedTrack = trackForColumn(cursorTrack(), trackValid);

      if (ui_event.app_event_type == GROOVEPUTER_APP_EVENT_CUT) {
        const SceneManager& manager = mini_acid_.sceneManager();
        const int slot = manager.activeSongSlot();
        const Song& source = manager.currentScene().songs[slot];
        if (wholeSongScope) {
          const Song copied = source;
          if (commitSongMutation([&](Song& song) { SongEdit::reset(song); })) {
            g_song_slot_clipboard.song = copied;
            g_song_slot_clipboard.source_slot = slot;
            g_song_slot_clipboard.has_song = true;
            showToast("Song cut  CTRL+Z UNDO", 900);
          }
          return true;
        }
        if (!trackValid) return false;
        if (has_selection_) {
          int minRow, maxRow, minTrack, maxTrack;
          getSelectionBounds(minRow, maxRow, minTrack, maxTrack);
          if (minTrack < 0) minTrack = 0;
          const int maxCol = maxPatternTrackColumn();
          if (maxTrack > maxCol) maxTrack = maxCol;
          if (minTrack > maxTrack) return false;
          g_song_area_clipboard.rows = maxRow - minRow + 1;
          g_song_area_clipboard.tracks = maxTrack - minTrack + 1;
          g_song_area_clipboard.cells.clear();
          g_song_area_clipboard.cells.reserve(
              g_song_area_clipboard.rows * g_song_area_clipboard.tracks);
          for (int row = minRow; row <= maxRow; ++row) {
            for (int col = minTrack; col <= maxTrack; ++col) {
              bool valid = false;
              const SongTrack track = trackForColumn(col, valid);
              g_song_area_clipboard.cells.push_back(
                  valid ? SongCellLink::from(source, row, track) : SongCellLink{});
            }
          }
          g_song_area_clipboard.has_area = true;
          g_song_pattern_clipboard.has_pattern = false;
          commitSongMutation([&](Song& song) {
            for (int row = minRow; row <= maxRow; ++row) {
              for (int col = minTrack; col <= maxTrack; ++col) {
                bool valid = false;
                const SongTrack track = trackForColumn(col, valid);
                if (valid) SongEdit::clearPattern(song, row, track);
              }
            }
          });
          return true;
        }
        g_song_pattern_clipboard.cell =
            SongCellLink::from(source, cursorRow(), focusedTrack);
        g_song_pattern_clipboard.has_pattern = true;
        g_song_area_clipboard.has_area = false;
        commitSongMutation([&](Song& song) {
          SongEdit::clearPattern(song, cursorRow(), focusedTrack);
        });
        return true;
      }

      if (wholeSongScope) {
        if (!g_song_slot_clipboard.has_song) return false;
        const Song pasted = g_song_slot_clipboard.song;
        commitSongMutation([&](Song& song) { song = pasted; });
        showToast("Song pasted", 900);
        return true;
      }
      if (!trackValid) return false;
      if (g_song_area_clipboard.has_area) {
        int startRow = cursorRow();
        int startTrack = cursorTrack();
        bool selectionAnchor = false;
        if (has_selection_) {
          int minRow, maxRow, minCol, maxCol;
          getSelectionBounds(minRow, maxRow, minCol, maxCol);
          (void)maxRow;
          (void)maxCol;
          startRow = minRow;
          startTrack = minCol;
          selectionAnchor = true;
        }
        const int maxCol = maxPatternTrackColumn();
        if (startTrack > maxCol) return false;
        const int sourceRows = g_song_area_clipboard.rows;
        const int sourceTracks = g_song_area_clipboard.tracks;
        if (sourceRows <= 0 || sourceTracks <= 0) return false;
        int pasteTracks = std::min(sourceTracks, maxCol + 1);
        if (!selectionAnchor && startTrack + pasteTracks - 1 > maxCol) {
          startTrack = maxCol - pasteTracks + 1;
        }
        if (startTrack < 0) startTrack = 0;
        pasteTracks = std::min(pasteTracks, maxCol - startTrack + 1);
        if (pasteTracks <= 0) return false;
        const bool pasted = commitSongMutation([&](Song& song) {
          for (int rowOffset = 0; rowOffset < sourceRows; ++rowOffset) {
            for (int trackOffset = 0; trackOffset < pasteTracks; ++trackOffset) {
              const int row = startRow + rowOffset;
              const int col = startTrack + trackOffset;
              const int sourceIndex = rowOffset * sourceTracks + trackOffset;
              if (row < 0 || row >= Song::kMaxPositions ||
                  sourceIndex < 0 || sourceIndex >= static_cast<int>(
                      g_song_area_clipboard.cells.size())) continue;
              bool valid = false;
              const SongTrack track = trackForColumn(col, valid);
              if (!valid) continue;
              g_song_area_clipboard.cells[sourceIndex].paste(song, row, track);
            }
          }
        });
        if (pasted) showToast("LINKED AREA  CTRL+Z UNDO", 1000);
        if (has_selection_) clearSelection();
        return true;
      }
      if (!g_song_pattern_clipboard.has_pattern) {
        showToast("CLIPBOARD EMPTY", 900);
        return true;
      }
      if (commitSongMutation([&](Song& song) {
            g_song_pattern_clipboard.cell.paste(song, cursorRow(), focusedTrack);
          })) showToast("LINKED CELL  CTRL+Z UNDO", 900);
      if (has_selection_) clearSelection();
      return true;
    }

    return handleEventLegacyUnowned(ui_event);
  }

  if (ui_event.event_type != GROOVEPUTER_KEY_DOWN) {
    return handleEventLegacyUnowned(ui_event);
  }

  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    if (UIInput::isTab(ui_event)) {
      showToast("ALT+J: TAKE AT THIS ROW", 900);
      return true;
    }
    if (ui_event.key == '[' || ui_event.key == ']') return true;
  }

  // Generation owns its existing PREPARE/commit path. Queued reverse belongs
  // to 0.9.9 ACTIVATE; R4 only expires a stale arrangement receipt when a new
  // reverse transition is actually scheduled.
  if (songR4GenerationGesture(ui_event)) {
    return handleEventLegacyUnowned(ui_event);
  }
  if (songR4QueuedReverseGesture(ui_event)) {
    // Legacy gesture timing/long-press UX is preserved, but the actual reverse
    // mutation now routes through commitSongMutation inside the legacy handler.
    return handleEventLegacyUnowned(ui_event);
  }

  const int nav = UIInput::navCode(ui_event);
  const bool verticalArrow =
      nav == GROOVEPUTER_UP || nav == GROOVEPUTER_DOWN;
  const auto altVerticalRoute =
      GroovePuterSongInput::classifyAltVerticalRoute(
          ui_event.alt, ui_event.ctrl, verticalArrow,
          cursorOnPlayheadLabel());
  if (altVerticalRoute ==
      GroovePuterSongInput::AltVerticalRoute::DelegateLegacy) {
    return handleEventLegacyUnowned(ui_event);
  }
  if (altVerticalRoute ==
      GroovePuterSongInput::AltVerticalRoute::PatternAdjust) {
    bool valid = false;
    const SongTrack track = trackForColumn(cursorTrack(), valid);
    if (!valid) return false;
    const int row = cursorRow();
    const Song& currentSong = mini_acid_.sceneManager().currentScene().songs[
        mini_acid_.activeSongSlot()];
    const int current = SongEdit::patternAt(currentSong, row, track);
    int next = current;
    if (nav == GROOVEPUTER_UP) next = current < 0 ? 0 : current + 1;
    else next = current < 0 ? -1 : current - 1;
    next = std::max(-1, std::min(kMaxGlobalPatterns - 1, next));
    if (next == current) return false;
    const bool committed = commitSongMutation([&](Song& song) {
      SongEdit::setPattern(song, row, track, next);
    });
    if (committed && mini_acid_.songModeEnabled() && !mini_acid_.isPlaying()) {
      withAudioGuard([&]() { mini_acid_.setSongPosition(row); });
    }
    return committed;
  }

  const char lowerKey = normalizedSongR4Key(ui_event);
  if (!ui_event.alt && !ui_event.meta &&
      !UIInput::isArrowCode(ui_event.scancode) &&
      (lowerKey == 'd' || (ui_event.ctrl && lowerKey == 'u'))) {
    if (ui_event.repeat) return true;
    return copySongRow(ui_event.ctrl, lowerKey == 'u');
  }
  if (!ui_event.ctrl && !ui_event.alt && !ui_event.meta &&
      (lowerKey == 'j' || lowerKey == 'k' || lowerKey == 'l')) {
    if (ui_event.repeat) return true;
    if (lowerKey == 'l') return toggleLoopMode(true);
    if (lowerKey == 'k') return startTransition();
    if (canRehearse()) requestPageTransition(WorkflowPages::kGenre, TakeUi::kJamContext + cursorRow());
    return true;
  }
  const bool keyB = lowerKey == 'b' || ui_event.scancode == GROOVEPUTER_B;
  const bool keyM = lowerKey == 'm' || ui_event.scancode == GROOVEPUTER_M;
  const bool keyN = lowerKey == 'n' || ui_event.scancode == GROOVEPUTER_N;

  if (ui_event.alt && !ui_event.ctrl && keyB) {
    int changed = 0;
    if (has_selection_) {
      int minRow, maxRow, minTrack, maxTrack;
      getSelectionBounds(minRow, maxRow, minTrack, maxTrack);
      if (minTrack < 0) minTrack = 0;
      const int maxCol = maxPatternTrackColumn();
      if (maxTrack > maxCol) maxTrack = maxCol;
      if (minTrack > maxTrack) return false;
      const bool committed = commitSongMutation([&](Song& song) {
        for (int row = minRow; row <= maxRow; ++row) {
          for (int col = minTrack; col <= maxTrack; ++col) {
            bool valid = false;
            const SongTrack track = trackForColumn(col, valid);
            if (!valid) continue;
            const int current = SongEdit::patternAt(song, row, track);
            const int next = SongEdit::flipBankReference(current);
            if (next != current) {
              SongEdit::setPattern(song, row, track, next);
              ++changed;
            }
          }
        }
      });
      clearSelection();
      if (committed) {
        char toast[40];
        std::snprintf(toast, sizeof(toast), "Bank flip: %d", changed);
        showToast(toast, 900);
      }
      return committed;
    }
    bool valid = false;
    const SongTrack track = trackForColumn(cursorTrack(), valid);
    if (!valid) return false;
    const int row = cursorRow();
    const bool committed = commitSongMutation([&](Song& song) {
      const int current = SongEdit::patternAt(song, row, track);
      SongEdit::setPattern(song, row, track, SongEdit::flipBankReference(current));
    });
    if (committed) showToast("Bank flip", 700);
    return committed;
  }

  if (ui_event.ctrl && !ui_event.alt && keyM) {
    const int row = cursorRow();
    if (!commitSongRows([&](Song& song) { SongEdit::deleteRow(song, row); }, songRowDeleted(row))) {
      return true;  // refusal already showed its toast (SONG BUSY) or nothing changed
    }
    cursor_row_ = clampCursorRow(cursor_row_);
    char toast[32];
    std::snprintf(toast, sizeof(toast), "DEL row %d", row + 1);
    showToast(toast, 900);
    return true;
  }
  if (ui_event.ctrl && !ui_event.alt && keyN) {
    const int row = cursorRow();
    commitSongRows([&](Song& song) { SongEdit::insertRow(song, row); }, songRowsInserted(row, 1));
    char toast[32];
    std::snprintf(toast, sizeof(toast), "INS row %d", row + 1);
    showToast(toast, 900);
    return true;
  }

  int patternIdx = patternIndexFromKey(lowerKey);
  if (patternIdx < 0) patternIdx = scancodeToPatternIndex(ui_event.scancode);
  if (patternIdx >= 0 && !ui_event.ctrl && !ui_event.alt && !ui_event.meta) {
    if (cursorOnModeButton()) return false;
    const int combined = songPatternFromPageBankIndex(
        mini_acid_.currentPageIndex(), assignment_bank_index_, patternIdx);
    if (has_selection_) {
      int minRow, maxRow, minTrack, maxTrack;
      getSelectionBounds(minRow, maxRow, minTrack, maxTrack);
      if (minTrack < 0) minTrack = 0;
      const int maxCol = maxPatternTrackColumn();
      if (maxTrack > maxCol) maxTrack = maxCol;
      if (minTrack > maxTrack) return false;
      int changed = 0;
      int writes = 0;
      commitSongMutation([&](Song& song) {
        for (int row = minRow; row <= maxRow; ++row) {
          for (int col = minTrack; col <= maxTrack; ++col) {
            bool valid = false;
            const SongTrack track = trackForColumn(col, valid);
            if (!valid) continue;
            const int old = SongEdit::patternAt(song, row, track);
            SongEdit::setPattern(song, row, track, combined);
            ++writes;
            if (old != SongEdit::patternAt(song, row, track)) ++changed;
          }
        }
      });
      clearSelection();
      char toast[48];
      std::snprintf(toast, sizeof(toast), "Fill %d/%d -> P%d",
                    changed, writes, patternIdx + 1);
      showToast(toast, 1200);
      return true;
    }
    bool valid = false;
    const SongTrack track = trackForColumn(cursorTrack(), valid);
    if (!valid) return false;
    const int row = cursorRow();
    commitSongMutation([&](Song& song) {
      SongEdit::setPattern(song, row, track, combined);
    });
    if (mini_acid_.songModeEnabled() && !mini_acid_.isPlaying()) {
      withAudioGuard([&]() { mini_acid_.setSongPosition(row); });
    }
    return true;
  }

  const bool backspace = ui_event.key == '\b' || ui_event.key == 0x7F;
  if (ui_event.alt && backspace) {
    showToast("CTRL+BKSP CLEARS SONG", 1000);
    return true;
  }
  if (ui_event.ctrl && !ui_event.alt && backspace) {
    const Song& current = mini_acid_.sceneManager().currentScene().songs[
        mini_acid_.sceneManager().activeSongSlot()];
    Song cleared = current;
    SongEdit::reset(cleared);
    if (GroovePuterUndo::sameSong(current, cleared)) {
      showToast("Song already empty", 900);
      return true;
    }
    // A refusal (SONG BUSY) already showed its own toast; do not replace it.
    if (commitSongMutation([&](Song& song) { SongEdit::reset(song); })) {
      showToast("Song Cleared  CTRL+Z UNDO", 1000);
    }
    return true;
  }
  if (!ui_event.alt && (backspace || ui_event.key == '\t')) {
    if (has_selection_) {
      int minRow, maxRow, minTrack, maxTrack;
      getSelectionBounds(minRow, maxRow, minTrack, maxTrack);
      if (minTrack < 0) minTrack = 0;
      const int maxCol = maxPatternTrackColumn();
      if (maxTrack > maxCol) maxTrack = maxCol;
      if (minTrack > maxTrack) return false;
      int cleared = 0;
      commitSongMutation([&](Song& song) {
        for (int row = minRow; row <= maxRow; ++row) {
          for (int col = minTrack; col <= maxTrack; ++col) {
            bool valid = false;
            const SongTrack track = trackForColumn(col, valid);
            if (!valid) continue;
            if (SongEdit::patternAt(song, row, track) >= 0) ++cleared;
            SongEdit::clearPattern(song, row, track);
          }
        }
      });
      clearSelection();
      char toast[48];
      std::snprintf(toast, sizeof(toast), "Cleared %d cells", cleared);
      showToast(toast, 900);
      return true;
    }
    bool valid = false;
    const SongTrack track = trackForColumn(cursorTrack(), valid);
    if (!valid) return false;
    commitSongMutation([&](Song& song) {
      SongEdit::clearPattern(song, cursorRow(), track);
    });
    return true;
  }

  return handleEventLegacyUnowned(ui_event);
}
